"""
Convert Demucs htdemucs_6s to Core ML for Delta.

The STFT / iSTFT stay outside the model (Core ML can't do complex ops), so the
exported network takes
    mix   [1, 2, L]           normalised by nothing (raw segment)
    spec  [1, 4, 2048, T]     complex-as-channels STFT of mix (see Delta's StemModel.mm)
and returns
    freq  [1, S*4, 2048, T]   complex-as-channels spectrogram per source (de-normalised)
    time  [1, S*2, L]         time-branch waveform per source (de-normalised)
The final source is istft(freq) + time.

Usage: python convert_model.py <out_dir>
Writes <out_dir>/Delta6s.mlpackage and <out_dir>/reference.npz (test fixture).
"""
import math, sys, os
import numpy as np
import torch
import torch.nn.functional as F
from einops import rearrange
from demucs.pretrained import get_model
from demucs.htdemucs import HTDemucs

out_dir = sys.argv[1] if len(sys.argv) > 1 else "."
os.makedirs(out_dir, exist_ok=True)

bag = get_model("htdemucs_6s")
model: HTDemucs = bag.models[0]
model.eval()
SR = model.samplerate
L = int(model.segment * SR)
print("sources", model.sources, "segment", L, "nfft", model.nfft, "hop", model.hop_length)


class Core(torch.nn.Module):
    def __init__(self, m):
        super().__init__()
        self.m = m

    def forward(self, mix, x):
        m = self.m
        B, C, Fq, T = x.shape
        mean = x.mean(dim=(1, 2, 3), keepdim=True)
        std = x.std(dim=(1, 2, 3), keepdim=True)
        x = (x - mean) / (1e-5 + std)
        xt = mix
        meant = xt.mean(dim=(1, 2), keepdim=True)
        stdt = xt.std(dim=(1, 2), keepdim=True)
        xt = (xt - meant) / (1e-5 + stdt)

        saved, saved_t, lengths, lengths_t = [], [], [], []
        for idx, encode in enumerate(m.encoder):
            lengths.append(x.shape[-1])
            inject = None
            if idx < len(m.tencoder):
                lengths_t.append(xt.shape[-1])
                tenc = m.tencoder[idx]
                xt = tenc(xt)
                if not tenc.empty:
                    saved_t.append(xt)
                else:
                    inject = xt
            x = encode(x, inject)
            if idx == 0 and m.freq_emb is not None:
                frs = torch.arange(x.shape[-2], device=x.device)
                emb = m.freq_emb(frs).t()[None, :, :, None].expand_as(x)
                x = x + m.freq_emb_scale * emb
            saved.append(x)

        if m.crosstransformer:
            if m.bottom_channels:
                b, c, f, t = x.shape
                x = rearrange(x, "b c f t-> b c (f t)")
                x = m.channel_upsampler(x)
                x = rearrange(x, "b c (f t)-> b c f t", f=f)
                xt = m.channel_upsampler_t(xt)
            x, xt = m.crosstransformer(x, xt)
            if m.bottom_channels:
                x = rearrange(x, "b c f t-> b c (f t)")
                x = m.channel_downsampler(x)
                x = rearrange(x, "b c (f t)-> b c f t", f=f)
                xt = m.channel_downsampler_t(xt)

        for idx, decode in enumerate(m.decoder):
            skip = saved.pop(-1)
            x, pre = decode(x, skip, lengths.pop(-1))
            offset = m.depth - len(m.tdecoder)
            if idx >= offset:
                tdec = m.tdecoder[idx - offset]
                length_t = lengths_t.pop(-1)
                if tdec.empty:
                    pre = pre[:, :, 0]
                    xt, _ = tdec(pre, None, length_t)
                else:
                    skip = saved_t.pop(-1)
                    xt, _ = tdec(xt, skip, length_t)

        S = len(m.sources)
        x = x.view(B, S * 4, Fq, T)
        x = x * std + mean
        xt = xt.view(B, S * 2, -1)
        xt = xt * stdt + meant
        return x, xt


core = Core(model).eval()

# --- reference input: deterministic synthetic "mix" (tones + noise bursts) ---
rng = np.random.default_rng(1)
t = np.arange(L) / SR
mixnp = 0.25 * np.sin(2 * np.pi * 110 * t) + 0.2 * np.sin(2 * np.pi * 440 * t) * (np.sin(2 * np.pi * 0.5 * t) > 0)
clicks = np.zeros(L); clicks[:: SR // 2] = 1.0
clicks = np.convolve(clicks, np.exp(-np.arange(2000) / 200.0) * rng.standard_normal(2000))[:L] * 0.5
mixnp = np.stack([mixnp + clicks, mixnp * 0.8 + clicks]).astype(np.float32)
mix = torch.from_numpy(mixnp)[None]

with torch.no_grad():
    z = model._spec(mix)
    spec = model._magnitude(z)
    xf, xt = core(mix, spec)
    # full reference via the original forward
    full = model(mix)
    # check our split reproduces the original
    S = len(model.sources)
    zout = model._mask(z, xf.view(1, S, 4, 2048, -1))
    rec = model._ispec(zout, L).view(1, S, 2, L) + xt.view(1, S, 2, L)
    print("split vs original max err:", (rec - full).abs().max().item())
print("spec shape", tuple(spec.shape))

import coremltools as ct
traced = torch.jit.trace(core, (mix, spec), check_trace=False)
mlmodel = ct.convert(
    traced,
    inputs=[ct.TensorType(name="mix", shape=mix.shape), ct.TensorType(name="spec", shape=spec.shape)],
    outputs=[ct.TensorType(name="freq"), ct.TensorType(name="time")],
    convert_to="mlprogram",
    compute_precision=ct.precision.FLOAT16,
    minimum_deployment_target=ct.target.macOS13,
)
mlmodel.short_description = "Demucs htdemucs_6s (MIT, Meta) network core for SLOWHAND Delta"
mlmodel.user_defined_metadata["sources"] = ",".join(model.sources)
mlmodel.user_defined_metadata["segment"] = str(L)
mlmodel.user_defined_metadata["samplerate"] = str(SR)
path = os.path.join(out_dir, "Delta6s.mlpackage")
mlmodel.save(path)
print("saved", path)

try:
    # Delta runs the model on CPU+GPU (the Neural Engine is fp16-only and much less precise here)
    gpu = ct.models.MLModel(path, compute_units=ct.ComputeUnit.CPU_AND_GPU)
    pred = gpu.predict({"mix": mixnp[None], "spec": spec.numpy()})
    def snr(ref, x):
        return 10 * np.log10((ref ** 2).sum() / (((x - ref) ** 2).sum() + 1e-20))
    print("coreml (GPU) vs torch: freq %.1f dB, time %.1f dB" % (snr(xf.numpy(), pred["freq"]), snr(xt.numpy(), pred["time"])))
except Exception as e:
    print("predict skipped:", e)

np.savez_compressed(os.path.join(out_dir, "reference.npz"), mix=mixnp, spec=spec.numpy()[0],
                    out=full.numpy()[0], sources=np.array(model.sources))
