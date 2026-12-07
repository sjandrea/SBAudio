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

    /** Chunk layout of separateMasked() (demix() in Music-Source-Separation-Training). */
    struct MaskedLayout
    {
        MaskedLayout (int chunkLength, int overlaps)
            : C (chunkLength), step (juce::jmax (1, C / juce::jmax (1, overlaps))), fade (C / 10), border (C - step) {}
        int pad (juce::int64 len) const noexcept { return len > 2 * border && border > 0 ? border : 0; }   // reflect padding at both ends
        const int C, step, fade, border;
    };

    /** Chunks separated ahead of time while the audio is still coming in (Delta records from
        Logic in real time, and the model is faster than real time). separateMasked() reuses them
        when each chunk's input turns out to be exactly the same in the finished recording. */
    struct MaskedPrefix
    {
        int chunkLength = 0, step = 0, pad = -1;
        int done = 0;                                               // chunks at i = 0, step, … (in padded time)
        std::vector<juce::uint64> hashes;                           // of each chunk's input
        std::array<std::vector<float>, roformer::numStems * 2> acc; // [stem * 2 + channel], song time
        std::vector<float> counter;
        juce::int64 covered() const noexcept { return (juce::int64) counter.size(); }   // song samples touched so far
        void clear() { *this = MaskedPrefix(); }
    };

    namespace detail
    {
        inline juce::uint64 hashFloats (const float* x, size_t n) noexcept
        {
            juce::uint64 h = 1469598103934665603ull;   // FNV-1a over the bit patterns
            for (size_t i = 0; i < n; ++i)
            {
                juce::uint32 b;
                std::memcpy (&b, x + i, 4);
                h = (h ^ b) * 1099511628211ull;
            }
            return h;
        }

        /** Runs the network on one chunk and adds the weighted stems into the song buffers. */
        class MaskedRunner
        {
        public:
            MaskedRunner (MaskNetwork& n, const MaskedLayout& l)
                : net (n), L (l), T (n.getNumFrames()), stft (l.C)
            {
                window.assign ((size_t) L.C, 1.0f);
                for (int i = 0; i < L.fade; ++i)
                {
                    const float v = L.fade > 1 ? (float) i / (float) (L.fade - 1) : 1.0f;   // linspace (0, 1, fade)
                    window[(size_t) i] = v;
                    window[(size_t) (L.C - 1 - i)] = v;
                }
                chunk.resize ((size_t) (2 * L.C));
                spec.resize ((size_t) roformer::rows * T * 2);
                mask.resize ((size_t) roformer::numStems * roformer::rows * T * 2);
                y.resize ((size_t) (2 * L.C));
            }

            /** The chunk's input buffer (2 × C), filled by the caller. */
            float* input() noexcept { return chunk.data(); }
            juce::uint64 inputHash() const noexcept { return hashFloats (chunk.data(), chunk.size()); }

            /** Chunk at padded position i; keeps k in [k0, k1): dst[s][c][i + k - pad] and counter. */
            bool run (int i, int pad, int k0, int k1, bool first, bool last,
                      float* const (&dst)[roformer::numStems][2], float* counter, juce::String& error)
            {
                const float* chans[2] = { chunk.data(), chunk.data() + L.C };
                stft.forward (chans, spec.data());
                if (! net.run (spec.data(), mask.data(), error))
                    return false;
                auto weight = [&] (int k) { return (first && k < L.fade) || (last && k >= L.C - L.fade) ? 1.0f : window[(size_t) k]; };
                for (int s = 0; s < roformer::numStems; ++s)
                {
                    float* o[2] = { y.data(), y.data() + L.C };
                    stft.inverseMasked (spec.data(), mask.data() + (size_t) s * roformer::rows * T * 2, o);
                    for (int c = 0; c < 2; ++c)
                        for (int k = k0; k < k1; ++k)
                            dst[s][c][i + k - pad] += o[c][k] * weight (k);
                }
                for (int k = k0; k < k1; ++k)
                    counter[i + k - pad] += weight (k);
                return true;
            }

        private:
            MaskNetwork& net;
            const MaskedLayout L;
            const int T;
            RoformerStft stft;
            std::vector<float> window, chunk, spec, mask, y;
        };
    }

    /** Separates chunks of a recording that is still growing, as far as 'available' samples
        (44.1 kHz) allow: only chunks lying wholly inside them, none that could be the last one.
        read (start, n, l, r) fills song samples [start, start + n) (all below 'available').
        'expectedLength' is a lower bound for the final length (decides the padding).
        Returns false on a network error or when shouldStop() says so. */
    inline bool extendMaskedPrefix (MaskNetwork& net, MaskedPrefix& p, int overlaps, juce::int64 available,
                                    const std::function<void (juce::int64, int, float*, float*)>& read,
                                    const std::function<bool()>& shouldStop, juce::String& error)
    {
        const MaskedLayout L (net.getChunkLength(), overlaps);
        if (p.pad < 0)
        {
            p.clear();
            p.chunkLength = L.C;
            p.step = L.step;
            p.pad = L.border;   // the padding of any recording longer than two borders
        }
        if (p.chunkLength != L.C || p.step != L.step)
            return false;
        std::unique_ptr<detail::MaskedRunner> runner;
        std::vector<float> tmpL, tmpR;
        for (;;)
        {
            const juce::int64 i = (juce::int64) p.done * L.step;
            const juce::int64 end = i - p.pad + L.C;            // song samples this chunk reads
            if (end > available || available <= 2 * (juce::int64) L.border || (shouldStop != nullptr && shouldStop()))
                return true;
            if (runner == nullptr)
                runner = std::make_unique<detail::MaskedRunner> (net, L);
            // input: song samples [max(0, i - pad), end), reflected at the start like 'padded'
            const juce::int64 lo = juce::jmax<juce::int64> (0, i - p.pad);
            const int n = (int) (end - lo);
            tmpL.resize ((size_t) n); tmpR.resize ((size_t) n);
            read (lo, n, tmpL.data(), tmpR.data());
            const juce::int64 refl = juce::jmax<juce::int64> (0, p.pad - i);    // mirrored samples needed at the start
            if (refl > 0)
            {
                std::vector<float> mL ((size_t) refl + 1), mR ((size_t) refl + 1);
                read (0, (int) refl + 1, mL.data(), mR.data());
                for (int k = 0; k < L.C; ++k)
                {
                    const juce::int64 idx = i + k - p.pad;
                    const juce::int64 j = idx < 0 ? -idx : idx;
                    const bool mirrored = idx < 0;
                    runner->input()[k]       = mirrored ? mL[(size_t) j] : tmpL[(size_t) (j - lo)];
                    runner->input()[L.C + k] = mirrored ? mR[(size_t) j] : tmpR[(size_t) (j - lo)];
                }
            }
            else
            {
                std::copy (tmpL.begin(), tmpL.end(), runner->input());
                std::copy (tmpR.begin(), tmpR.end(), runner->input() + L.C);
            }
            const juce::uint64 h = runner->inputHash();

            if ((juce::int64) p.counter.size() < end)
            {
                p.counter.resize ((size_t) end, 0.0f);
                for (auto& a : p.acc) a.resize ((size_t) end, 0.0f);
            }
            float* dst[roformer::numStems][2];
            for (int s = 0; s < roformer::numStems; ++s)
                for (int c = 0; c < 2; ++c)
                    dst[s][c] = p.acc[(size_t) (s * 2 + c)].data();
            const int k0 = (int) juce::jmax<juce::int64> (0, p.pad - i);
            if (! runner->run ((int) i, p.pad, k0, L.C, i == 0, false, dst, p.counter.data(), error))
                return false;
            p.hashes.push_back (h);
            ++p.done;
        }
    }

    /** Separates a stereo mix at 44.1 kHz. 'overlaps' = chunks covering each sample (2 = the
        model's default). 'out' receives numModelSources stereo buffers in Demucs' source order.
        Memory: the chunks are added straight into 'out' (no second copy of the song).
        'prefix' (optional): chunks already separated while recording; used (and emptied) when
        every one of them had exactly the same input as here. */
    inline bool separateMasked (MaskNetwork& net, const juce::AudioBuffer<float>& mixIn,
                                std::array<juce::AudioBuffer<float>, numModelSources>& out,
                                int overlaps, const ProgressFn& progress, juce::String& error,
                                MaskedPrefix* prefix = nullptr, int* reusedChunks = nullptr)
    {
        constexpr int numStems = roformer::numStems;
        const int len = mixIn.getNumSamples();
        if (reusedChunks != nullptr) *reusedChunks = 0;
        if (len <= 0)
        {
            error = "empty input";
            return false;
        }

        const MaskedLayout L (net.getChunkLength(), overlaps);
        const int C = L.C, step = L.step;
        const int pad = L.pad (len);
        const int total = len + 2 * pad;
        const float* src[2] = { mixIn.getReadPointer (0), mixIn.getReadPointer (juce::jmin (1, mixIn.getNumChannels() - 1)) };
        auto padded = [&] (int c, int i) { return src[c][RoformerStft::reflect (i - pad, len)]; };   // i in [0, total)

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

        detail::MaskedRunner runner (net, L);
        auto fillChunk = [&] (int i, int clen)
        {
            const bool reflectTail = clen > C / 2;
            float* chunk = runner.input();
            for (int c = 0; c < 2; ++c)
                for (int k = 0; k < C; ++k)
                    chunk[(size_t) (c * C + k)] = k < clen ? padded (c, i + k)
                                                           : (reflectTail ? padded (c, i + RoformerStft::reflect (k, clen)) : 0.0f);
        };

        const int runs = (total + step - 1) / step;
        int done = 0, start = 0;

        // chunks separated while recording: reuse them if every input is the same as now
        if (prefix != nullptr && prefix->done > 0 && prefix->chunkLength == C && prefix->step == step && prefix->pad == pad)
        {
            bool same = true;
            for (int n = 0; n < prefix->done && same; ++n)
            {
                const int i = n * step;
                if (i + C >= total || i - pad + C > len) { same = false; break; }   // must be a whole, non-final chunk
                fillChunk (i, C);
                same = runner.inputHash() == prefix->hashes[(size_t) n];
            }
            if (same && prefix->covered() <= len)
            {
                const int n = (int) prefix->covered();
                for (int s = 0; s < numStems; ++s)
                    for (int c = 0; c < 2; ++c)
                    {
                        auto& a = prefix->acc[(size_t) (s * 2 + c)];
                        std::copy (a.begin(), a.begin() + n, dst[s][c]);
                        std::vector<float>().swap (a);
                    }
                std::copy (prefix->counter.begin(), prefix->counter.begin() + n, counter.begin());
                done = prefix->done;
                start = done * step;
                if (reusedChunks != nullptr) *reusedChunks = done;
            }
            prefix->clear();
        }

        for (int i = start; i < total; i += step)
        {
            const int clen = juce::jmin (C, total - i);
            fillChunk (i, clen);
            // only the part of the chunk that lies inside the song (not in the padding) is kept
            const int k0 = juce::jmax (0, pad - i), k1 = juce::jmin (clen, pad + len - i);
            if (! runner.run (i, pad, k0, k1, i == 0, i + C >= total, dst, counter.data(), error))
                return false;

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
