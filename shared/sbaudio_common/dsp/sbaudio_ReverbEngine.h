#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

/*  Aura reverb engine (v2).

    Signal flow (per channel pair):
      input -> low cut (HPF 12 dB/oct) -> bandwidth (LPF 12 dB/oct, set by Tone)
            -> pre-delay line -> early reflections (24 taps per side, own pattern per algorithm)
                              -> late input = direct + early reflections (natural build-up)
                              -> input diffusion (4 allpasses per channel)
                              -> 16-line feedback delay network
                                   * delay reads modulated by smooth random walks (no periodic swell)
                                   * two in-loop allpasses per line (high echo density from the start)
                                   * frequency-dependent decay: 2nd-order low + high shelf per line,
                                     designed in dB so each band hits its RT60 (bass / mid / high)
                                   * 16 x 16 Hadamard mixing matrix
            -> early + late (+ diffused input for instant plate onset), optional colour EQ
            -> Early/Late balance, Width (M/S), ducking -> 100 % wet (the plug-in does the dry/wet mix)

    Freeze: the decay goes to ~5 minutes and the input to the network is muted.

    Everything is recomputed per 32-sample sub-block from smoothed targets, so all
    controls can be moved and automated without clicks. Changing algorithm fades the
    output out, clears the network and fades back in.

    Quality targets are checked by plugins/Aura/tests (colouration, tail smoothness, decay accuracy).
*/
namespace aura
{
    // Order is stored in projects/presets – only append new algorithms.
    enum Algo { Ambience = 0, Room, Chamber, Hall, Plate, Vintage, numAlgos };

    inline const juce::StringArray algoNames { "Ambience", "Room", "Chamber", "Hall", "Plate", "Vintage" };

    inline const char* algoDescription (int a)
    {
        switch (a)
        {
            case Ambience: return "Kort, tett rom uten tydelig hale. Gir nærhet og luft uten at det høres ut som reverb.";
            case Room:     return "Naturlig rom med tydelige tidlige refleksjoner. Plasserer kilden i et ekte rom.";
            case Chamber:  return "Ekkokammer: tett og jevn, varmere enn en hall. Klassisk på vokal.";
            case Hall:     return "Stor konsertsal med myk oppbygging, bred stereo og fyldig bunn.";
            case Plate:    return "Platereverb: umiddelbar, tett og lys. Uten tidlige refleksjoner, legger seg pent bak vokalen.";
            case Vintage:  return "Tidlig digital 80-tallsreverb: mørk, mellomtonefyldig og litt kornete, med tydelig modulasjon.";
            default:       return "";
        }
    }

    struct AlgoConfig
    {
        float lineScale;     // FDN delay-length multiplier
        float diffusion;     // input diffusion allpass coefficient
        float diffScale;     // input diffusion length multiplier
        float loopDiff;      // in-loop allpass coefficient
        float erLevel;       // early reflections level (output)
        float lateLevel;     // late tail level
        float erScale;       // early reflection time spread (x size)
        float bassMult;      // RT60 multiplier below bassXover
        float bassXover;     // Hz
        float hfXover;       // Hz, damping crossover
        float hfDark, hfMid, hfBright;  // HF RT60 ratio at Tone -100 / 0 / +100
        float bandwidth;     // Hz, input LPF at Tone 0
        float bandwidthMax;  // Hz, upper limit for the input LPF
        float modDepthMs;    // modulation depth at Mod 100 %
        float modRate;       // Hz, mean rate of the random walks
        float outGain;       // level calibration
        float colourDb;      // mid-range colour (Vintage)
        float directToLate;  // direct (pre-delayed) signal into the late network
        float erToLate;      // early reflections into the late network (build-up)
        float directOut;     // diffused input straight to the output (instant onset)
    };

    inline const AlgoConfig& config (int a)
    {
        static const AlgoConfig cfg[numAlgos] = {
            //  line  diff  dScl  loop  er    late  erSc  bass  bX     hfX     dark  mid   brt   bw       bwMax    mod   rate  out    col   d>L   er>L  dOut
            {   0.46f,0.62f,0.50f,0.55f,0.90f,0.60f,0.32f,1.00f,200.0f,4500.0f,0.30f,0.60f,0.90f,13000.0f,20000.0f,0.12f,0.90f,0.78f, 0.0f, 0.60f,0.80f,0.00f }, // Ambience
            {   0.48f,0.64f,0.70f,0.55f,0.80f,0.80f,0.55f,1.00f,200.0f,3800.0f,0.30f,0.55f,0.88f,11000.0f,20000.0f,0.18f,0.70f,0.78f, 0.0f, 0.60f,0.80f,0.00f }, // Room
            {   0.72f,0.68f,0.85f,0.60f,0.55f,1.00f,0.80f,1.10f,220.0f,3500.0f,0.28f,0.55f,0.85f,10000.0f,18000.0f,0.30f,0.60f,0.71f, 0.0f, 0.70f,0.70f,0.00f }, // Chamber
            {   1.00f,0.70f,1.00f,0.60f,0.40f,1.00f,1.00f,1.25f,250.0f,3000.0f,0.25f,0.50f,0.80f, 9000.0f,18000.0f,0.45f,0.45f,0.93f, 0.0f, 0.45f,1.00f,0.00f }, // Hall
            {   0.58f,0.75f,1.60f,0.65f,0.00f,1.00f,0.00f,0.85f,300.0f,6000.0f,0.40f,0.70f,0.95f,14000.0f,20000.0f,0.30f,0.80f,0.62f, 0.0f, 1.00f,0.00f,0.35f }, // Plate
            {   0.80f,0.50f,1.00f,0.45f,0.25f,1.00f,0.90f,1.10f,250.0f,2500.0f,0.25f,0.45f,0.70f, 7500.0f,10500.0f,0.65f,0.35f,0.84f, 2.5f, 0.80f,0.50f,0.00f }, // Vintage
        };
        return cfg[juce::jlimit (0, numAlgos - 1, a)];
    }

    inline constexpr int numLines = 16;
    inline constexpr float lineMs[numLines]   = { 23.3f, 25.9f, 28.1f, 30.7f, 33.4f, 36.1f, 39.2f, 42.3f,
                                                  45.7f, 49.3f, 53.1f, 57.4f, 61.9f, 66.8f, 72.1f, 77.9f };
    inline constexpr float loopApMsA[numLines] = { 7.9f, 3.3f, 6.1f, 4.7f, 8.3f, 3.9f, 5.3f, 9.1f,
                                                   4.1f, 7.3f, 3.1f, 6.7f, 5.9f, 8.9f, 4.3f, 7.1f };
    inline constexpr float loopApMsB[numLines] = { 2.3f, 4.9f, 1.7f, 3.7f, 2.9f, 5.3f, 2.1f, 3.1f,
                                                   5.1f, 1.9f, 4.4f, 2.6f, 3.9f, 1.5f, 4.7f, 2.7f };
    inline constexpr float diffMsL[4] = { 1.31f, 2.17f, 3.71f, 5.29f };
    inline constexpr float diffMsR[4] = { 1.49f, 2.41f, 3.43f, 5.67f };

    //==========================================================================
    // Early reflections: a fixed, seeded pattern per algorithm (times at size multiplier 1).
    inline constexpr int numTaps = 24;

    struct ErPattern
    {
        float ms[2][numTaps] {};
        float gain[2][numTaps] {};
    };

    inline const ErPattern& erPattern (int a)
    {
        struct Shape { float firstMs, spanMs, curve, endGain, rise; uint32_t seed; };
        //                                first  span   curve end   rise   seed
        static const Shape shapes[numAlgos] = { { 0.7f, 22.0f, 1.00f, 0.25f, 0.00f, 11u },   // Ambience: dense, short
                                                { 2.5f, 48.0f, 1.25f, 0.30f, 0.00f, 23u },   // Room: walls first, then thinning out
                                                { 1.5f, 38.0f, 1.00f, 0.35f, 0.00f, 37u },   // Chamber: even and dense
                                                { 9.0f, 95.0f, 0.85f, 0.35f, 0.30f, 41u },   // Hall: sparse lateral reflections, builds up
                                                { 1.0f, 10.0f, 1.00f, 0.50f, 0.00f, 53u },   // Plate: unused (erLevel 0)
                                                { 6.0f, 60.0f, 1.00f, 0.30f, 0.10f, 67u } }; // Vintage
        static const auto patterns = []
        {
            std::array<ErPattern, numAlgos> ps {};
            for (int al = 0; al < numAlgos; ++al)
            {
                const auto& sh = shapes[al];
                uint32_t st = sh.seed * 2654435761u + 1u;
                auto rnd = [&st] { st ^= st << 13; st ^= st >> 17; st ^= st << 5; return (float) (st & 0xffffff) / 16777216.0f; };
                for (int side = 0; side < 2; ++side)
                {
                    float energy = 0.0f;
                    for (int k = 0; k < numTaps; ++k)
                    {
                        const float u = juce::jlimit (0.0f, 1.0f, ((float) k + 0.15f + 0.7f * rnd()) / (float) numTaps);
                        const float t = std::pow (u, sh.curve);
                        float g = std::pow (sh.endGain, t);
                        if (sh.rise > 0.0f && t < sh.rise)
                            g *= 0.35f + 0.65f * std::sin (t / sh.rise * juce::MathConstants<float>::pi * 0.5f);
                        g *= 0.6f + 0.4f * rnd();
                        if (rnd() < 0.45f) g = -g;
                        ps[(size_t) al].ms[side][k] = sh.firstMs + sh.spanMs * t;
                        ps[(size_t) al].gain[side][k] = g;
                        energy += g * g;
                    }
                    const float norm = 1.0f / std::sqrt (std::max (1.0e-6f, energy));
                    for (int k = 0; k < numTaps; ++k)
                        ps[(size_t) al].gain[side][k] *= norm;
                }
            }
            return ps;
        }();
        return patterns[(size_t) juce::jlimit (0, numAlgos - 1, a)];
    }

    /** Size 0..1 -> delay multiplier 0.5..1.5 (exponential). */
    inline float sizeMultiplier (float size01) { return 0.5f * std::pow (3.0f, juce::jlimit (0.0f, 1.0f, size01)); }

    /** Tone -1..+1 -> HF RT60 ratio. */
    inline float hfRatio (const AlgoConfig& c, float tone)
    {
        return tone < 0.0f ? juce::jmap (-tone, c.hfMid, c.hfDark) : juce::jmap (tone, c.hfMid, c.hfBright);
    }

    /** Tone -1..+1 -> input bandwidth in Hz. */
    inline float bandwidthHz (const AlgoConfig& c, float tone)
    {
        return juce::jlimit (1500.0f, c.bandwidthMax, c.bandwidth * std::pow (2.0f, tone * 1.3f));
    }

    /** Design target: RT60 at frequency f relative to the Decay setting (bass / mid / high regions,
        smooth log-frequency transitions). bassScale is the user's Bass Decay multiplier. */
    inline float decayRatioAt (const AlgoConfig& c, float tone, float bassScale, float f)
    {
        auto blend = [] (float f0, float x) { // 0 well below f0, 1 well above (about one octave each side)
            const float o = std::log2 (std::max (1.0f, x) / f0);
            return juce::jlimit (0.0f, 1.0f, 0.5f + 0.5f * o);
        };
        const float bass = c.bassMult * bassScale, high = hfRatio (c, tone);
        const float inv = 1.0f / bass + (1.0f - 1.0f / bass) * blend (c.bassXover, f)
                        + (1.0f / high - 1.0f) * blend (c.hfXover, f);
        return 1.0f / inv;
    }

    struct Settings
    {
        int algo = Hall;
        float preDelayMs = 20.0f;
        float decayS = 2.0f;
        float size = 0.5f;     // 0..1
        float tone = 0.0f;     // -1..+1
        float lowCutHz = 100.0f;
        float mod = 0.3f;      // 0..1

        // Added in v2.1 – the defaults reproduce the earlier behaviour (Nordlys does not set them).
        float bassMul = 1.0f;       // Bass Decay: multiplies the algorithm's bass RT60 (0.25..4)
        float highCutHz = 20000.0f; // high cut of the reverb (12 dB/oct, combined with Tone's bandwidth)
        float earlyLate = 0.0f;     // -1 = only early reflections, 0 = both, +1 = only the late tail
        float width = 1.0f;         // stereo width of the reverb, 0 (mono) .. 2
        float duck = 0.0f;          // 0..1: the reverb ducks while the input is playing
        bool freeze = false;        // hold the tail indefinitely, no new input
    };

    //==========================================================================
    class DelayLine
    {
    public:
        void setMaxSamples (int n)
        {
            int sz = 1;
            while (sz < n + 4) sz <<= 1;
            buf.assign ((size_t) sz, 0.0f);
            mask = sz - 1;
            pos = 0;
        }
        void clear() { std::fill (buf.begin(), buf.end(), 0.0f); }
        void push (float x) noexcept { pos = (pos + 1) & mask; buf[(size_t) pos] = x; }

        /** Integer read: d = 0 is the sample just pushed. */
        float at (int d) const noexcept { return buf[(size_t) ((pos - d) & mask)]; }

        /** Fractional read with 4-point Hermite interpolation (d >= 1). */
        float read (float d) const noexcept
        {
            const int i = (int) d;
            const float f = d - (float) i;
            const float xm1 = at (i - 1), x0 = at (i), x1 = at (i + 1), x2 = at (i + 2);
            const float c1 = 0.5f * (x1 - xm1);
            const float c2 = xm1 - 2.5f * x0 + 2.0f * x1 - 0.5f * x2;
            const float c3 = 0.5f * (x2 - xm1) + 1.5f * (x0 - x1);
            return ((c3 * f + c2) * f + c1) * f + x0;
        }

    private:
        std::vector<float> buf;
        int mask = 0, pos = 0;
    };

    /** Schroeder allpass with a fixed integer delay. */
    struct Allpass
    {
        DelayLine line;
        int len = 1;
        void prepare (int maxLen) { line.setMaxSamples (maxLen + 1); }
        float process (float x, float g) noexcept
        {
            const float d = line.at (len - 1);
            const float v = x - g * d;
            line.push (v);
            return d + g * v;
        }
    };

    struct Biquad
    {
        float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
        float process (float x) noexcept
        {
            const float y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            return y;
        }
        void reset() { z1 = z2 = 0.0f; }
        void set (double B0, double B1, double B2, double A0, double A1, double A2)
        {
            b0 = (float) (B0 / A0); b1 = (float) (B1 / A0); b2 = (float) (B2 / A0);
            a1 = (float) (A1 / A0); a2 = (float) (A2 / A0);
        }
        void lowpass (double fs, double f, double q = 0.7071)
        {
            const double w = juce::MathConstants<double>::twoPi * f / fs, c = std::cos (w), al = std::sin (w) / (2 * q);
            set ((1 - c) / 2, 1 - c, (1 - c) / 2, 1 + al, -2 * c, 1 - al);
        }
        void highpass (double fs, double f, double q = 0.7071)
        {
            const double w = juce::MathConstants<double>::twoPi * f / fs, c = std::cos (w), al = std::sin (w) / (2 * q);
            set ((1 + c) / 2, -(1 + c), (1 + c) / 2, 1 + al, -2 * c, 1 - al);
        }
        void peak (double fs, double f, double q, double db)
        {
            const double A = std::pow (10.0, db / 40.0), w = juce::MathConstants<double>::twoPi * f / fs;
            const double c = std::cos (w), al = std::sin (w) / (2 * q);
            set (1 + al * A, -2 * c, 1 - al * A, 1 + al / A, -2 * c, 1 - al / A);
        }
    };

    /** RBJ shelving filters (slope S = 1: steepest without overshoot) for the decay loop.
        The cos/sin terms depend only on the corner frequency, so they are computed once per update. */
    struct ShelfShape
    {
        double c, a;
        ShelfShape (double fs, double f0)
        {
            const double w = juce::MathConstants<double>::twoPi * f0 / fs;
            c = std::cos (w);
            a = std::sin (w) * 0.5 * juce::MathConstants<double>::sqrt2; // alpha for S = 1
        }
        /** Gain 'ratio' (linear) well below f0, 1 above. */
        void lowShelf (Biquad& b, float ratio) const
        {
            const double A = std::sqrt (std::max (1.0e-6, (double) ratio)), sA = 2.0 * std::sqrt (A) * a;
            b.set (A * ((A + 1) - (A - 1) * c + sA), 2 * A * ((A - 1) - (A + 1) * c), A * ((A + 1) - (A - 1) * c - sA),
                   (A + 1) + (A - 1) * c + sA, -2 * ((A - 1) + (A + 1) * c), (A + 1) + (A - 1) * c - sA);
        }
        /** Gain 'ratio' (linear) well above f0, 1 below. */
        void highShelf (Biquad& b, float ratio) const
        {
            const double A = std::sqrt (std::max (1.0e-6, (double) ratio)), sA = 2.0 * std::sqrt (A) * a;
            b.set (A * ((A + 1) + (A - 1) * c + sA), -2 * A * ((A - 1) + (A + 1) * c), A * ((A + 1) + (A - 1) * c - sA),
                   (A + 1) - (A - 1) * c + sA, 2 * ((A - 1) - (A + 1) * c), (A + 1) - (A - 1) * c - sA);
        }
    };

    /** Smooth random walk in -1..+1: new random target every segment, joined with smoothstep. */
    struct RandomWalk
    {
        uint32_t state = 1;
        float from = 0.0f, to = 0.0f, phase = 0.0f, inc = 0.0f, rateHz = 1.0f;

        float nextRandom() noexcept
        {
            state ^= state << 13; state ^= state >> 17; state ^= state << 5;
            return (float) (state & 0xffffff) / 16777216.0f;
        }
        void seed (uint32_t s, float startPhase) { state = s * 2654435761u + 7u; from = 2.0f * nextRandom() - 1.0f; to = 2.0f * nextRandom() - 1.0f; phase = startPhase; }
        void newSegment (double fs) noexcept
        {
            from = to;
            // next target: random, but never a tiny step (keeps the motion even)
            float t = 2.0f * nextRandom() - 1.0f;
            if (std::abs (t - from) < 0.5f) t = from > 0.0f ? t - 0.75f : t + 0.75f;
            to = juce::jlimit (-1.0f, 1.0f, t);
            inc = (float) (rateHz * (0.7 + 0.6 * nextRandom()) / fs);
        }
        float tick (double fs) noexcept
        {
            phase += inc;
            if (phase >= 1.0f) { phase -= 1.0f; newSegment (fs); }
            const float p = phase;
            return from + (to - from) * (p * p * (3.0f - 2.0f * p));
        }
    };

    //==========================================================================
    class Engine
    {
    public:
        static constexpr int subBlock = 32;
        static constexpr float maxPreDelayMs = 250.0f;

        void prepare (double sampleRate)
        {
            fs = sampleRate;
            const float msToS = (float) fs * 0.001f;

            // pre-delay + early reflections share one line per channel (longest ER pattern: Hall, ~104 ms x 1.5)
            const int preMax = (int) std::ceil ((maxPreDelayMs + 110.0f * 1.5f + 10.0f) * msToS);
            pre[0].setMaxSamples (preMax);
            pre[1].setMaxSamples (preMax);

            for (int i = 0; i < numLines; ++i)
            {
                lines[i].setMaxSamples ((int) std::ceil ((lineMs[i] * 1.5f + 3.0f) * msToS) + 8);
                loopA[i].prepare ((int) std::ceil (loopApMsA[i] * msToS) + 2);
                loopB[i].prepare ((int) std::ceil (loopApMsB[i] * msToS) + 2);
                walk[i].seed ((uint32_t) (i + 1) * 977u, (float) i / (float) numLines);
            }
            for (int k = 0; k < 4; ++k)
            {
                diffL[k].prepare ((int) std::ceil (diffMsL[k] * 1.7f * msToS) + 2);
                diffR[k].prepare ((int) std::ceil (diffMsR[k] * 1.7f * msToS) + 2);
            }
            erSmear[0].prepare ((int) std::ceil (6.0f * msToS) + 2);
            erSmear[1].prepare ((int) std::ceil (6.0f * msToS) + 2);

            initialised = false;
            reset();
        }

        void reset()
        {
            for (auto& p : pre) p.clear();
            for (auto& l : lines) l.clear();
            for (auto& a : loopA) a.line.clear();
            for (auto& a : loopB) a.line.clear();
            for (auto& a : diffL) a.line.clear();
            for (auto& a : diffR) a.line.clear();
            for (auto& a : erSmear) a.line.clear();
            for (auto& b : lowCut) b.reset();
            for (auto& b : bandLp) b.reset();
            for (auto& b : colour) b.reset();
            for (auto& b : shelfLo) b.reset();
            for (auto& b : shelfHi) b.reset();
            decayDirty = true;
        }

        /** Processes in place. numIn: 1 or 2 input channels, numOut: 1 or 2 output channels. */
        void process (float* const* ch, int numIn, int numOut, int n, const Settings& target)
        {
            if (! initialised)
            {
                applyAlgo (target.algo);
                sm = target;
                preA = std::max (1.0f, juce::jlimit (0.0f, maxPreDelayMs, target.preDelayMs) * (float) fs * 0.001f);
                preXfading = false;
                initialised = true;
                fade = 1.0f;
                fadeDir = 0;
            }

            for (int start = 0; start < n; start += subBlock)
            {
                const int len = std::min (subBlock, n - start);
                updateSubBlock (target, len);

                const bool ducking = duckAmount > 0.0f || duckGain < 0.9999f;
                for (int i = start; i < start + len; ++i)
                {
                    const float inL = ch[0][i];
                    const float inR = numIn > 1 ? ch[1][i] : inL;
                    float l, r;
                    tick (inL, inR, l, r);

                    fade = juce::jlimit (0.0f, 1.0f, fade + (float) fadeDir * fadeStep);
                    float g = fade;
                    if (ducking)
                    {
                        const float x = std::max (std::abs (inL), std::abs (inR));
                        duckEnv += (x - duckEnv) * (x > duckEnv ? duckAtt : duckRel);
                        duckGain += (duckTarget - duckGain) * (duckTarget < duckGain ? duckDown : duckUp);
                        g *= duckGain;
                    }
                    l *= g; r *= g;
                    if (std::abs (widthNow - 1.0f) > 1.0e-4f)
                    {
                        const float m = 0.5f * (l + r), sd = 0.5f * (l - r) * widthNow;
                        l = m + sd; r = m - sd;
                    }

                    if (numOut > 1) { ch[0][i] = l; ch[1][i] = r; }
                    else            { ch[0][i] = 0.5f * (l + r); }
                }

                // algorithm switch: once faded out, clear the network and fade back in
                if (fadeDir < 0 && fade <= 0.0f)
                {
                    reset();
                    applyAlgo (pendingAlgo);
                    fadeDir = 1;
                }
                else if (fadeDir > 0 && fade >= 1.0f)
                    fadeDir = 0;
            }
        }

        int getAlgo() const { return algo; }

    private:
        void applyAlgo (int a)
        {
            algo = juce::jlimit (0, numAlgos - 1, a);
            cfg = &config (algo);
            er = &erPattern (algo);
            const float msToS = (float) fs * 0.001f;
            for (int k = 0; k < 4; ++k)
            {
                diffL[k].len = std::max (1, (int) std::lround (diffMsL[k] * cfg->diffScale * msToS));
                diffR[k].len = std::max (1, (int) std::lround (diffMsR[k] * cfg->diffScale * msToS));
            }
            const float apScale = std::sqrt (cfg->lineScale);
            for (int i = 0; i < numLines; ++i)
            {
                loopA[i].len = std::max (1, (int) std::lround (loopApMsA[i] * apScale * msToS));
                loopB[i].len = std::max (1, (int) std::lround (loopApMsB[i] * apScale * msToS));
            }
            erSmear[0].len = std::max (1, (int) std::lround (3.3f * msToS));
            erSmear[1].len = std::max (1, (int) std::lround (4.1f * msToS));

            if (cfg->colourDb != 0.0f)
                for (auto& b : colour) b.peak (fs, 900.0, 0.7, cfg->colourDb);
            for (auto& b : colour) b.reset();
            filtersDirty = true;
            decayDirty = true;
        }

        void updateSubBlock (const Settings& t, int len)
        {
            if (t.algo != algo && fadeDir >= 0)
            {
                pendingAlgo = t.algo;
                fadeDir = -1;
            }
            else if (fadeDir < 0)
                pendingAlgo = t.algo;

            // one-pole smoothing towards the targets (~80 ms)
            const float a = 1.0f - std::exp (-(float) len / (0.08f * (float) fs));
            const float aSize = 1.0f - std::exp (-(float) len / (0.5f * (float) fs));
            auto toward = [] (float& v, float target, float coeff) { v += (target - v) * coeff; };
            toward (sm.decayS, t.decayS, a);
            toward (sm.size, t.size, aSize);
            toward (sm.mod, t.mod, a);
            const float oldTone = sm.tone, oldCut = sm.lowCutHz, oldHigh = sm.highCutHz;
            toward (sm.tone, t.tone, a);
            toward (sm.lowCutHz, t.lowCutHz, a);
            toward (sm.highCutHz, juce::jlimit (500.0f, 20000.0f, t.highCutHz), a);
            toward (sm.bassMul, juce::jlimit (0.1f, 4.0f, t.bassMul), a);
            toward (sm.earlyLate, juce::jlimit (-1.0f, 1.0f, t.earlyLate), a);
            toward (sm.width, juce::jlimit (0.0f, 2.0f, t.width), a);
            toward (freezeAmt, t.freeze ? 1.0f : 0.0f, 1.0f - std::exp (-(float) len / (0.05f * (float) fs)));
            if (freezeAmt < 1.0e-4f && ! t.freeze) freezeAmt = 0.0f;
            if (freezeAmt > 0.9999f && t.freeze)   freezeAmt = 1.0f;

            const float msToS = (float) fs * 0.001f;
            const auto& c = *cfg;

            // filters (only when they actually move)
            if (filtersDirty || std::abs (sm.tone - oldTone) > 1.0e-4f || std::abs (sm.lowCutHz - oldCut) > 1.0e-3f
                || std::abs (sm.highCutHz - oldHigh) > 1.0e-2f)
            {
                const double nyq = 0.45 * fs;
                for (auto& b : lowCut) b.highpass (fs, juce::jlimit (10.0, nyq, (double) sm.lowCutHz));
                const double bw = std::min ((double) bandwidthHz (c, sm.tone), (double) sm.highCutHz);
                for (auto& b : bandLp) b.lowpass (fs, std::min (bw, nyq));
                filtersDirty = false;
            }

            // pre-delay: jumping read position is crossfaded (moving it would pitch-shift and click)
            const float preTarget = std::max (1.0f, juce::jlimit (0.0f, maxPreDelayMs, t.preDelayMs) * msToS);
            if (! preXfading && std::abs (preTarget - preA) > 0.5f)
            {
                preB = preTarget;
                preXf = 0.0f;
                preXfading = true;
            }
            const float sizeMul = sizeMultiplier (sm.size);
            erTimeMul = c.erScale * sizeMul * msToS;

            // FDN delays and per-line decay filters
            const float rt = std::max (0.1f, sm.decayS);
            const float hfR = hfRatio (c, sm.tone);
            for (int i = 0; i < numLines; ++i)
                baseLen[i] = std::max (8.0f, lineMs[i] * c.lineScale * sizeMul * msToS);

            const float key[] = { rt, sizeMul, hfR, sm.bassMul, freezeAmt };
            bool changed = decayDirty;
            for (int k = 0; k < 5; ++k)
                changed = changed || std::abs (key[k] - decayKey[k]) > 1.0e-6f * std::max (1.0f, std::abs (key[k]));
            if (changed)
            {
                std::copy (std::begin (key), std::end (key), std::begin (decayKey));
                decayDirty = false;
                // Freeze: every band glides towards a ~5 minute RT60
                constexpr float freezeRt = 300.0f;
                auto toFreeze = [&] (float r) { return r + (freezeRt - r) * freezeAmt; };
                const float rtMid = toFreeze (rt), rtBass = toFreeze (rt * c.bassMult * sm.bassMul), rtHigh = toFreeze (rt * hfR);

                const ShelfShape lo (fs, c.bassXover), hi (fs, std::min (c.hfXover, 0.4f * (float) fs));
                for (int i = 0; i < numLines; ++i)
                {
                    const float loopSamples = baseLen[i] + (float) (loopA[i].len + loopB[i].len);
                    auto g = [&] (float rt60) { return std::min (0.9995f, std::pow (10.0f, -3.0f * loopSamples / (rt60 * (float) fs))); };
                    const float gm = g (rtMid), gb = g (rtBass), gh = g (rtHigh);
                    gMid[i] = gm;
                    lo.lowShelf (shelfLo[i], gb / gm);
                    hi.highShelf (shelfHi[i], gh / gm);
                }
            }

            erGain   = sm.earlyLate > 0.0f ? 1.0f - sm.earlyLate : 1.0f;
            lateGain = sm.earlyLate < 0.0f ? 1.0f + sm.earlyLate : 1.0f;
            widthNow = sm.width;
            inGate   = 1.0f - freezeAmt;

            // ducking: 0 dB below -50 dBFS input, full depth (24 dB x amount) from -20 dBFS
            duckAmount = juce::jlimit (0.0f, 1.0f, t.duck);
            {
                const float envDb = 20.0f * std::log10 (duckEnv + 1.0e-9f);
                const float depthDb = 24.0f * duckAmount * juce::jlimit (0.0f, 1.0f, (envDb + 50.0f) / 30.0f);
                duckTarget = std::pow (10.0f, -depthDb / 20.0f);
            }
            // fast level detector; the gain itself ducks in ~10 ms and recovers in ~250 ms
            duckAtt  = 1.0f - std::exp (-1.0f / (0.002f * (float) fs));
            duckRel  = 1.0f - std::exp (-1.0f / (0.06f * (float) fs));
            duckDown = 1.0f - std::exp (-1.0f / (0.010f * (float) fs));
            duckUp   = 1.0f - std::exp (-1.0f / (0.25f * (float) fs));

            modDepth = c.modDepthMs * sm.mod * msToS;
            const float rateScale = 0.6f + 0.8f * sm.mod;
            for (int i = 0; i < numLines; ++i)
                walk[i].rateHz = c.modRate * rateScale * (0.75f + 0.035f * (float) i);

            // output level: calibrated so a long hall is not much louder than a short room
            outGain = c.outGain * std::pow (std::max (0.2f, rt) / 2.0f, -0.35f);

            fadeStep = 1.0f / (0.02f * (float) fs);
            preXfStep = 1.0f / (0.03f * (float) fs);
        }

        static void hadamard16 (float* x) noexcept
        {
            for (int h = 1; h < numLines; h <<= 1)
                for (int i = 0; i < numLines; i += h << 1)
                    for (int j = i; j < i + h; ++j)
                    {
                        const float p = x[j], q = x[j + h];
                        x[j] = p + q;
                        x[j + h] = p - q;
                    }
            for (int i = 0; i < numLines; ++i) x[i] *= 0.25f; // 1/sqrt(16)
        }

        /** Reads the direct sound and every early-reflection tap (kept per tap: each FDN line is fed its own taps). */
        void readPre (float p, float& dl, float& dr, float (&taps)[2][numTaps]) const noexcept
        {
            dl = pre[0].read (p);
            dr = pre[1].read (p);
            if (cfg->erLevel > 0.0f || cfg->erToLate > 0.0f)
                for (int k = 0; k < numTaps; ++k)
                {
                    taps[0][k] = er->gain[0][k] * pre[0].read (p + er->ms[0][k] * erTimeMul);
                    taps[1][k] = er->gain[1][k] * pre[1].read (p + er->ms[1][k] * erTimeMul);
                }
        }

        void tick (float inL, float inR, float& outL, float& outR) noexcept
        {
            const auto& c = *cfg;

            // input filtering
            float xl = bandLp[0].process (lowCut[0].process (inL)) * inGate;
            float xr = bandLp[1].process (lowCut[1].process (inR)) * inGate;
            pre[0].push (xl);
            pre[1].push (xr);

            const bool useEr = c.erLevel > 0.0f || c.erToLate > 0.0f;
            float dl, dr;
            readPre (preA, dl, dr, tapsA);
            if (preXfading)
            {
                float bl, br;
                readPre (preB, bl, br, tapsB);
                const float w = preXf;
                dl += (bl - dl) * w;  dr += (br - dr) * w;
                if (useEr)
                    for (int k = 0; k < numTaps; ++k)
                    {
                        tapsA[0][k] += (tapsB[0][k] - tapsA[0][k]) * w;
                        tapsA[1][k] += (tapsB[1][k] - tapsA[1][k]) * w;
                    }
                preXf += preXfStep;
                if (preXf >= 1.0f) { preA = preB; preXfading = false; }
            }

            float erL = 0.0f, erR = 0.0f;
            if (useEr)
            {
                float cl = 0.0f, cr = 0.0f;
                for (int k = 0; k < numTaps; ++k) { cl += tapsA[0][k]; cr += tapsA[1][k]; }
                // a little cross-feed keeps the image coherent
                erL = erSmear[0].process (cl + 0.25f * cr, 0.5f);
                erR = erSmear[1].process (cr + 0.25f * cl, 0.5f);
            }

            // late input: diffused direct sound; the reflections are fed per line below
            float sl = c.directToLate * dl, sr = c.directToLate * dr;
            for (int k = 0; k < 4; ++k)
            {
                sl = diffL[k].process (sl, c.diffusion);
                sr = diffR[k].process (sr, c.diffusion);
            }

            // FDN
            float y[numLines];
            for (int i = 0; i < numLines; ++i)
            {
                const float m = walk[i].tick (fs);
                float v = lines[i].read (baseLen[i] + modDepth * (1.0f + m));
                v = loopA[i].process (v, c.loopDiff);
                v = loopB[i].process (v, -c.loopDiff);

                // frequency-dependent decay: mid gain x low shelf (bass) x high shelf (treble)
                y[i] = gMid[i] * shelfHi[i].process (shelfLo[i].process (v));
            }

            float lateL = 0.0f, lateR = 0.0f;
            for (int i = 0; i < numLines; ++i)
            {
                lateL += outSignL[i] * y[i];
                lateR += outSignR[i] * y[i];
            }

            hadamard16 (y);
            for (int i = 0; i < numLines; ++i)
            {
                // each line gets its own pair of reflections, so their comb patterns do not add up coherently
                const int side = i & 1;
                const float erIn = useEr ? c.erToLate * 1.2f * (tapsA[side][i] + tapsA[side][i + 8]) : 0.0f;
                lines[i].push (y[i] + inject[i] * (side ? sr : sl) + erIn);
            }

            constexpr float lateNorm = 0.3535534f; // keeps the late level of the 8-line v1 engine
            const float eg = erGain * outGain, lg = lateGain * outGain * c.lateLevel * lateNorm;
            float l = eg * (c.erLevel * erL + c.directOut * sl) + lg * lateL;
            float r = eg * (c.erLevel * erR + c.directOut * sr) + lg * lateR;
            if (c.colourDb != 0.0f)
            {
                l = colour[0].process (l);
                r = colour[1].process (r);
            }
            outL = l;
            outR = r;
        }

        double fs = 48000.0;
        bool initialised = false;
        int algo = Hall, pendingAlgo = Hall;
        const AlgoConfig* cfg = &config (Hall);
        const ErPattern* er = &erPattern (Hall);
        Settings sm;
        bool filtersDirty = true;

        DelayLine pre[2];
        DelayLine lines[numLines];
        Allpass loopA[numLines], loopB[numLines];
        Allpass diffL[4], diffR[4], erSmear[2];
        Biquad lowCut[2], bandLp[2], colour[2];
        RandomWalk walk[numLines];
        float tapsA[2][numTaps] {}, tapsB[2][numTaps] {};

        float preA = 1.0f, preB = 1.0f, preXf = 0.0f, preXfStep = 0.001f;
        bool preXfading = false;
        float erTimeMul = 1.0f, modDepth = 0.0f, outGain = 1.0f;
        float baseLen[numLines] {}, gMid[numLines] {};
        Biquad shelfLo[numLines], shelfHi[numLines];
        float decayKey[5] {};
        bool decayDirty = true;

        float erGain = 1.0f, lateGain = 1.0f, widthNow = 1.0f, inGate = 1.0f, freezeAmt = 0.0f;
        float duckAmount = 0.0f, duckEnv = 0.0f, duckGain = 1.0f, duckTarget = 1.0f;
        float duckAtt = 0.01f, duckRel = 0.001f, duckDown = 0.01f, duckUp = 0.001f;

        float fade = 1.0f, fadeStep = 0.001f;
        int fadeDir = 0;

        // injection and output taps: orthogonal, balanced sign patterns (Hadamard rows 7 and 11, scrambled)
        static constexpr float inject[numLines]   = { 0.5f, 0.5f, -0.5f, 0.5f, 0.5f, -0.5f, -0.5f, -0.5f,
                                                      -0.5f, 0.5f, 0.5f, -0.5f, 0.5f, -0.5f, 0.5f, 0.5f };
        static constexpr float outSignL[numLines] = { 1, 1, -1, 1, 1, 1, -1, 1, 1, -1, 1, 1, 1, -1, -1, -1 };
        static constexpr float outSignR[numLines] = { 1, 1, -1, 1, -1, -1, 1, -1, -1, 1, -1, -1, 1, -1, -1, -1 };
    };
}
