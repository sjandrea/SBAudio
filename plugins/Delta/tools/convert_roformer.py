"""Converts BS-RoFormer SW (6 stems) to Core ML for Delta.

Usage: convert_roformer.py <checkpoint.ckpt> <config.yaml> <out_dir>

Writes <out_dir>/DeltaRoformer.mlpackage and <out_dir>/roformer_reference.npz (test fixture).

Only the mask network is converted (spec in, complex masks out); the STFT, the complex multiply and
the iSTFT are done in C++ (Source/RoformerDsp.h), which the reference lets the tests check:
  spec [1][2050][T][2]   torch.stft(n_fft 2048, hop 512, periodic hann, center, reflect), rows = bin*2 + channel
  mask [1][6][2050][T][2]

The architecture code in bsr/ is from ZFTurbo/Music-Source-Separation-Training (MIT, see bsr/LICENSE).
The checkpoint's licence is unknown (see README).
"""
import os, sys
import numpy as np
import torch
import yaml
from einops import rearrange, pack, unpack
import coremltools as ct

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from bsr.bs_roformer import BSRoformer

ckpt, cfg_path, out_dir = sys.argv[1], sys.argv[2], sys.argv[3]
os.makedirs(out_dir, exist_ok=True)


class Loader(yaml.SafeLoader):
    pass


Loader.add_constructor('tag:yaml.org,2002:python/tuple', lambda l, n: tuple(l.construct_sequence(n)))
cfg = yaml.load(open(cfg_path), Loader=Loader)
SR = cfg['audio']['sample_rate']
C = cfg['audio']['chunk_size']
stems = cfg['training']['instruments']
assert stems == ['bass', 'drums', 'other', 'vocals', 'guitar', 'piano'], stems
assert cfg['model']['stft_n_fft'] == 2048 and cfg['model']['stft_hop_length'] == 512

model = BSRoformer(**cfg['model'])
sd = torch.load(ckpt, map_location='cpu', weights_only=True)   # never unpickle code from a download
model.load_state_dict(sd.get('state_dict', sd), strict=True)
model.eval()


class MaskNet(torch.nn.Module):
    def __init__(self, m):
        super().__init__()
        self.m = m

    def forward(self, spec):
        m = self.m
        x = rearrange(spec, 'b f t c -> b t (f c)')
        x = m.band_split(x)
        for time_t, freq_t in m.layers:
            x = rearrange(x, 'b t f d -> b f t d')
            x, ps = pack([x], '* t d')
            x = time_t(x)
            x, = unpack(x, ps, '* t d')
            x = rearrange(x, 'b f t d -> b t f d')
            x, ps = pack([x], '* f d')
            x = freq_t(x)
            x, = unpack(x, ps, '* f d')
        x = m.final_norm(x)
        mask = torch.stack([fn(x) for fn in m.mask_estimators], dim=1)
        return rearrange(mask, 'b n t (f c) -> b n f t c', c=2)


def stft(x):
    S = torch.stft(x, n_fft=2048, hop_length=512, win_length=2048, window=torch.hann_window(2048), return_complex=True)
    return rearrange(torch.view_as_real(S), 's f t c -> 1 (f s) t c')


def test_music(n, seed=7):
    """Deterministic 'music': plucked harmonic notes (bass + chords) and a little noise."""
    rng = np.random.default_rng(seed)
    t = np.arange(n) / SR
    y = np.zeros((2, n))
    for start in np.arange(0, n / SR, 0.5):
        f0 = 55.0 * 2 ** (rng.integers(0, 12) / 12)
        env = np.where(t >= start, np.exp(-(t - start) * 3.0), 0)
        for k in range(1, 8):
            y += 0.12 / k * env * np.sin(2 * np.pi * f0 * k * t)
        for f in 220.0 * 2 ** (rng.choice(12, 3, replace=False) / 12):
            pan = rng.uniform(0.3, 0.7)
            s = 0.05 * env * np.sign(np.sin(2 * np.pi * f * t)) * np.exp(-(t - start) * 2)
            y[0] += pan * s
            y[1] += (1 - pan) * s
    y += 0.003 * rng.standard_normal((2, n))
    return torch.tensor(y, dtype=torch.float32)


net = MaskNet(model).eval()
x = test_music(C)
spec = stft(x)
with torch.no_grad():
    mask = net(spec)
    full = model(x[None])[0]                      # [6, 2, C], the reference audio
    traced = torch.jit.trace(net, spec)

mlmodel = ct.convert(traced,
                     inputs=[ct.TensorType(name='spec', shape=tuple(spec.shape))],
                     outputs=[ct.TensorType(name='mask')],
                     minimum_deployment_target=ct.target.macOS15,
                     compute_precision=ct.precision.FLOAT16,
                     compute_units=ct.ComputeUnit.CPU_AND_GPU,
                     convert_to='mlprogram')
mlmodel.short_description = 'BS-RoFormer SW 6-stem mask network (Delta)'
mlmodel.user_defined_metadata['stems'] = ','.join(stems)
mlmodel.user_defined_metadata['chunk'] = str(C)
mlmodel.user_defined_metadata['samplerate'] = str(SR)
path = os.path.join(out_dir, 'DeltaRoformer.mlpackage')
mlmodel.save(path)
print('saved', path)

np.savez(os.path.join(out_dir, 'roformer_reference.npz'),
         mix=x.numpy().astype(np.float32), spec=spec[0].numpy().astype(np.float32),
         mask=mask[0].numpy().astype(np.float32), out=full.numpy().astype(np.float32))

try:   # needs a GPU; a build machine without one still gets the model (the tests check it later)
    p = mlmodel.predict({'spec': spec.numpy()})['mask']
    for i, s in enumerate(stems):
        r = mask[0, i].numpy()
        e = ((p[0, i] - r) ** 2).mean() / max((r ** 2).mean(), 1e-12)
        print(f'coreml mask {s}: {10 * np.log10(e + 1e-20):.1f} dB')
except Exception as ex:
    print('coreml check skipped:', ex)
