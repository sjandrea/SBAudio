#pragma once

// Delta – DSP around the BS-RoFormer SW network (band-split RoPE transformer, 6 stems).
//
// The Core ML model is only the mask network (see tools/convert_roformer.py):
//   spec [1][2050][T][2]     stereo STFT of a 588 800-sample chunk at 44.1 kHz: n_fft 2048, hop 512,
//                            periodic Hann, centre/reflect padding, not normalised. Row = bin * 2 + channel,
//                            last axis = (re, im).
//   mask [1][6][2050][T][2]  one complex mask per stem, same layout.
// Each stem = istft(spec * mask) with the DC bin zeroed (bs_roformer.py, zero_dc).
//
// separateMasked() chunks a whole song like Music-Source-Separation-Training's demix():
// overlapping chunks, linear fades over a tenth of the chunk, reflect padding at the ends.

#include "StemDsp.h"

namespace delta
{
    namespace roformer
    {
        constexpr int nfft = 2048, hop = 512, nbins = nfft / 2 + 1, rows = 2 * nbins, numStems = 6;

        /** Order of the network's stems, mapped onto Demucs' ModelSource order. */
        constexpr int modelSourceForStem[numStems] = { mBass, mDrums, mOther, mVocals, mGuitar, mPiano };

        inline int numFrames (int chunk) { return chunk / hop + 1; }
    }

    /** The mask network (Core ML in the plugin, a stub in tests). */
    class MaskNetwork
    {
    public:
        virtual ~MaskNetwork() = default;
        virtual int getChunkLength() const = 0;
        int getNumFrames() const { return roformer::numFrames (getChunkLength()); }
        /** spec: [rows][T][2]. mask: [numStems][rows][T][2]. */
        virtual bool run (const float* spec, float* mask, juce::String& error) = 0;
    };

    /** torch.stft / torch.istft with the model's settings (center = true, reflect padding). */
    class RoformerStft
    {
        // the model's STFT (class scope: hides delta::nfft etc., which belong to Demucs)
        static constexpr int nfft = roformer::nfft, hop = roformer::hop, nbins = roformer::nbins;

    public:
        explicit RoformerStft (int chunkLength)
            : L (chunkLength), T (roformer::numFrames (chunkLength))
        {
            window.resize (nfft);
            for (int n = 0; n < nfft; ++n)
                window[(size_t) n] = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) n / (float) nfft);
            fbuf.resize (2 * nfft);
            padded.resize ((size_t) (L + nfft));
            ola.assign ((size_t) ((T - 1) * hop + nfft), 0.0f);
            env.assign (ola.size(), 0.0f);
            for (int t = 0; t < T; ++t)
                for (int n = 0; n < nfft; ++n)
                    env[(size_t) (t * hop + n)] += window[(size_t) n] * window[(size_t) n];
        }

        int getNumFrames() const noexcept { return T; }

        /** x: 2 channels of L samples -> spec [rows][T][2]. */
        void forward (const float* const* x, float* spec)
        {
            for (int c = 0; c < 2; ++c)
            {
                for (int i = 0; i < L + nfft; ++i)
                    padded[(size_t) i] = x[c][reflect (i - nfft / 2, L)];
                for (int t = 0; t < T; ++t)
                {
                    const float* src = padded.data() + (size_t) t * hop;
                    for (int n = 0; n < nfft; ++n)
                        fbuf[(size_t) n] = src[n] * window[(size_t) n];
                    std::fill (fbuf.begin() + nfft, fbuf.end(), 0.0f);
                    fft.performRealOnlyForwardTransform (fbuf.data(), true);
                    for (int f = 0; f < nbins; ++f)
                    {
                        float* d = spec + ((size_t) (f * 2 + c) * T + (size_t) t) * 2;
                        d[0] = fbuf[(size_t) (2 * f)];
                        d[1] = fbuf[(size_t) (2 * f + 1)];
                    }
                }
            }
        }

        /** out[c][i] = istft (spec * mask) for one stem, DC zeroed. */
        void inverseMasked (const float* spec, const float* mask, float* const* out)
        {
            for (int c = 0; c < 2; ++c)
            {
                std::fill (ola.begin(), ola.end(), 0.0f);
                for (int t = 0; t < T; ++t)
                {
                    fbuf[0] = fbuf[1] = 0.0f;
                    for (int f = 1; f < nbins; ++f)
                    {
                        const size_t k = ((size_t) (f * 2 + c) * T + (size_t) t) * 2;
                        const float a = spec[k], b = spec[k + 1], m = mask[k], n = mask[k + 1];
                        fbuf[(size_t) (2 * f)]     = a * m - b * n;
                        fbuf[(size_t) (2 * f + 1)] = a * n + b * m;
                    }
                    fbuf[(size_t) (2 * (nbins - 1) + 1)] = 0.0f;   // Nyquist is real for irfft
                    fft.performRealOnlyInverseTransform (fbuf.data());
                    float* dst = ola.data() + (size_t) t * hop;
                    for (int n = 0; n < nfft; ++n)
                        dst[n] += fbuf[(size_t) n] * window[(size_t) n];
                }
                for (int i = 0; i < L; ++i)
                {
                    const size_t j = (size_t) (i + nfft / 2);
                    out[c][i] = ola[j] / juce::jmax (1.0e-11f, env[j]);
                }
            }
        }

        static int reflect (int i, int n) noexcept
        {
            if (n <= 1) return 0;
            while (i < 0 || i >= n)
            {
                if (i < 0) i = -i;
                if (i >= n) i = 2 * (n - 1) - i;
            }
            return i;
        }

    private:
        const int L, T;
        juce::dsp::FFT fft { 11 };
        std::vector<float> window, fbuf, padded, ola, env;
    };

    /** Separates a stereo mix at 44.1 kHz. 'overlaps' = chunks covering each sample (2 = the
        model's default). 'out' receives numModelSources stereo buffers in Demucs' source order.
        Memory: the chunks are added straight into 'out' (no second copy of the song). */
    inline bool separateMasked (MaskNetwork& net, const juce::AudioBuffer<float>& mixIn,
                                std::array<juce::AudioBuffer<float>, numModelSources>& out,
                                int overlaps, const ProgressFn& progress, juce::String& error)
    {
        constexpr int rows = roformer::rows, numStems = roformer::numStems;
        const int len = mixIn.getNumSamples();
        const int C = net.getChunkLength(), T = net.getNumFrames();
        if (len <= 0)
        {
            error = "empty input";
            return false;
        }

        const int step = juce::jmax (1, C / juce::jmax (1, overlaps));
        const int fade = C / 10;
        const int border = C - step;
        const int pad = len > 2 * border && border > 0 ? border : 0;   // reflect padding at both ends
        const int total = len + 2 * pad;
        const float* src[2] = { mixIn.getReadPointer (0), mixIn.getReadPointer (juce::jmin (1, mixIn.getNumChannels() - 1)) };
        auto padded = [&] (int c, int i) { return src[c][RoformerStft::reflect (i - pad, len)]; };   // i in [0, total)

        std::vector<float> window ((size_t) C, 1.0f);
        for (int i = 0; i < fade; ++i)
        {
            const float v = fade > 1 ? (float) i / (float) (fade - 1) : 1.0f;   // linspace (0, 1, fade)
            window[(size_t) i] = v;
            window[(size_t) (C - 1 - i)] = v;
        }

        float* dst[numStems][2];
        for (int s = 0; s < numStems; ++s)
        {
            auto& b = out[(size_t) roformer::modelSourceForStem[s]];
            b.setSize (2, len, false, true, false);
            b.clear();
            for (int c = 0; c < 2; ++c)
                dst[s][c] = b.getWritePointer (c);
        }
        std::vector<float> counter ((size_t) len, 0.0f);

        RoformerStft stft (C);
        std::vector<float> chunk ((size_t) (2 * C)), spec ((size_t) rows * T * 2), mask ((size_t) numStems * rows * T * 2);
        std::vector<float> y ((size_t) (2 * C));

        const int runs = (total + step - 1) / step;
        int done = 0;
        for (int i = 0; i < total; i += step)
        {
            const int clen = juce::jmin (C, total - i);
            const bool reflectTail = clen > C / 2;
            for (int c = 0; c < 2; ++c)
                for (int k = 0; k < C; ++k)
                    chunk[(size_t) (c * C + k)] = k < clen ? padded (c, i + k)
                                                           : (reflectTail ? padded (c, i + RoformerStft::reflect (k, clen)) : 0.0f);

            const float* chans[2] = { chunk.data(), chunk.data() + C };
            stft.forward (chans, spec.data());
            if (! net.run (spec.data(), mask.data(), error))
                return false;

            // only the part of the chunk that lies inside the song (not in the padding) is kept
            const int k0 = juce::jmax (0, pad - i), k1 = juce::jmin (clen, pad + len - i);
            const bool first = i == 0, last = i + C >= total;
            auto weight = [&] (int k) { return (first && k < fade) || (last && k >= C - fade) ? 1.0f : window[(size_t) k]; };
            for (int s = 0; s < numStems; ++s)
            {
                float* o[2] = { y.data(), y.data() + C };
                stft.inverseMasked (spec.data(), mask.data() + (size_t) s * rows * T * 2, o);
                for (int c = 0; c < 2; ++c)
                    for (int k = k0; k < k1; ++k)
                        dst[s][c][i + k - pad] += o[c][k] * weight (k);
            }
            for (int k = k0; k < k1; ++k)
                counter[(size_t) (i + k - pad)] += weight (k);

            ++done;
            if (progress != nullptr && ! progress ((float) done / (float) juce::jmax (1, runs)))
            {
                error = "cancelled";
                return false;
            }
        }

        for (int s = 0; s < numStems; ++s)
            for (int c = 0; c < 2; ++c)
                for (int k = 0; k < len; ++k)
                    dst[s][c][k] /= juce::jmax (1.0e-6f, counter[(size_t) k]);
        return true;
    }
}
