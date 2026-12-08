#pragma once

#include "DspBasics.h"
#include <juce_dsp/juce_dsp.h>

/*  Pitch: detection (YIN), correction to a key/scale (retune speed, humanize, vibrato),
    and TD-PSOLA resynthesis for the lead voice plus up to four harmony voices.

    The whole stage works on the mono sum (a lead vocal is mono) and has a fixed latency
    of 2.5 periods of the lowest detectable pitch (75 Hz) ~ 34 ms. The processor only runs it
    (and reports that latency) while Pitch or Harmony is switched on.
*/
namespace galder
{
    //==========================================================================
    // Scales
    inline const juce::StringArray& keyNames()
    {
        static const juce::StringArray k { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
        return k;
    }

    enum ScaleId { Chromatic, Major, Minor, HarmonicMinor, MelodicMinor, MajorPenta, MinorPenta, Blues,
                   Dorian, Mixolydian, Phrygian, Lydian, numScales };

    inline const juce::StringArray& scaleNames()
    {
        static const juce::StringArray s {
            juce::String (juce::CharPointer_UTF8 ("Kromatisk")), "Dur", "Moll", "Harmonisk moll", "Melodisk moll",
            "Dur-pentaton", "Moll-pentaton", "Blues", "Dorisk", "Mixolydisk", "Frygisk", "Lydisk" };
        return s;
    }

    inline uint16_t scaleMask (int scale)
    {
        static const std::vector<std::vector<int>> deg {
            { 0,1,2,3,4,5,6,7,8,9,10,11 }, { 0,2,4,5,7,9,11 }, { 0,2,3,5,7,8,10 }, { 0,2,3,5,7,8,11 },
            { 0,2,3,5,7,9,11 }, { 0,2,4,7,9 }, { 0,3,5,7,10 }, { 0,3,5,6,7,10 }, { 0,2,3,5,7,9,10 },
            { 0,2,4,5,7,9,10 }, { 0,1,3,5,7,8,10 }, { 0,2,4,6,7,9,11 } };
        uint16_t m = 0;
        for (int d : deg[(size_t) std::clamp (scale, 0, numScales - 1)]) m |= (uint16_t) (1u << d);
        return m;
    }

    struct Scale
    {
        int key = 0, scale = Chromatic;
        uint16_t mask = 0xfff;   // pitch classes relative to the key

        void set (int k, int s) { key = ((k % 12) + 12) % 12; scale = s; mask = scaleMask (s); }
        bool contains (int midi) const noexcept { return (mask >> (((midi - key) % 12 + 12) % 12)) & 1u; }
        int numNotes() const noexcept { int n = 0; for (int i = 0; i < 12; ++i) n += (mask >> i) & 1; return n; }

        /** Nearest note of the scale to a fractional MIDI pitch. */
        int nearest (float m) const noexcept
        {
            const int base = (int) std::lround (m);
            for (int d = 0; d < 12; ++d)
            {
                const int lo = base - d, hi = base + d;
                const bool hasLo = contains (lo), hasHi = contains (hi);
                if (hasLo && hasHi) return std::abs (m - (float) lo) <= std::abs (m - (float) hi) ? lo : hi;
                if (hasLo) return lo;
                if (hasHi) return hi;
            }
            return base;
        }

        /** Moves 'steps' scale steps from a note that is in the scale. */
        int step (int note, int steps) const noexcept
        {
            int n = note;
            const int dir = steps > 0 ? 1 : -1;
            for (int k = 0; k != steps; k += dir)
            {
                n += dir;
                for (int guard = 0; ! contains (n) && guard < 12; ++guard) n += dir;
            }
            return n;
        }
    };

    // Harmony intervals: { name, diatonic steps, chromatic semitones (Chromatic/non-heptatonic scales) }
    struct Interval { const char* name; int steps; int semis; };
    inline const std::array<Interval, 13>& intervals()
    {
        static const std::array<Interval, 13> iv { {
            { "Oktav ned", -7, -12 }, { "Sekst ned", -5, -9 }, { "Kvint ned", -4, -7 }, { "Kvart ned", -3, -5 },
            { "Ters ned", -2, -3 }, { "Sekund ned", -1, -2 }, { "Unison (dobling)", 0, 0 }, { "Sekund opp", 1, 2 },
            { "Ters opp", 2, 4 }, { "Kvart opp", 3, 5 }, { "Kvint opp", 4, 7 }, { "Sekst opp", 5, 9 }, { "Oktav opp", 7, 12 } } };
        return iv;
    }

    inline int harmonyNote (const Scale& sc, int leadNote, int intervalIndex)
    {
        const auto& iv = intervals()[(size_t) std::clamp (intervalIndex, 0, 12)];
        if (std::abs (iv.semis) == 12) return leadNote + iv.semis;
        if (sc.numNotes() == 7 && sc.contains (leadNote)) return sc.step (leadNote, iv.steps);
        return sc.nearest ((float) (leadNote + iv.semis));
    }

    inline float hzToMidi (float hz) noexcept { return 69.0f + 12.0f * std::log2 (std::max (hz, 1.0f) / 440.0f); }
    inline float midiToHz (float m) noexcept  { return 440.0f * std::pow (2.0f, (m - 69.0f) / 12.0f); }

    //==========================================================================
    /** YIN pitch tracker on a decimated copy (~12 kHz), refined at full rate. */
    class PitchTracker
    {
    public:
        static constexpr float minHz = 75.0f, maxHz = 1100.0f;

        struct Frame { int64_t time = 0; float hz = 0.0f; float clarity = 0.0f; float levelDb = -120.0f; bool voiced = false; };

        void prepare (double sampleRate)
        {
            sr = sampleRate;
            dec = std::max (1, (int) std::lround (sr / 12000.0));
            fsd = sr / dec;
            tMaxD = (int) std::ceil (fsd / minHz);
            tMinD = std::max (2, (int) std::floor (fsd / maxHz));
            winD = tMaxD;
            hopD = std::max (16, (int) std::lround (fsd * 0.0053));
            decBuf.assign ((size_t) (winD + tMaxD + 4), 0.0f);
            tMaxFull = (int) std::ceil (sr / minHz);
            fullBuf.assign ((size_t) nextPow2 (4 * tMaxFull + 64), 0.0f);
            fullMask = (int) fullBuf.size() - 1;
            specLen = std::min ((int) fullBuf.size(), nextPow2 ((int) (sr * 0.04)));
            specFft = std::make_unique<juce::dsp::FFT> ((int) std::lround (std::log2 ((double) specLen)) + 1);
            specBuf.assign ((size_t) specLen * 4, 0.0f);
            specWin.resize ((size_t) specLen);
            for (int j = 0; j < specLen; ++j) specWin[(size_t) j] = 0.5f - 0.5f * std::cos (2.0f * pi * (float) j / (float) specLen);
            diff.assign ((size_t) tMaxD + 2, 0.0f);
            const double fc = std::min (2600.0, fsd * 0.42);
            aa1.set (Biquad::LowPass, sr, fc, butterQ (2, 0));
            aa2.set (Biquad::LowPass, sr, fc, butterQ (2, 1));
            hp.set (Biquad::HighPass, sr, 50.0, 0.7071);
            reset();
        }

        void reset()
        {
            std::fill (decBuf.begin(), decBuf.end(), 0.0f);
            std::fill (fullBuf.begin(), fullBuf.end(), 0.0f);
            aa1.reset(); aa2.reset(); hp.reset();
            decPhase = 0; decCount = 0; hopCount = 0; time = 0; fullPos = 0;
            for (auto& f : frames) f = {};
            frameWrite = 0; prevHz[0] = prevHz[1] = 0.0f;
            levelAcc = 0.0f;
        }

        /** Feeds one sample. Returns true when a new frame was produced. */
        bool push (float x) noexcept
        {
            x = hp.process (x);
            fullPos = (fullPos + 1) & fullMask;
            fullBuf[(size_t) fullPos] = x;
            levelAcc += x * x;
            ++time;
            const float y = aa2.process (aa1.process (x));
            if (++decPhase < dec) return false;
            decPhase = 0;
            std::memmove (decBuf.data(), decBuf.data() + 1, (decBuf.size() - 1) * sizeof (float));
            decBuf.back() = y;
            if (++hopCount < hopD) return false;
            hopCount = 0;
            analyse();
            return true;
        }

        const Frame& latest() const noexcept { return frames[(size_t) ((frameWrite - 1) & (numFrames - 1))]; }

        /** Frame whose centre is closest to an absolute input time. */
        const Frame& frameAt (int64_t t) const noexcept
        {
            const int64_t hopFull = (int64_t) hopD * dec;
            const auto& last = latest();
            int64_t back = (last.time - t + hopFull / 2) / hopFull;
            back = std::clamp<int64_t> (back, 0, numFrames - 2);
            return frames[(size_t) ((frameWrite - 1 - (int) back) & (numFrames - 1))];
        }

        int64_t getTime() const noexcept { return time; }
        int getMaxPeriod() const noexcept { return tMaxFull; }
        int getHopSamples() const noexcept { return hopD * dec; }

    private:
        static int nextPow2 (int n) { int s = 1; while (s < n) s <<= 1; return s; }

        void analyse() noexcept
        {
            const float level = levelAcc / (float) (hopD * dec);
            levelAcc = 0.0f;
            Frame f;
            float raw = 0.0f;
            f.time = time - tMaxFull;               // centre of the analysis window
            f.levelDb = powToDb (level);

            // difference function and cumulative mean normalised difference
            const float* xb = decBuf.data();
            diff[0] = 1.0f;
            float running = 0.0f;
            int best = -1; float bestVal = 1.0e9f;
            for (int tau = 1; tau <= tMaxD; ++tau)
            {
                float s = 0.0f;
                for (int j = 0; j < winD; ++j) { const float d = xb[j] - xb[j + tau]; s += d * d; }
                running += s;
                diff[(size_t) tau] = running > 0.0f ? s * (float) tau / running : 1.0f;
            }
            for (int tau = tMinD; tau <= tMaxD; ++tau)
            {
                if (diff[(size_t) tau] < 0.15f)
                {
                    while (tau + 1 <= tMaxD && diff[(size_t) tau + 1] < diff[(size_t) tau]) ++tau;
                    best = tau; bestVal = diff[(size_t) tau];
                    break;
                }
                if (diff[(size_t) tau] < bestVal) { bestVal = diff[(size_t) tau]; best = tau; }
            }
            // no dip under the threshold: the global minimum is often at 2T or 3T (real voices are not
            // perfectly periodic, and the normalised difference keeps falling with the lag). Prefer a
            // sub-multiple of it that is a local minimum and nearly as deep.
            if (best > 0 && bestVal >= 0.15f)
                for (int k = 3; k >= 2; --k)
                {
                    const int c = (int) std::lround ((float) best / (float) k);
                    int at = -1; float v = 1.0e9f;
                    for (int tau = std::max (tMinD, c - 2); tau <= std::min (tMaxD - 1, c + 2); ++tau)
                        if (diff[(size_t) tau] < v && diff[(size_t) tau] <= diff[(size_t) tau - 1] && diff[(size_t) tau] <= diff[(size_t) tau + 1])
                        { v = diff[(size_t) tau]; at = tau; }
                    if (at > 0 && v < bestVal + 0.1f) { best = at; bestVal = v; break; }
                }

            if (best > 0 && bestVal < 0.35f && f.levelDb > -55.0f)
            {
                float tauD = (float) best;
                if (best > 1 && best < tMaxD)
                {
                    const float a = diff[(size_t) best - 1], b = diff[(size_t) best], c = diff[(size_t) best + 1];
                    const float den = a - 2.0f * b + c;
                    if (std::abs (den) > 1.0e-9f) tauD += std::clamp (0.5f * (a - c) / den, -0.5f, 0.5f);
                }
                const float tauFull = refine (tauD * (float) dec);
                f.hz = octaveCheck ((float) sr / tauFull);
                f.clarity = 1.0f - bestVal;
                f.voiced = f.hz >= minHz * 0.95f && f.hz <= maxHz * 1.05f;

                // octave-jump guard: median of the last three raw estimates. The history keeps the raw
                // values: storing the guarded one would let a single octave error reject every correct
                // estimate after it.
                raw = f.hz;
                const float a = prevHz[0], b = prevHz[1], c = f.hz;
                if (a > 0.0f && b > 0.0f)
                {
                    const float med = std::max (std::min (a, b), std::min (std::max (a, b), c));
                    if (std::abs (std::log2 (c / med)) > 0.8f) f.hz = med;
                }
            }
            prevHz[0] = prevHz[1];
            prevHz[1] = f.voiced ? raw : 0.0f;

            frames[(size_t) (frameWrite & (numFrames - 1))] = f;
            ++frameWrite;
        }

        /** Octave decision from the harmonics (the time-domain dips alone cannot make it on real voices,
            whose 2nd harmonic is often 20 dB above the fundamental):
            - odd harmonics of f/2 (f/2, 1.5 f) clearly above the spectrum between them -> f/2
            - no energy at f and 3 f while 2 f and 4 f are strong                          -> 2 f */
        float octaveCheck (float hz) noexcept
        {
            const int W = specLen, N = 2 * specLen;
            for (int j = 0; j < W; ++j) specBuf[(size_t) j] = fullBuf[(size_t) ((fullPos - W + 1 + j) & fullMask)] * specWin[(size_t) j];
            std::fill (specBuf.begin() + W, specBuf.end(), 0.0f);
            specFft->performFrequencyOnlyForwardTransform (specBuf.data(), true);
            auto P = [&] (float f)
            {
                const int k = (int) std::lround (f * (float) N / (float) sr);
                float m = 0.0f;
                for (int b = std::max (1, k - 1); b <= std::min (N / 2 - 1, k + 1); ++b) m = std::max (m, specBuf[(size_t) b]);
                return gainToDb (m + 1.0e-20f);
            };
            // locked on the third harmonic (voices with a strong H3): a full harmonic comb at hz/3
            const float t3 = hz / 3.0f;
            if (t3 >= 75.0f)
            {
                const float comb = std::min (P (t3), P (2.0f * t3));
                const float gaps = std::max ({ P (0.5f * t3), P (1.5f * t3), P (2.5f * t3) });
                if (comb > gaps + 15.0f && comb > P (hz) - 30.0f) return t3;
            }
            const float h = 0.5f * hz;
            if (h >= 85.0f)
            {
                const float odd = std::min (P (h), P (3.0f * h));
                const float gaps = std::max ({ P (0.5f * h), P (1.5f * h), P (2.5f * h) });
                if (odd > gaps + 15.0f && odd > P (hz) - 35.0f) return h;
            }
            if (2.0f * hz <= maxHz * 1.05f && 4.0f * hz < 0.45f * (float) sr)
            {
                const float odd = std::max (P (hz), P (3.0f * hz));
                const float even = std::max (P (2.0f * hz), P (4.0f * hz));
                if (odd < even - 30.0f) return 2.0f * hz;
            }
            return hz;
        }

        /** Full-rate difference function around the coarse lag (parabolic refinement). */
        float refine (float tau) const noexcept
        {
            const int t0 = (int) std::lround (tau);
            const int w = std::min (tMaxFull, std::max (128, 2 * t0));
            // the coarse lag comes from a longer, decimated window: allow +-6 % (slides, vibrato) so the
            // refinement does not stick to the edge of its search range
            const int span = std::min (46, std::max (dec + 1, (int) std::ceil (t0 * 0.06f)));
            const int lo = std::max (2, t0 - span), hi = std::min (2 * tMaxFull, t0 + span);
            // centre the compared samples on the frame time (time - tMaxFull), so the estimate belongs
            // to the instant the correction is applied at (matters for vibrato and fast slides)
            const int off = std::max (0, tMaxFull - (w + t0) / 2);
            auto d = [&] (int lag)
            {
                float s = 0.0f;
                for (int j = 0; j < w; j += 1)
                {
                    const float a = fullBuf[(size_t) ((fullPos - off - j) & fullMask)];
                    const float b = fullBuf[(size_t) ((fullPos - off - j - lag) & fullMask)];
                    s += (a - b) * (a - b);
                }
                return s;
            };
            int bestLag = t0; float bestV = 1.0e30f;
            float vals[96]; int n = 0;
            for (int lag = lo; lag <= hi && n < 96; ++lag, ++n)
            {
                vals[n] = d (lag);
                if (vals[n] < bestV) { bestV = vals[n]; bestLag = lag; }
            }
            const int i = bestLag - lo;
            if (i > 0 && i < n - 1)
            {
                const float a = vals[i - 1], b = vals[i], c = vals[i + 1];
                const float den = a - 2.0f * b + c;
                if (den > 1.0e-12f) return (float) bestLag + std::clamp (0.5f * (a - c) / den, -0.5f, 0.5f);
            }
            return (float) bestLag;
        }

        static constexpr int numFrames = 256;
        double sr = 48000.0, fsd = 12000.0;
        int dec = 4, tMaxD = 160, tMinD = 10, winD = 160, hopD = 64, tMaxFull = 640;
        std::vector<float> decBuf, fullBuf, diff, specBuf, specWin;
        std::unique_ptr<juce::dsp::FFT> specFft;
        int specLen = 2048;
        int fullMask = 0, fullPos = 0;
        Biquad aa1, aa2, hp;
        int decPhase = 0, decCount = 0, hopCount = 0;
        int64_t time = 0;
        std::array<Frame, numFrames> frames {};
        int frameWrite = 0;
        float prevHz[2] {};
        float levelAcc = 0.0f;
    };

    //==========================================================================
    /** Per-frame correction state (computed once per tracker frame). */
    struct CorrectionFrame
    {
        int64_t time = 0;
        bool voiced = false;
        float midiIn = 0.0f;        // detected pitch
        float leadShift = 0.0f;     // semitones applied to the lead (correction + transpose)
        int targetNote = -1;        // scale note the lead is pulled towards
        std::array<float, 4> harmShift {};   // semitones applied to each harmony voice
    };

    //==========================================================================
    /** Shared analysis buffer with pitch marks; any number of PsolaVoices read from it. */
    class PsolaSource
    {
    public:
        struct Mark { int64_t pos = 0; float period = 0.0f; bool voiced = false; };

        void prepare (double sampleRate, int maxPeriod)
        {
            sr = sampleRate;
            tMax = maxPeriod;
            latency = (int) std::ceil (2.5 * tMax) + 32;
            int sz = 1; while (sz < latency + 10 * tMax + 64) sz <<= 1;
            buf.assign ((size_t) sz, 0.0f);
            mask = sz - 1;
            unvoicedHop = std::max (64, (int) std::lround (sr * 0.004));
            reset();
        }

        void reset()
        {
            std::fill (buf.begin(), buf.end(), 0.0f);
            for (auto& m : marks) m = {};
            markWrite = 0; t = -1; lastMark = 0; lastVoiced = false;
        }

        int getLatency() const noexcept { return latency; }
        int getUnvoicedHop() const noexcept { return unvoicedHop; }
        int64_t now() const noexcept { return t; }

        inline float at (int64_t i) const noexcept { return buf[(size_t) (i & mask)]; }
        inline float read (double pos) const noexcept
        {
            const int64_t i = (int64_t) std::floor (pos);
            const float f = (float) (pos - (double) i);
            return at (i) + f * (at (i + 1) - at (i));
        }

        /** Pushes one input sample (absolute time = t) and places marks that are now final.
            periodAt (time) -> period in samples, or 0 for unvoiced. */
        template <typename PeriodFn>
        void push (float x, PeriodFn&& periodAt) noexcept
        {
            ++t;
            buf[(size_t) (t & mask)] = x;

            for (int guard = 0; guard < 4; ++guard)
            {
                const float T = periodAt (lastMark);
                const bool voiced = T > 0.0f;
                const float step = voiced ? T : (float) unvoicedHop;
                const int R = voiced ? (int) (T * 0.25f) : 0;
                const int64_t predicted = lastMark + (int64_t) std::lround (step);
                const int64_t need = predicted + (int64_t) std::lround (step) + R + 2;
                if (need > t) break;

                int64_t pos = predicted;
                if (voiced)
                {
                    if (lastVoiced) pos = align (lastMark, predicted, R, (int) T);
                    else            pos = peakIn (predicted - R, predicted + (int64_t) T);
                }
                lastMark = pos;
                lastVoiced = voiced;
                marks[(size_t) (markWrite & (numMarks - 1))] = { pos, voiced ? T : 0.0f, voiced };
                ++markWrite;
            }
        }

        int getMarkWrite() const noexcept { return markWrite; }
        const Mark& mark (int i) const noexcept { return marks[(size_t) (i & (numMarks - 1))]; }
        bool markValid (int i) const noexcept { return i >= 0 && i < markWrite && i > markWrite - numMarks; }

    private:
        int64_t align (int64_t ref, int64_t pred, int R, int T) const noexcept
        {
            const int w = std::min (T, 256);
            int64_t best = pred; float bestV = -1.0e30f;
            for (int64_t p = pred - R; p <= pred + R; ++p)
            {
                float s = 0.0f;
                for (int j = -w / 2; j < w / 2; j += 2) s += at (p + j) * at (ref + j);
                if (s > bestV) { bestV = s; best = p; }
            }
            return best;
        }

        int64_t peakIn (int64_t a, int64_t b) const noexcept
        {
            int64_t best = a; float bv = -1.0f;
            for (int64_t p = a; p <= b; ++p) if (std::abs (at (p)) > bv) { bv = std::abs (at (p)); best = p; }
            return best;
        }

        static constexpr int numMarks = 1024;
        double sr = 48000.0;
        int tMax = 640, latency = 1632, unvoicedHop = 192;
        std::vector<float> buf { 1, 0.0f };
        int64_t mask = 0;
        std::array<Mark, numMarks> marks {};
        int markWrite = 0;
        int64_t t = -1, lastMark = 0;
        bool lastVoiced = false;
    };

    //==========================================================================
    /** One resynthesised voice (TD-PSOLA) with pitch ratio and formant factor. */
    class PsolaVoice
    {
    public:
        void prepare (const PsolaSource& src, int maxPeriod)
        {
            tMax = maxPeriod;
            int sz = 1; while (sz < 16 * tMax + 64) sz <<= 1;
            acc.assign ((size_t) sz, 0.0f);
            wsum.assign ((size_t) sz, 0.0f);
            mask = sz - 1;
            reset (src);
        }

        void reset (const PsolaSource& src)
        {
            std::fill (acc.begin(), acc.end(), 0.0f);
            std::fill (wsum.begin(), wsum.end(), 0.0f);
            nextSynth = (double) (src.now() + 1);
            placeAt = src.now() + 1;
            cursor = 0; voicedGrains = 0; uvOff = 0.0f;
        }

        /** Produces the output sample for time src.now() (call after src.push()).
            shiftAt (inputTime, voiced) -> pitch ratio for that input time.
            extraDelay: additional delay in samples (humanised timing), formant: spectral envelope factor. */
        template <typename RatioFn>
        float process (const PsolaSource& src, RatioFn&& ratioAt, float formant, float extraDelay) noexcept
        {
            const int64_t t = src.now();
            const int L = src.getLatency();
            int guard = 0;
            while (t >= placeAt && guard++ < 8)
                placeGrain (src, ratioAt, formant, extraDelay, L, t);

            const size_t idx = (size_t) (t & mask);
            const float w = wsum[idx];
            const float y = w > 0.5f ? acc[idx] / w : acc[idx] * 2.0f;
            acc[idx] = 0.0f; wsum[idx] = 0.0f;
            return y;
        }

        int debugTrunc = 0; int64_t debugTruncMax = 0, debugTruncAt = 0;

    private:
        template <typename RatioFn>
        void placeGrain (const PsolaSource& src, RatioFn&& ratioAt, float f, float extraDelay, int L, int64_t t) noexcept
        {
            const int64_t s = (int64_t) std::llround (nextSynth);
            const double inTarget = (double) s - L - extraDelay;

            // nearest analysis mark to the target input time
            const int mw = src.getMarkWrite();
            if (! src.markValid (cursor)) cursor = std::max (0, mw - 1);
            while (src.markValid (cursor + 1)
                   && std::abs ((double) src.mark (cursor + 1).pos - inTarget) <= std::abs ((double) src.mark (cursor).pos - inTarget))
                ++cursor;
            while (src.markValid (cursor - 1) && (double) src.mark (cursor).pos > inTarget + src.mark (cursor).period)
                --cursor;

            const auto& m = src.markValid (cursor) ? src.mark (cursor) : PsolaSource::Mark {};
            const bool voiced = m.voiced && m.period > 0.0f && std::abs ((double) m.pos - inTarget) < 2.0 * m.period;

            double centre; float H, spacing;
            if (voiced)
            {
                const float r = std::clamp (ratioAt ((int64_t) m.pos), 0.25f, 4.0f);
                const float T = m.period;
                // the true local period is the distance between neighbouring marks (they are aligned to
                // the waveform); m.period is an older tracker estimate and lags under vibrato and slides
                float Tloc = T;
                if (src.markValid (cursor - 1) && src.markValid (cursor + 1)
                    && src.mark (cursor - 1).voiced && src.mark (cursor + 1).voiced)
                {
                    const float d = 0.5f * (float) (src.mark (cursor + 1).pos - src.mark (cursor - 1).pos);
                    if (d > 0.7f * T && d < 1.4f * T) Tloc = d;
                }
                H = std::min (T * std::max (1.0f, 1.0f / r), 2.0f * T);
                spacing = Tloc / r;
                centre = (double) m.pos;
                // the grain may not read input that has not arrived yet
                for (int g = 0; g < 4 && centre + H * f > (double) t && src.markValid (cursor - 1 - g); ++g)
                    centre = (double) src.mark (cursor - 1 - g).pos;
                centre = std::min (centre, (double) t - H * f);

                // phase lock: while the pitch is (almost) unchanged, steer the synthesis marks onto the
                // analysis marks, so an uncorrected voice stays sample-aligned with the dry signal (no comb
                // filter against it with Mix < 100 %). Only within +-2 cent of no shift.
                const float cents = std::abs (1200.0f * std::log2 (r));
                // Each grain's correction moves its pitch for one period, so mid-note (where the correction
                // may hover around zero) it stays under ~5 cent; at a note's start, where it is masked, or
                // with no shift at all, it may take ~40 cent.
                const bool identity = cents < 0.05f, onset = voicedGrains < 8;
                const float lock = (identity || onset ? 0.4f : 0.2f) * std::clamp (2.0f - cents, 0.0f, 1.0f);
                const float maxAdj = (identity || onset ? 0.025f : 0.003f) * Tloc;
                const double off = (double) s - (centre + (double) L + (double) extraDelay);
                if (lock > 0.0f && f > 0.999f && f < 1.001f && std::abs (off) < 0.6 * Tloc)
                    spacing -= std::clamp ((float) (lock * off), -maxAdj, maxAdj);
                uvOff = (float) off;
            }
            if (voiced) ++voicedGrains; else voicedGrains = 0;
            if (! voiced)
            {
                H = spacing = (float) src.getUnvoicedHop();
                // keep reading where the voiced grains left off, then drift back to the dry timing over ~25 ms:
                // a jump of up to half a period between the last voiced grain and the first unvoiced one clicks
                centre = std::min (inTarget - (double) uvOff, (double) t - H * f);
                uvOff *= 0.85f;
            }

            const int Hi = std::max (2, std::min ((int) H, (int) (s - t + 1)));
            const float invH = 1.0f / (float) Hi;
            if (s - Hi + 1 < t) { ++debugTrunc; debugTruncMax = std::max<int64_t> (debugTruncMax, t - (s - Hi + 1)); debugTruncAt = t; }
            for (int j = -Hi + 1; j < Hi; ++j)
            {
                const float w = 0.5f + 0.5f * std::cos (pi * (float) j * invH);
                const size_t idx = (size_t) ((s + j) & mask);
                acc[idx] += w * src.read (centre + (double) j * f);
                wsum[idx] += w;
            }

            nextSynth += std::max (8.0f, spacing);
            // the next grain must be written before its first sample is output. It can be much longer than
            // this one (unvoiced -> voiced, a falling note, a downward shift): estimate its length from the
            // mark it will use, or its start would already have been played and it would begin mid-wave (a click)
            int Hnext = Hi;
            {
                const double nextIn = nextSynth - L - extraDelay;
                int c = cursor;
                while (src.markValid (c + 1) && std::abs ((double) src.mark (c + 1).pos - nextIn) <= std::abs ((double) src.mark (c).pos - nextIn)) ++c;
                // unvoiced -> voiced: the unvoiced grains are aligned with the dry signal, so start the first
                // voiced grain exactly where its mark falls (synthesis = analysis + latency); placed anywhere
                // else it overlaps the last unvoiced grain up to half a period out of phase
                if (! voiced && src.markValid (c) && src.mark (c).voiced)
                {
                    for (int k = c; k <= c + 1 && src.markValid (k) && src.mark (k).voiced; ++k)
                    {
                        const double sn = (double) src.mark (k).pos + L + extraDelay + uvOff;
                        if (sn >= (double) s + 8.0) { nextSynth = sn; c = k; break; }
                    }
                }
                if (src.markValid (c))
                {
                    const auto& mn = src.mark (c);
                    if (mn.voiced && mn.period > 0.0f)
                    {
                        const float rn = std::clamp (ratioAt ((int64_t) mn.pos), 0.25f, 4.0f);
                        Hnext = std::max (Hnext, (int) std::min (mn.period * std::max (1.0f, 1.0f / rn), 2.0f * mn.period) + 2);
                    }
                }
            }
            const int64_t nextS = (int64_t) std::llround (nextSynth);
            placeAt = std::max (t + 1, nextS - (int64_t) Hnext - 1);
        }

        int tMax = 640;
        std::vector<float> acc { 1, 0.0f }, wsum { 1, 0.0f };
        int64_t mask = 0;
        double nextSynth = 0.0;
        int64_t placeAt = 0;
        int cursor = 0, voicedGrains = 0;
        float uvOff = 0.0f;   // synthesis - analysis offset carried into unvoiced grains
    };
}

namespace galder
{
    //==========================================================================
    struct PitchParams
    {
        bool pitchOn = false, harmOn = false;
        int key = 0, scale = Chromatic;
        float amount = 1.0f, speedMs = 20.0f, humanize = 0.0f, vibrato = 1.0f, shift = 0.0f, formant = 0.0f, mix = 1.0f;
        struct Voice { bool on = false; int interval = 8; float gainDb = -6.0f, pan = 0.0f, formant = 0.0f; };
        std::array<Voice, 4> voices {};
        float harmLevelDb = 0.0f, harmHuman = 0.3f;
    };

    /** Pitch correction + harmony, mono in, stereo out, fixed latency. */
    class PitchStage
    {
    public:
        void prepare (double sampleRate, int maxBlock)
        {
            sr = sampleRate;
            tracker.prepare (sr);
            source.prepare (sr, tracker.getMaxPeriod());
            lead.prepare (source, tracker.getMaxPeriod());
            for (auto& v : harm) v.prepare (source, tracker.getMaxPeriod());
            for (auto& d : dry) d.prepare (source.getLatency());
            for (int i = 0; i < 4; ++i)
            {
                detune[(size_t) i].prepare (sr, 0.35f + 0.1f * (float) i, (uint32_t) (11 + i * 7));
                timing[(size_t) i].prepare (sr, 0.2f + 0.05f * (float) i, (uint32_t) (101 + i * 13));
            }
            pitchFade.prepare (sr, 20.0f);
            for (auto& f : harmFade) f.prepare (sr, 30.0f);
            juce::ignoreUnused (maxBlock);
            reset();
        }

        void reset()
        {
            tracker.reset();
            source.reset();
            lead.reset (source);
            for (auto& v : harm) v.reset (source);
            for (auto& d : dry) d.clear();
            for (auto& c : corr) c = {};
            corrWrite = 0;
            center = 0.0f; corrS = 0.0f; target = -1; noteAge = 0.0f; wasVoiced = false; farFrames = 0;
            pitchFade.v = 0.0f;
            for (auto& f : harmFade) f.v = 0.0f;
        }

        int getLatency() const noexcept { return source.getLatency(); }

        void process (float* L, float* R, int n, const PitchParams& p) noexcept
        {
            params = p;
            scale.set (p.key, p.scale);
            const float fLead = std::clamp (std::pow (2.0f, p.formant / 12.0f), 0.5f, 2.0f);
            std::array<float, 4> fHarm {}, gL {}, gR {};
            const float harmLevel = dbToGain (p.harmLevelDb);
            for (size_t v = 0; v < 4; ++v)
            {
                fHarm[v] = std::clamp (std::pow (2.0f, p.voices[v].formant / 12.0f), 0.5f, 2.0f);
                const float pan = std::clamp (p.voices[v].pan, -1.0f, 1.0f);
                const float g = dbToGain (p.voices[v].gainDb) * harmLevel;
                gL[v] = g * std::cos ((pan + 1.0f) * pi * 0.25f);
                gR[v] = g * std::sin ((pan + 1.0f) * pi * 0.25f);
            }
            const float maxDelay = p.harmHuman * 0.025f * (float) sr;

            auto periodAt = [this] (int64_t time) -> float
            {
                const auto& f = tracker.frameAt (time);
                return f.voiced ? (float) (sr / f.hz) : 0.0f;
            };

            for (int i = 0; i < n; ++i)
            {
                const float inL = L[i], inR = R != nullptr ? R[i] : inL;
                const float mono = 0.5f * (inL + inR);

                if (tracker.push (mono)) updateController (tracker.latest());
                source.push (mono, periodAt);

                const float dL = dry[0].process (inL), dR = dry[1].process (inR);
                float outL = dL, outR = dR;

                const float pf = pitchFade.next (p.pitchOn);
                if (pf > 0.0f)
                {
                    const float y = lead.process (source, [this] (int64_t t) { return std::pow (2.0f, corrAt (t).leadShift / 12.0f); }, fLead, 0.0f);
                    const float w = pf * p.mix;
                    outL = dL + w * (y - dL);
                    outR = dR + w * (y - dR);
                }

                for (size_t v = 0; v < 4; ++v)
                {
                    const float hf = harmFade[v].next (p.harmOn && p.voices[v].on);
                    const float tw = timing[v].next();
                    const float dt = detune[v].next();
                    if (hf <= 0.0f) continue;
                    const float detuneSemis = dt * p.harmHuman * 0.12f;
                    const float y = harm[v].process (source, [this, v, detuneSemis] (int64_t t)
                                                     { return std::pow (2.0f, (corrAt (t).harmShift[v] + detuneSemis) / 12.0f); },
                                                     fHarm[v], maxDelay * (0.5f + 0.5f * tw));
                    outL += hf * gL[v] * y;
                    outR += hf * gR[v] * y;
                }

                L[i] = outL;
                if (R != nullptr) R[i] = outR;
            }
        }

        // ---- display (written on the audio thread, read by the editor) ----
        std::atomic<float> dispMidiIn { 0.0f }, dispMidiOut { 0.0f };
        std::atomic<int> dispTarget { -1 };
        std::atomic<bool> dispVoiced { false };

        // for tests and diagnostics
        const CorrectionFrame& debugCorrAt (int64_t t) const noexcept { return corrAt (t); }
        const PitchTracker& debugTracker() const noexcept { return tracker; }
        const PsolaSource& debugSource() const noexcept { return source; }
        const PsolaVoice& debugLead() const noexcept { return lead; }

    private:
        const CorrectionFrame& corrAt (int64_t t) const noexcept
        {
            const int64_t hop = tracker.getHopSamples();
            const auto& last = corr[(size_t) ((corrWrite - 1) & (numCorr - 1))];
            int64_t back = (last.time - t + hop / 2) / hop;
            back = std::clamp<int64_t> (back, 0, numCorr - 2);
            return corr[(size_t) ((corrWrite - 1 - (int) back) & (numCorr - 1))];
        }

        void updateController (const PitchTracker::Frame& f) noexcept
        {
            const float hopS = (float) tracker.getHopSamples() / (float) sr;
            CorrectionFrame c;
            c.time = f.time;
            c.voiced = f.voiced;
            const auto& p = params;

            if (f.voiced)
            {
                const float m = hzToMidi (f.hz);
                if (! wasVoiced) { center = m; noteAge = 0.0f; target = -1; farFrames = 0; }
                // a new note: the pitch has left the centre by more than any vibrato does, for ~15 ms.
                // Re-centre at once, or the slow (vibrato-proof) centre lags the step and the
                // correction pulls the new note towards the old one.
                if (std::abs (m - center) > 0.75f) { if (++farFrames >= 3) { center = m; farFrames = 0; noteAge = 0.0f; } }
                else farFrames = 0;
                // fast while a note settles (the step is rarely finished when it is detected), then slow
                // enough to stand still under vibrato
                center += (1.0f - std::exp (-hopS / (noteAge < 0.12f ? 0.03f : 0.12f))) * (m - center);

                const int cand = scale.nearest (center);
                if (target < 0 || ! scale.contains (target) || std::abs (center - (float) target) > 0.62f)
                {
                    if (cand != target) noteAge = 0.0f;
                    target = cand;
                }
                noteAge += hopS;

                float desired = p.amount * (((float) target - center) + (m - center) * (p.vibrato - 1.0f));
                // a glide, scoop or fall (pitch far from its note, also on average): natural settings let
                // it through instead of pulling it back towards the note it is leaving
                const float away = std::min (std::abs (m - (float) target), std::abs (center - (float) target));
                desired *= 1.0f - std::clamp (p.speedMs / 20.0f, 0.0f, 1.0f) * smoothstep (0.35f, 0.65f, away);
                const float tau = p.speedMs + p.humanize * 120.0f * (1.0f - smoothstep (0.04f, 0.2f, noteAge));
                if (! wasVoiced) corrS = tau < 8.0f ? desired : 0.0f;
                else             corrS += (tau <= 0.5f ? 1.0f : (1.0f - std::exp (-hopS * 1000.0f / tau))) * (desired - corrS);

                const float leadPitchShift = p.pitchOn ? corrS + p.shift : 0.0f;
                c.leadShift = leadPitchShift;
                c.midiIn = m;
                c.targetNote = target;
                for (size_t v = 0; v < 4; ++v)
                {
                    const int hn = harmonyNote (scale, target, p.voices[v].interval);
                    // follow the (corrected) lead, then move by the diatonic interval
                    c.harmShift[v] = leadPitchShift + (float) (hn - target);
                }

                dispMidiIn.store (m, std::memory_order_relaxed);
                dispMidiOut.store (m + leadPitchShift, std::memory_order_relaxed);
                dispTarget.store (target, std::memory_order_relaxed);
            }
            else
            {
                c.leadShift = p.pitchOn ? p.shift : 0.0f;
                for (size_t v = 0; v < 4; ++v) c.harmShift[v] = 0.0f;
            }
            dispVoiced.store (f.voiced, std::memory_order_relaxed);
            wasVoiced = f.voiced;

            corr[(size_t) (corrWrite & (numCorr - 1))] = c;
            ++corrWrite;
        }

        static constexpr int numCorr = 256;
        double sr = 48000.0;
        PitchParams params;
        Scale scale;
        PitchTracker tracker;
        PsolaSource source;
        PsolaVoice lead;
        std::array<PsolaVoice, 4> harm;
        std::array<FixedDelay, 2> dry;
        std::array<RandomWalk, 4> detune, timing;
        Fader pitchFade;
        std::array<Fader, 4> harmFade;
        std::array<CorrectionFrame, numCorr> corr {};
        int corrWrite = 0;
        float center = 0.0f, corrS = 0.0f, noteAge = 0.0f;
        int target = -1, farFrames = 0;
        bool wasVoiced = false;
    };
}
