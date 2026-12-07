#pragma once

// Delta – DSP around the neural stem separation network.
//
//  * DemucsStft      – bit-for-bit the same STFT / iSTFT as Demucs' HTDemucs (_spec / _ispec),
//                      so the Core ML network sees exactly what it was trained on.
//  * separate()      – the chunking of demucs.apply.apply_model: overlapping segments with
//                      triangular cross-fades, optional time "shifts" (test-time augmentation).
//  * Refiner         – streaming STFT post-processing of the finished stems: mixture consistency
//                      (soft: keeps the network's phase) or Wiener-style masking of the original
//                      mix (strong: less bleed, more artefacts) so the stems sum to the mix,
//                      lead/backing vocal split, and the analysis shown in the editor
//                      (waveform peaks, spectrogram, chroma for key, onset flux for tempo).
//  * resample()      – offline windowed-sinc resampling (model runs at 44.1 kHz).

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_dsp/juce_dsp.h>
#include <array>
#include <functional>
#include <vector>

namespace delta
{
    constexpr int modelSampleRate = 44100;
    constexpr int nfft = 4096, hop = 1024, nbins = 2048;

    /** Sources in the order the network outputs them (htdemucs_6s). */
    enum ModelSource { mDrums, mBass, mOther, mVocals, mGuitar, mPiano, numModelSources };

    /** Stems as shown and played by the plugin. 'backing' is only used with the vocal split. */
    enum Stem { vocals, backing, drums, bass, guitar, piano, other, numStems };

    inline int stemForModelSource (int s)
    {
        switch (s)
        {
            case mDrums:  return drums;
            case mBass:   return bass;
            case mOther:  return other;
            case mVocals: return vocals;
            case mGuitar: return guitar;
            case mPiano:  return piano;
            default:      return other;
        }
    }

    //==========================================================================
    /** The neural network core (see tools/convert_model.py for the exact contract).
        mix:  planar [2][L]
        spec: [4][nbins][T]           complex-as-channels STFT of mix (L re, L im, R re, R im)
        freq: [S*4][nbins][T]         complex-as-channels spectrogram per source
        time: [S*2][L]                time-branch waveform per source
        Each source = istft(freq) + time. */
    class StemNetwork
    {
    public:
        virtual ~StemNetwork() = default;
        virtual int getSegmentLength() const = 0;
        int getNumFrames() const { return (getSegmentLength() + hop - 1) / hop; }
        virtual bool run (const float* mix, const float* spec, float* freq, float* time, juce::String& error) = 0;
    };

    //==========================================================================
    /** HTDemucs' spectrogram: hann(4096), hop 1024, "normalized" (1/sqrt(N)), reflect padding,
        last bin dropped, 2 frames cropped at each end so T = ceil(L / hop). */
    class DemucsStft
    {
    public:
        explicit DemucsStft (int segmentLength)
            : L (segmentLength), T ((segmentLength + hop - 1) / hop)
        {
            window.resize (nfft);
            for (int n = 0; n < nfft; ++n) // periodic hann, like torch.hann_window
                window[(size_t) n] = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) n / (float) nfft);

            fbuf.resize (2 * nfft);
            x1.resize ((size_t) (T * hop + 2 * pad1));
            x2.resize (x1.size() + nfft);
            ola.resize ((size_t) ((T + 3) * hop + nfft));
            env.assign (ola.size(), 0.0f);
            for (int t = 0; t < T + 4; ++t)
                for (int n = 0; n < nfft; ++n)
                    if ((size_t) (t * hop + n) < env.size())
                        env[(size_t) (t * hop + n)] += window[(size_t) n] * window[(size_t) n];
        }

        int getLength() const noexcept { return L; }
        int getNumFrames() const noexcept { return T; }

        /** x: 2 channels of L samples. spec: [4][nbins][T]. */
        void forward (const float* const* x, float* spec)
        {
            const float norm = 1.0f / std::sqrt ((float) nfft);
            for (int c = 0; c < 2; ++c)
            {
                // x1 = reflect pad (pad1, pad1 + T*hop - L)
                const int n1 = (int) x1.size();
                for (int i = 0; i < n1; ++i)
                    x1[(size_t) i] = x[c][reflect (i - pad1, L)];
                // x2 = torch.stft's centre padding: reflect by nfft/2
                const int n2 = (int) x2.size();
                for (int i = 0; i < n2; ++i)
                    x2[(size_t) i] = x1[(size_t) reflect (i - nfft / 2, n1)];

                float* re = spec + (size_t) (c * 2 + 0) * nbins * T;
                float* im = spec + (size_t) (c * 2 + 1) * nbins * T;
                for (int t = 0; t < T; ++t)
                {
                    const float* src = x2.data() + (size_t) (t + 2) * hop;
                    for (int n = 0; n < nfft; ++n)
                        fbuf[(size_t) n] = src[n] * window[(size_t) n];
                    std::fill (fbuf.begin() + nfft, fbuf.end(), 0.0f);
                    fft.performRealOnlyForwardTransform (fbuf.data(), true);
                    for (int f = 0; f < nbins; ++f)
                    {
                        re[(size_t) f * T + t] = fbuf[(size_t) (2 * f)] * norm;
                        im[(size_t) f * T + t] = fbuf[(size_t) (2 * f + 1)] * norm;
                    }
                }
            }
        }

        /** cac: [4][nbins][T] for one source. out: 2 channels of L samples (overwritten). */
        void inverse (const float* cac, float* const* out)
        {
            const float norm = std::sqrt ((float) nfft);
            for (int c = 0; c < 2; ++c)
            {
                const float* re = cac + (size_t) (c * 2 + 0) * nbins * T;
                const float* im = cac + (size_t) (c * 2 + 1) * nbins * T;
                std::fill (ola.begin(), ola.end(), 0.0f);
                for (int t = 0; t < T; ++t)
                {
                    for (int f = 0; f < nbins; ++f)
                    {
                        fbuf[(size_t) (2 * f)]     = re[(size_t) f * T + t];
                        fbuf[(size_t) (2 * f + 1)] = im[(size_t) f * T + t];
                    }
                    fbuf[(size_t) (2 * nbins)] = 0.0f;       // Nyquist bin (dropped by the model)
                    fbuf[(size_t) (2 * nbins + 1)] = 0.0f;
                    fbuf[1] = 0.0f;                            // DC has no imaginary part for irfft
                    fft.performRealOnlyInverseTransform (fbuf.data());
                    float* dst = ola.data() + (size_t) (t + 2) * hop;
                    for (int n = 0; n < nfft; ++n)
                        dst[n] += fbuf[(size_t) n] * window[(size_t) n] * norm;
                }
                const int offset = nfft / 2 + pad1;
                for (int i = 0; i < L; ++i)
                {
                    const size_t j = (size_t) (i + offset);
                    out[c][i] = ola[j] / juce::jmax (1.0e-11f, env[j]);
                }
            }
        }

    private:
        static int reflect (int i, int n) noexcept
        {
            // numpy/torch "reflect": no edge repeat
            while (i < 0 || i >= n)
            {
                if (i < 0) i = -i;
                if (i >= n) i = 2 * (n - 1) - i;
            }
            return i;
        }

        static constexpr int pad1 = hop / 2 * 3;
        const int L, T;
        juce::dsp::FFT fft { 12 };
        std::vector<float> window, fbuf, x1, x2, ola, env;
    };

    //==========================================================================
    struct SeparationOptions
    {
        float overlap = 0.25f;   // demucs default
        int shifts = 0;          // 0/1 = none; N > 1: average N time-shifted passes (max 0.5 s)
    };

    /** Called with 0..1. Return false to cancel. */
    using ProgressFn = std::function<bool (float)>;

    namespace detail
    {
        struct ChunkRunner
        {
            ChunkRunner (StemNetwork& n) : net (n), stft (n.getSegmentLength())
            {
                const int L = net.getSegmentLength(), T = stft.getNumFrames();
                mix.resize ((size_t) (2 * L));
                spec.resize ((size_t) (4 * nbins * T));
                freq.resize ((size_t) (numModelSources * 4 * nbins * T));
                time.resize ((size_t) (numModelSources * 2 * L));
                tmp.resize ((size_t) (2 * L));
                weight.resize ((size_t) L);
                const int half = L / 2;
                for (int i = 0; i < L; ++i)
                    weight[(size_t) i] = (float) (i < half ? i + 1 : L - i) / (float) half;
            }

            static int numRuns (int len, int L, float overlap)
            {
                const int stride = juce::jmax (1, (int) ((1.0f - overlap) * (float) L));
                return (len + stride - 1) / stride;
            }

            /** apply_model(split=True) on x[2][len]. The finished (cross-faded) result times 'gain'
                is added into out[s*2+c][i - outShift] for 0 <= i - outShift < outLen. */
            bool apply (const float* const* x, int len, float* const* out, int outShift, int outLen,
                        float gain, float overlap, const std::function<bool()>& tick, juce::String& error)
            {
                const int L = net.getSegmentLength(), T = stft.getNumFrames();
                const int stride = juce::jmax (1, (int) ((1.0f - overlap) * (float) L));

                // the cross-fade weights are known up front, so normalise while accumulating
                std::vector<float> sumw ((size_t) len, 0.0f);
                for (int offset = 0; offset < len; offset += stride)
                    for (int i = 0, clen = juce::jmin (L, len - offset); i < clen; ++i)
                        sumw[(size_t) (offset + i)] += weight[(size_t) i];

                for (int offset = 0; offset < len; offset += stride)
                {
                    const int clen = juce::jmin (L, len - offset);
                    const int start = offset - (L - clen) / 2;     // TensorChunk.padded: centred, real context
                    for (int c = 0; c < 2; ++c)
                        for (int i = 0; i < L; ++i)
                        {
                            const int j = start + i;
                            mix[(size_t) (c * L + i)] = (j >= 0 && j < len) ? x[c][j] : 0.0f;
                        }

                    const float* chans[2] = { mix.data(), mix.data() + L };
                    stft.forward (chans, spec.data());
                    if (! net.run (mix.data(), spec.data(), freq.data(), time.data(), error))
                        return false;

                    const int trim = (L - clen) / 2;              // center_trim
                    const int i0 = juce::jmax (0, outShift - offset);
                    const int i1 = juce::jmin (clen, outShift + outLen - offset);
                    for (int s = 0; s < numModelSources; ++s)
                    {
                        float* o[2] = { tmp.data(), tmp.data() + L };
                        stft.inverse (freq.data() + (size_t) s * 4 * nbins * T, o);
                        for (int c = 0; c < 2; ++c)
                        {
                            const float* tb = time.data() + (size_t) (s * 2 + c) * L;
                            float* dst = out[s * 2 + c] + (offset - outShift);
                            for (int i = i0; i < i1; ++i)
                                dst[i] += gain * weight[(size_t) i] / juce::jmax (1.0e-9f, sumw[(size_t) (offset + i)])
                                          * (o[c][trim + i] + tb[trim + i]);
                        }
                    }

                    if (! tick())
                    {
                        error = "cancelled";
                        return false;
                    }
                }
                return true;
            }

            StemNetwork& net;
            DemucsStft stft;
            std::vector<float> mix, spec, freq, time, tmp, weight;
        };
    }

    /** Separates a stereo mix at 44.1 kHz into the network's sources.
        'out' receives numModelSources stereo buffers of the same length as 'mix'. */
    inline bool separate (StemNetwork& net, const juce::AudioBuffer<float>& mixIn,
                          std::array<juce::AudioBuffer<float>, numModelSources>& out,
                          SeparationOptions opt, const ProgressFn& progress, juce::String& error)
    {
        const int len = mixIn.getNumSamples();
        const int L = net.getSegmentLength();
        if (len <= 0)
        {
            error = "empty input";
            return false;
        }

        // demucs separate.py: normalise by the mono reference's mean / std
        double sum = 0.0, sum2 = 0.0;
        const float* inL = mixIn.getReadPointer (0);
        const float* inR = mixIn.getReadPointer (juce::jmin (1, mixIn.getNumChannels() - 1));
        for (int i = 0; i < len; ++i)
        {
            const double r = 0.5 * ((double) inL[i] + (double) inR[i]);
            sum += r;
            sum2 += r * r;
        }
        const double mean = sum / len;
        const double var = juce::jmax (0.0, (sum2 - sum * sum / len) / juce::jmax (1, len - 1));
        const float sd = (float) juce::jmax (1.0e-4, std::sqrt (var));

        const int shifts = juce::jmax (1, opt.shifts);
        const int maxShift = shifts > 1 ? modelSampleRate / 2 : 0;
        const int padLen = len + 2 * maxShift;

        std::vector<float> padded[2];
        for (int c = 0; c < 2; ++c)
        {
            padded[c].assign ((size_t) padLen, 0.0f);
            const float* src = c == 0 ? inL : inR;
            for (int i = 0; i < len; ++i)
                padded[c][(size_t) (maxShift + i)] = (src[i] - (float) mean) / sd;
        }

        // accumulate straight into 'out' (no second copy of the song)
        float* acc[numModelSources * 2];
        for (int s = 0; s < numModelSources; ++s)
        {
            out[(size_t) s].setSize (2, len, false, true, false);
            out[(size_t) s].clear();
            for (int c = 0; c < 2; ++c)
                acc[s * 2 + c] = out[(size_t) s].getWritePointer (c);
        }

        // deterministic, evenly spread shifts (demucs draws them at random)
        auto shiftOffset = [&] (int k) { return shifts > 1 ? (int) ((k + 0.5) / shifts * maxShift) : 0; };

        detail::ChunkRunner runner (net);
        int totalRuns = 0;
        for (int k = 0; k < shifts; ++k)
            totalRuns += detail::ChunkRunner::numRuns (len + maxShift - shiftOffset (k), L, opt.overlap);
        int done = 0;
        auto tick = [&] { ++done; return progress == nullptr || progress ((float) done / (float) juce::jmax (1, totalRuns)); };

        for (int k = 0; k < shifts; ++k)
        {
            const int offset = shiftOffset (k);
            const int plen = len + maxShift - offset;
            const float* x[2] = { padded[0].data() + offset, padded[1].data() + offset };
            if (! runner.apply (x, plen, acc, maxShift - offset, len, 1.0f / (float) shifts, opt.overlap, tick, error))
                return false;
        }

        for (int s = 0; s < numModelSources * 2; ++s)
            for (int i = 0; i < len; ++i)
                acc[s][i] = acc[s][i] * sd + (float) mean / (float) numModelSources;
        return true;
    }

    //==========================================================================
    /** Offline band-limited resampling: Kaiser-windowed sinc (±32 zero crossings, beta 9),
        cut-off just below the lower Nyquist, so downsampling does not alias. ~100 dB clean.
        Output sample k only depends on input samples around k * ratio, so a recording that is
        still growing can be resampled piece by piece (see 'safeOutputs'), bit for bit the same
        as resampling the whole thing afterwards. */
    class Resampler
    {
    public:
        Resampler (double inRate, double outRate)
            : ratio (inRate / outRate), cut (0.97 * juce::jmin (1.0, 1.0 / ratio)),
              H ((int) std::ceil (zeros / cut))
        {
            const double beta = 9.0;
            auto bessel0 = [] (double x)
            {
                double sum = 1.0, term = 1.0;
                for (int k = 1; k < 40; ++k) { term *= (x / (2.0 * k)) * (x / (2.0 * k)); sum += term; }
                return sum;
            };
            const double i0b = bessel0 (beta);
            table.resize ((size_t) (H * P + 2));
            for (int i = 0; i <= H * P + 1; ++i)
            {
                const double u = (double) i / P;                     // distance in input samples
                const double x = cut * u;
                const double sinc = x == 0.0 ? 1.0 : std::sin (juce::MathConstants<double>::pi * x) / (juce::MathConstants<double>::pi * x);
                const double r = u / H;
                const double w = r < 1.0 ? bessel0 (beta * std::sqrt (1.0 - r * r)) / i0b : 0.0;
                table[(size_t) i] = (float) (cut * sinc * w);
            }
            w.resize ((size_t) (2 * H + 2));
        }

        static bool isIdentity (double inRate, double outRate) noexcept { return std::abs (inRate - outRate) < 0.01; }
        juce::int64 outputLength (juce::int64 inLen) const { return (juce::int64) std::ceil ((double) inLen / ratio); }
        /** Input samples [first, last] that output sample k reads. */
        juce::int64 firstInput (juce::int64 k) const { return (juce::int64) std::floor ((double) k * ratio) - H + 1; }
        juce::int64 lastInput (juce::int64 k) const  { return (juce::int64) std::floor ((double) k * ratio) + H; }
        /** Outputs that are final once 'have' input samples exist (more input does not change them). */
        juce::int64 safeOutputs (juce::int64 have) const
        {
            juce::int64 k = juce::jmax<juce::int64> (0, (juce::int64) ((double) (have - H) / ratio) - 2);
            while (lastInput (k) <= have - 1) ++k;
            while (k > 0 && lastInput (k - 1) > have - 1) --k;
            return k;
        }

        /** Output samples [k0, k0 + n) of an input of inLen samples per channel; x[c] points at
            input sample x0, and must hold every sample the outputs read (clamped to [0, inLen)). */
        void process (const float* const* x, int numChannels, juce::int64 x0, juce::int64 inLen,
                      juce::int64 k0, int n, float* const* out)
        {
            for (int i = 0; i < n; ++i)
            {
                const juce::int64 k = k0 + i;
                const double t = (double) k * ratio;
                const juce::int64 j0 = (juce::int64) std::floor (t) - H + 1, j1 = (juce::int64) std::floor (t) + H;
                for (juce::int64 j = j0; j <= j1; ++j)
                    w[(size_t) (j - j0)] = kernel (t - (double) j);
                const juce::int64 a = juce::jmax<juce::int64> (0, j0), b = juce::jmin (inLen - 1, j1);
                for (int c = 0; c < numChannels; ++c)
                {
                    double acc = 0.0;
                    for (juce::int64 j = a; j <= b; ++j)
                        acc += (double) x[c][j - x0] * w[(size_t) (j - j0)];
                    out[c][i] = (float) acc;
                }
            }
        }

    private:
        static constexpr int zeros = 32;
        static constexpr int P = 1024;                          // table resolution per input sample
        const double ratio, cut;                                // input samples per output sample; fraction of the input Nyquist
        const int H;                                            // half-width in input samples
        std::vector<float> table, w;

        float kernel (double u) const
        {
            u = std::abs (u) * P;
            const int k = (int) u;
            if (k >= H * P) return 0.0f;
            const float f = (float) (u - k);
            return table[(size_t) k] + f * (table[(size_t) k + 1] - table[(size_t) k]);
        }
    };

    inline juce::AudioBuffer<float> resample (const juce::AudioBuffer<float>& in, double inRate, double outRate)
    {
        if (Resampler::isIdentity (inRate, outRate) || in.getNumSamples() == 0)
            return in;
        Resampler rs (inRate, outRate);
        const int inLen = in.getNumSamples();
        const int outLen = (int) rs.outputLength (inLen);
        juce::AudioBuffer<float> out (in.getNumChannels(), outLen);
        rs.process (in.getArrayOfReadPointers(), in.getNumChannels(), 0, inLen, 0, outLen, out.getArrayOfWritePointers());
        return out;
    }

    //==========================================================================
    /** Results of the analysis pass, shown in the editor. */
    struct Analysis
    {
        static constexpr int numBuckets = 1600;  // waveform / spectrogram columns over the whole song
        static constexpr int numBands = 96;      // spectrogram rows (log frequency)

        std::array<std::vector<float>, numStems> peakMin, peakMax;   // numBuckets each
        std::array<std::vector<juce::uint8>, numStems> spectro;      // numBuckets * numBands, row-major by bucket
        std::array<float, numStems> rmsDb {};
        std::array<bool, numStems> present {};
        float bpm = 0.0f;
        int key = -1;              // 0..11 = C..B major, 12..23 = C..B minor
        float keyConfidence = 0.0f;

        static juce::String keyName (int k)
        {
            static const char* names[] = { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
            if (k < 0) return "–";
            return juce::String (names[k % 12]) + (k < 12 ? "-dur" : "-moll");
        }
    };

    //==========================================================================
    /** Estimates tempo from an onset-strength envelope (frames per second = fps). */
    inline float estimateTempo (const std::vector<float>& flux, double fps)
    {
        if (flux.size() < 64)
            return 0.0f;
        // remove slow trend, keep positive part
        std::vector<float> e (flux.size());
        double run = 0.0;
        const int w = juce::jmax (1, (int) (fps * 0.5));
        for (size_t i = 0; i < flux.size(); ++i)
        {
            run += flux[i];
            if (i >= (size_t) w) run -= flux[i - (size_t) w];
            const float m = (float) (run / juce::jmin ((size_t) w, i + 1));
            e[i] = juce::jmax (0.0f, flux[i] - m);
        }

        const int lagMin = (int) std::floor (fps * 60.0 / 200.0), lagMax = (int) std::ceil (fps * 60.0 / 55.0);
        std::vector<double> ac ((size_t) lagMax + 2, 0.0);
        for (int lag = lagMin; lag <= lagMax + 1; ++lag)
        {
            double s = 0.0;
            for (size_t i = (size_t) lag; i < e.size(); ++i)
                s += (double) e[i] * e[i - (size_t) lag];
            ac[(size_t) lag] = s / (double) (e.size() - (size_t) lag);
        }

        // combine each lag with its double (beat + bar-level evidence), weight towards ~120 BPM
        int best = -1;
        double bestScore = 0.0;
        for (int lag = lagMin + 1; lag <= lagMax; ++lag)
        {
            const double bpm = 60.0 * fps / lag;
            const double prior = std::exp (-0.5 * std::pow (std::log2 (bpm / 120.0) / 0.9, 2.0));
            const int lag2 = lag * 2;
            const double a2 = lag2 < (int) e.size() ? [&]
            {
                double s = 0.0;
                for (size_t i = (size_t) lag2; i < e.size(); ++i) s += (double) e[i] * e[i - (size_t) lag2];
                return s / (double) (e.size() - (size_t) lag2);
            }() : 0.0;
            const double score = (ac[(size_t) lag] + 0.5 * a2) * prior;
            if (score > bestScore && ac[(size_t) lag] >= ac[(size_t) lag - 1] && ac[(size_t) lag] >= ac[(size_t) lag + 1])
            {
                bestScore = score;
                best = lag;
            }
        }
        if (best < 0)
            return 0.0f;

        // parabolic interpolation of the peak
        const double a = ac[(size_t) best - 1], b = ac[(size_t) best], c = ac[(size_t) best + 1];
        const double den = a - 2.0 * b + c;
        const double d = std::abs (den) > 1.0e-12 ? juce::jlimit (-0.5, 0.5, 0.5 * (a - c) / den) : 0.0;
        return (float) (60.0 * fps / ((double) best + d));
    }

    /** Krumhansl–Schmuckler key estimate from a 12-bin chroma vector. */
    inline int estimateKey (const std::array<double, 12>& chroma, float& confidence)
    {
        static const double major[] = { 6.35, 2.23, 3.48, 2.33, 4.38, 4.09, 2.52, 5.19, 2.39, 3.66, 2.29, 2.88 };
        static const double minor[] = { 6.33, 2.68, 3.52, 5.38, 2.60, 3.53, 2.54, 4.75, 3.98, 2.69, 3.34, 3.17 };
        auto corr = [&] (const double* prof, int root)
        {
            double mx = 0, my = 0;
            for (int i = 0; i < 12; ++i) { mx += chroma[(size_t) i]; my += prof[i]; }
            mx /= 12; my /= 12;
            double sxy = 0, sxx = 0, syy = 0;
            for (int i = 0; i < 12; ++i)
            {
                const double x = chroma[(size_t) ((i + root) % 12)] - mx, y = prof[i] - my;
                sxy += x * y; sxx += x * x; syy += y * y;
            }
            return sxx > 0 && syy > 0 ? sxy / std::sqrt (sxx * syy) : 0.0;
        };
        int best = -1;
        double bestR = -2.0, second = -2.0;
        for (int k = 0; k < 24; ++k)
        {
            const double r = corr (k < 12 ? major : minor, k % 12);
            if (r > bestR) { second = bestR; bestR = r; best = k; }
            else if (r > second) second = r;
        }
        confidence = (float) juce::jlimit (0.0, 1.0, (bestR - second) * 5.0 + 0.3 * bestR);
        return bestR > 0.2 ? best : -1;
    }

    //==========================================================================
    /** Bit per Stem (1 << vocals, …). 'backing' follows 'vocals'. */
    constexpr int allInstruments = (1 << vocals) | (1 << drums) | (1 << bass) | (1 << guitar) | (1 << piano) | (1 << other);

    struct RefineOptions
    {
        int refine = 1;            // 0 = raw network output, 1 = soft (mixture consistency), 2 = strong (sharp masks on the mix)
        bool splitVocals = false;  // lead (centre) / backing (sides) from the vocal stem
        float leadWidth = 0.5f;    // 0..1: how strictly "centre" is defined for the lead
        int instruments = allInstruments; // which stems exist; everything else is shared out among them
    };

    /** Streaming STFT post-processing. Pulls the mix and the raw sources block by block,
        pushes finished stems block by block, and collects the analysis. */
    class Refiner
    {
    public:
        /** Reads 'n' samples from 'start' (may be outside the signal: fill zeros) for signal
            'which' (0 = mix, 1 + s = raw model source s) into l / r. */
        using ReadFn = std::function<void (int which, juce::int64 start, int n, float* l, float* r)>;
        /** Receives finished output for all stems: [stem][channel] pointers to n samples. */
        using WriteFn = std::function<bool (const float* const* const* stems, int n)>;

        Refiner (double sr, juce::int64 len, RefineOptions o) : sampleRate (sr), length (len), opt (o)
        {
            window.resize (nfft);
            for (int n = 0; n < nfft; ++n) // sqrt-hann analysis & synthesis: product = hann, sum at hop N/4 = 2
                window[(size_t) n] = std::sqrt (0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) n / (float) nfft));

            const double fLo = 30.0, fHi = juce::jmin (16000.0, sampleRate * 0.5 - 100.0);
            bandOf.assign (nfft / 2 + 1, -1);
            for (int b = 1; b < nfft / 2; ++b)
            {
                const double f = b * sampleRate / nfft;
                if (f >= fLo && f <= fHi)
                    bandOf[(size_t) b] = juce::jlimit (0, Analysis::numBands - 1,
                                                       (int) (std::log (f / fLo) / std::log (fHi / fLo) * Analysis::numBands));
            }
            pitchOf.assign (nfft / 2 + 1, -1);
            for (int b = 1; b < nfft / 2; ++b)
            {
                const double f = b * sampleRate / nfft;
                if (f >= 55.0 && f <= 2000.0)
                    pitchOf[(size_t) b] = ((int) std::lround (12.0 * std::log2 (f / 440.0)) + 69 + 1200) % 12;
            }

            for (int s = 0; s < numStems; ++s)
            {
                analysis.peakMin[(size_t) s].assign (Analysis::numBuckets, 0.0f);
                analysis.peakMax[(size_t) s].assign (Analysis::numBuckets, 0.0f);
                spec[(size_t) s].assign ((size_t) Analysis::numBuckets * Analysis::numBands, -120.0f);
            }
        }

        bool run (const ReadFn& read, const WriteFn& write, const ProgressFn& progress)
        {
            constexpr int block = 64 * hop;
            const int numIn = 1 + numModelSources;
            juce::AudioBuffer<float> in (numIn * 2, block + nfft);
            juce::AudioBuffer<float> acc (numStems * 2, block + nfft);
            acc.clear();
            std::vector<float> fb ((size_t) (2 * nfft));
            std::vector<std::array<std::vector<float>, 2>> X ((size_t) numIn);   // interleaved complex spectra
            for (auto& x : X) for (auto& c : x) c.resize ((size_t) (2 * (nfft / 2 + 1)));
            std::array<std::array<std::vector<float>, 2>, numStems> Y;
            for (auto& y : Y) for (auto& c : y) c.resize ((size_t) (2 * (nfft / 2 + 1)));
            std::vector<float> prevDrumMag ((size_t) (nfft / 2 + 1), 0.0f);

            // Frame t covers samples [t*hop - (nfft - hop), t*hop + hop): output up to sample p is
            // final once all frames touching it are done.
            const juce::int64 firstFrameStart = -(juce::int64) (nfft - hop);
            const juce::int64 numFrames = (length + hop - 1) / hop + (nfft / hop - 1);
            juce::int64 outPos = 0;            // next sample to write
            juce::int64 accStart = firstFrameStart; // sample index of acc[0]
            const int bins = nfft / 2 + 1;
            const float olaNorm = 0.5f;        // sum of hann at hop N/4 is 2

            for (juce::int64 t0 = 0; t0 < numFrames; t0 += block / hop)
            {
                const juce::int64 t1 = juce::jmin (numFrames, t0 + block / hop);
                const juce::int64 rs = firstFrameStart + t0 * hop;           // read start
                const int rn = (int) ((t1 - t0 - 1) * hop + nfft);

                for (int k = 0; k < numIn; ++k)
                    read (k, rs, rn, in.getWritePointer (k * 2), in.getWritePointer (k * 2 + 1));

                for (juce::int64 t = t0; t < t1; ++t)
                {
                    const int off = (int) ((t - t0) * hop);
                    for (int k = 0; k < numIn; ++k)
                        for (int c = 0; c < 2; ++c)
                        {
                            const float* src = in.getReadPointer (k * 2 + c) + off;
                            for (int n = 0; n < nfft; ++n) fb[(size_t) n] = src[n] * window[(size_t) n];
                            std::fill (fb.begin() + nfft, fb.end(), 0.0f);
                            fft.performRealOnlyForwardTransform (fb.data(), true);
                            std::copy (fb.begin(), fb.begin() + 2 * bins, X[(size_t) k][(size_t) c].begin());
                        }

                    processFrame (X, Y, bins);
                    analyseFrame (Y, bins, firstFrameStart + t * hop, prevDrumMag);

                    // overlap-add into acc
                    const int accOff = (int) (firstFrameStart + t * hop - accStart);
                    for (int s = 0; s < numStems; ++s)
                        for (int c = 0; c < 2; ++c)
                        {
                            std::copy (Y[(size_t) s][(size_t) c].begin(), Y[(size_t) s][(size_t) c].end(), fb.begin());
                            fft.performRealOnlyInverseTransform (fb.data());
                            float* d = acc.getWritePointer (s * 2 + c) + accOff;
                            for (int n = 0; n < nfft; ++n) d[n] += fb[(size_t) n] * window[(size_t) n] * olaNorm;
                        }
                }

                // everything before the next frame's start is final
                const juce::int64 nextFrameStart = firstFrameStart + t1 * hop;
                const juce::int64 finalEnd = juce::jmin (length, t1 >= numFrames ? length : nextFrameStart);
                if (finalEnd > outPos)
                {
                    const int n = (int) (finalEnd - outPos);
                    const int from = (int) (outPos - accStart);
                    std::array<std::array<const float*, 2>, numStems> ptrs;
                    std::array<const float* const*, numStems> pp;
                    for (int s = 0; s < numStems; ++s)
                    {
                        for (int c = 0; c < 2; ++c) ptrs[(size_t) s][(size_t) c] = acc.getReadPointer (s * 2 + c) + from;
                        pp[(size_t) s] = ptrs[(size_t) s].data();
                    }
                    analyseOutput (pp.data(), outPos, n);
                    if (! write (pp.data(), n))
                        return false;
                    outPos = finalEnd;
                }

                // shift acc so it starts at nextFrameStart
                const int shift = (int) (nextFrameStart - accStart);
                for (int ch = 0; ch < acc.getNumChannels(); ++ch)
                {
                    float* d = acc.getWritePointer (ch);
                    const int keep = acc.getNumSamples() - shift;
                    std::memmove (d, d + shift, sizeof (float) * (size_t) keep);
                    std::fill (d + keep, d + acc.getNumSamples(), 0.0f);
                }
                accStart = nextFrameStart;

                if (progress != nullptr && ! progress ((float) t1 / (float) numFrames))
                    return false;
            }

            finishAnalysis();
            return true;
        }

        Analysis analysis;

    private:
        void processFrame (const std::vector<std::array<std::vector<float>, 2>>& X,
                           std::array<std::array<std::vector<float>, 2>, numStems>& Y, int bins)
        {
            const auto& mix = X[0];
            for (auto& y : Y) for (auto& c : y) std::fill (c.begin(), c.end(), 0.0f);

            // Chosen instruments (the user said what plays): the others get nothing, and what the
            // network gave them is shared out among the chosen ones by who owns each bin.
            bool chosen[numModelSources];
            int numChosen = 0;
            for (int s = 0; s < numModelSources; ++s)
                numChosen += (chosen[s] = (opt.instruments & (1 << stemForModelSource (s))) != 0) ? 1 : 0;
            if (numChosen == 0)
                for (auto& c : chosen) { c = true; ++numChosen; }
            const bool allChosen = numChosen == numModelSources;

            auto power = [&X] (int s, size_t re, size_t im)
            {
                const auto& x = X[(size_t) (1 + s)];
                return x[0][re] * x[0][re] + x[0][im] * x[0][im] + x[1][re] * x[1][re] + x[1][im] * x[1][im];
            };

            // fallback for bins where none of the chosen instruments has energy: the one most present in this frame
            double frameFloor[numModelSources] = {};
            if (! allChosen)
            {
                for (int s = 0; s < numModelSources; ++s)
                    if (chosen[s])
                    {
                        double e = 0.0;
                        for (int b = 0; b < bins; ++b) e += power (s, (size_t) (2 * b), (size_t) (2 * b + 1));
                        frameFloor[s] = 1.0e-4 * e / bins + 1.0e-30;
                    }
            }

            for (int b = 0; b < bins; ++b)
            {
                const size_t re = (size_t) (2 * b), im = re + 1;
                double p[numModelSources];
                double sum = 0.0;
                for (int s = 0; s < numModelSources; ++s)
                {
                    if (! chosen[s]) { p[s] = 0.0; continue; }
                    double pw = power (s, re, im);
                    if (! allChosen) pw += frameFloor[s];
                    p[s] = opt.refine >= 2 ? pw * pw : pw;
                    sum += p[s];
                }

                // What the chosen stems lack, shared by the same weights. Raw: the unchosen sources' audio.
                // Soft: everything up to the mix, so the stems sum to it. The network's own phase and
                // amplitude are kept: masking the mix instead gives each stem the phase (and the
                // fluctuations) of whatever is louder in that bin, which sounds "under water" – measured
                // on a real vocal + acoustic guitar recording it cost the guitar 6.6 dB SDR.
                float restRe[2] = { 0.0f, 0.0f }, restIm[2] = { 0.0f, 0.0f };
                if (opt.refine == 0 && ! allChosen)
                    for (int s = 0; s < numModelSources; ++s)
                        if (! chosen[s])
                            for (int c = 0; c < 2; ++c)
                            {
                                restRe[c] += X[(size_t) (1 + s)][(size_t) c][re];
                                restIm[c] += X[(size_t) (1 + s)][(size_t) c][im];
                            }
                if (opt.refine == 1)
                    for (int c = 0; c < 2; ++c)
                    {
                        restRe[c] = mix[(size_t) c][re];
                        restIm[c] = mix[(size_t) c][im];
                        for (int s = 0; s < numModelSources; ++s)
                            if (chosen[s])
                            {
                                restRe[c] -= X[(size_t) (1 + s)][(size_t) c][re];
                                restIm[c] -= X[(size_t) (1 + s)][(size_t) c][im];
                            }
                    }

                for (int s = 0; s < numModelSources; ++s)
                {
                    if (! chosen[s])
                        continue;
                    const int st = stemForModelSource (s);
                    const float m = sum > 1.0e-30 ? (float) (p[s] / sum) : 1.0f / (float) numChosen;
                    for (int c = 0; c < 2; ++c)
                    {
                        if (opt.refine <= 1)
                        {
                            Y[(size_t) st][(size_t) c][re] = X[(size_t) (1 + s)][(size_t) c][re] + m * restRe[c];
                            Y[(size_t) st][(size_t) c][im] = X[(size_t) (1 + s)][(size_t) c][im] + m * restIm[c];
                        }
                        else
                        {
                            // mask the mix: stems sum to the original, bleed is pushed to its owner
                            Y[(size_t) st][(size_t) c][re] = m * mix[(size_t) c][re];
                            Y[(size_t) st][(size_t) c][im] = m * mix[(size_t) c][im];
                        }
                    }
                }

                if (opt.splitVocals)
                {
                    // Avendano/Jot centre extraction: similarity of L and R decides how much is "lead".
                    auto& v = Y[vocals];
                    const float lr = v[0][re], li = v[0][im], rr = v[1][re], ri = v[1][im];
                    const float cross = std::sqrt ((lr * rr + li * ri) * (lr * rr + li * ri) + (li * rr - lr * ri) * (li * rr - lr * ri));
                    const float e = lr * lr + li * li + rr * rr + ri * ri;
                    const float sim = e > 1.0e-20f ? 2.0f * cross / e : 0.0f;            // 1 = identical, 0 = one side only
                    const float pl = lr * lr + li * li, pr = rr * rr + ri * ri;
                    const float bal = e > 1.0e-20f ? std::abs (pl - pr) / e : 0.0f;       // 0 = centred
                    const float centre = sim * (1.0f - bal);
                    const float k = 1.0f + 7.0f * opt.leadWidth;
                    const float g = std::pow (juce::jlimit (0.0f, 1.0f, centre), k);
                    const float mr = 0.5f * (lr + rr) * g, mi = 0.5f * (li + ri) * g;     // lead = centred mid part
                    for (int c = 0; c < 2; ++c)
                    {
                        Y[backing][(size_t) c][re] = v[(size_t) c][re] - mr;
                        Y[backing][(size_t) c][im] = v[(size_t) c][im] - mi;
                        v[(size_t) c][re] = mr;
                        v[(size_t) c][im] = mi;
                    }
                }
            }
        }

        void analyseFrame (const std::array<std::array<std::vector<float>, 2>, numStems>& Y, int bins,
                           juce::int64 frameStart, std::vector<float>& prevDrumMag)
        {
            const juce::int64 centre = frameStart + nfft / 2;
            if (centre < 0 || centre >= length)
                return;
            const int bucket = (int) juce::jlimit<juce::int64> (0, Analysis::numBuckets - 1, centre * Analysis::numBuckets / juce::jmax<juce::int64> (1, length));
            float bandMax[Analysis::numBands];

            // tempo from the drums – or, without drums in the song, from all stems together
            const bool drumsChosen = (opt.instruments & (1 << drums)) != 0;
            if (! drumsChosen)
                std::fill (onsetPower.begin(), onsetPower.end(), 0.0f);
            double flux = 0.0;
            for (int s = 0; s < numStems; ++s)
            {
                std::fill (std::begin (bandMax), std::end (bandMax), 0.0f);
                for (int b = 1; b < bins - 1; ++b)
                {
                    const size_t re = (size_t) (2 * b), im = re + 1;
                    const float pw = Y[(size_t) s][0][re] * Y[(size_t) s][0][re] + Y[(size_t) s][0][im] * Y[(size_t) s][0][im]
                                   + Y[(size_t) s][1][re] * Y[(size_t) s][1][re] + Y[(size_t) s][1][im] * Y[(size_t) s][1][im];
                    if (const int band = bandOf[(size_t) b]; band >= 0)
                        bandMax[band] = juce::jmax (bandMax[band], pw);
                    if (s != drums && s != bass && pitchOf[(size_t) b] >= 0)
                        chroma[(size_t) pitchOf[(size_t) b]] += std::sqrt (pw);
                    else if (s == bass && pitchOf[(size_t) b] >= 0)
                        chroma[(size_t) pitchOf[(size_t) b]] += 0.5 * std::sqrt (pw);
                    if (! drumsChosen)
                        onsetPower[(size_t) b] += pw;
                    else if (s == drums)
                    {
                        const float m = std::log1p (100.0f * std::sqrt (pw));
                        flux += juce::jmax (0.0f, m - prevDrumMag[(size_t) b]);
                        prevDrumMag[(size_t) b] = m;
                    }
                }
                if (! drumsChosen && s == numStems - 1)
                    for (int b = 1; b < bins - 1; ++b)
                    {
                        const float m = std::log1p (100.0f * std::sqrt (onsetPower[(size_t) b]));
                        flux += juce::jmax (0.0f, m - prevDrumMag[(size_t) b]);
                        prevDrumMag[(size_t) b] = m;
                    }
                auto& sp = spec[(size_t) s];
                for (int band = 0; band < Analysis::numBands; ++band)
                {
                    // power of a full-scale sine in one bin with sqrt-hann window ≈ (N/4)^2 * 2 channels
                    const float db = 10.0f * std::log10 (bandMax[band] / (float) (nfft * nfft / 8) + 1.0e-12f);
                    float& cell = sp[(size_t) bucket * Analysis::numBands + (size_t) band];
                    cell = juce::jmax (cell, db);
                }
            }
            onset.push_back ((float) flux);
        }

        void analyseOutput (const float* const* const* stems, juce::int64 pos, int n)
        {
            for (int s = 0; s < numStems; ++s)
            {
                auto& mn = analysis.peakMin[(size_t) s];
                auto& mx = analysis.peakMax[(size_t) s];
                double e = 0.0;
                for (int i = 0; i < n; ++i)
                {
                    const float v = 0.5f * (stems[s][0][i] + stems[s][1][i]);
                    const int b = (int) ((pos + i) * Analysis::numBuckets / juce::jmax<juce::int64> (1, length));
                    mn[(size_t) b] = juce::jmin (mn[(size_t) b], v);
                    mx[(size_t) b] = juce::jmax (mx[(size_t) b], v);
                    e += (double) stems[s][0][i] * stems[s][0][i] + (double) stems[s][1][i] * stems[s][1][i];
                }
                energy[(size_t) s] += e;
            }
        }

        void finishAnalysis()
        {
            for (int s = 0; s < numStems; ++s)
            {
                const double ms = energy[(size_t) s] / juce::jmax<double> (1.0, 2.0 * (double) length);
                analysis.rmsDb[(size_t) s] = (float) (10.0 * std::log10 (ms + 1.0e-20));
                analysis.present[(size_t) s] = analysis.rmsDb[(size_t) s] > -62.0f;
                auto& out = analysis.spectro[(size_t) s];
                out.resize (spec[(size_t) s].size());
                for (size_t i = 0; i < out.size(); ++i)
                    out[i] = (juce::uint8) juce::jlimit (0, 255, (int) ((spec[(size_t) s][i] + 90.0f) / 90.0f * 255.0f));
            }
            analysis.bpm = estimateTempo (onset, sampleRate / hop);
            if (analysis.bpm > 0.0f && analysis.bpm < 70.0f) analysis.bpm *= 2.0f;
            analysis.key = estimateKey (chroma, analysis.keyConfidence);
        }

        double sampleRate;
        juce::int64 length;
        RefineOptions opt;
        juce::dsp::FFT fft { 12 };
        std::vector<float> window;
        std::vector<int> bandOf, pitchOf;
        std::array<std::vector<float>, numStems> spec;
        std::array<double, numStems> energy {};
        std::array<double, 12> chroma {};
        std::vector<float> onset;
        std::vector<float> onsetPower = std::vector<float> (nfft / 2 + 1, 0.0f);
    };
}
