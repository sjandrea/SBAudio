#pragma once

#include "DspBasics.h"
#include "Dynamics.h"
#include <juce_dsp/juce_dsp.h>

// Tone modules: dynamic EQ, vocal stabilizer (resonance suppressor), unmask (sidechain) and saturation/exciter.
namespace galder
{
    //==========================================================================
    enum EqType { EqBell, EqLowShelf, EqHighShelf, EqLowCut, EqHighCut, EqNotch, numEqTypes };
    constexpr int numEqBands = 8;

    struct EqBandParams
    {
        bool on = false; int type = EqBell; float freq = 1000.0f, gainDb = 0.0f, q = 1.0f; int slope = 1;
        bool dyn = false; float threshDb = -30.0f, rangeDb = -6.0f;
    };
    struct EqParams { std::array<EqBandParams, numEqBands> bands {}; };

    /** Sets up to four biquads for one band; returns how many are used. */
    inline int designBand (std::array<Biquad, 4>& f, const EqBandParams& b, float gainDb, double sr)
    {
        switch (b.type)
        {
            case EqLowCut: case EqHighCut:
            {
                const int sections = b.slope == 0 ? 1 : (b.slope == 1 ? 2 : 4);
                for (int k = 0; k < sections; ++k)
                    f[(size_t) k].set (b.type == EqLowCut ? Biquad::HighPass : Biquad::LowPass, sr, b.freq, butterQ (sections, k));
                return sections;
            }
            case EqLowShelf:  f[0].set (Biquad::LowShelf, sr, b.freq, std::min (b.q, 2.0f), gainDb); return 1;
            case EqHighShelf: f[0].set (Biquad::HighShelf, sr, b.freq, std::min (b.q, 2.0f), gainDb); return 1;
            case EqNotch:     f[0].set (Biquad::Notch, sr, b.freq, b.q); return 1;
            default:          f[0].set (Biquad::Bell, sr, b.freq, b.q, gainDb); return 1;
        }
    }

    inline double eqBandResponseDb (const EqBandParams& b, float gainDb, double f, double sr)
    {
        std::array<Biquad, 4> fl;
        const int n = designBand (fl, b, gainDb, sr);
        double db = 0.0;
        for (int k = 0; k < n; ++k) db += fl[(size_t) k].magnitudeDb (f, sr);
        return db;
    }

    class DynamicEq
    {
    public:
        void prepare (double rate) { sr = rate; for (auto& e : env) e.set (sr, 3.0f, 90.0f); reset(); }
        void reset()
        {
            for (auto& ch : filt) for (auto& band : ch) for (auto& b : band) b.reset();
            for (auto& d : det) d.reset();
            for (auto& e : env) e.reset();
            for (auto& u : used) u = 0;
            for (auto& g : lastGain) g = -999.0f;
            last = {};
        }

        void process (float* L, float* R, int n, const EqParams& p) noexcept
        {
            for (int start = 0; start < n; start += subBlock)
            {
                const int len = std::min (subBlock, n - start);
                for (int b = 0; b < numEqBands; ++b)
                {
                    const auto& bp = p.bands[(size_t) b];
                    if (! bp.on) { used[(size_t) b] = 0; effGain[(size_t) b].store (0.0f, std::memory_order_relaxed); continue; }
                    float g = bp.gainDb;
                    const bool dynamic = bp.dyn && (bp.type == EqBell || bp.type == EqLowShelf || bp.type == EqHighShelf);
                    if (dynamic)
                    {
                        if (! sameDet (bp, last.bands[(size_t) b]) || used[(size_t) b] == 0)
                            det[(size_t) b].set (Biquad::BandPass, sr, bp.freq, std::max (0.5f, bp.q));
                        float lvl = 0.0f;
                        for (int i = start; i < start + len; ++i)
                        {
                            const float x = R != nullptr ? 0.5f * (L[i] + R[i]) : L[i];
                            const float y = det[(size_t) b].process (x);
                            lvl = env[(size_t) b].process (y * y);
                        }
                        const float over = powToDb (lvl) - bp.threshDb;
                        g += bp.rangeDb * clamp01 (over / 12.0f);
                    }
                    if (std::abs (g - lastGain[(size_t) b]) > 0.02f || ! same (bp, last.bands[(size_t) b]) || used[(size_t) b] == 0)
                    {
                        for (auto& ch : filt)
                            used[(size_t) b] = designBand (ch[(size_t) b], bp, g, sr);
                        lastGain[(size_t) b] = g;
                    }
                    effGain[(size_t) b].store (g, std::memory_order_relaxed);
                }
                last = p;

                for (int b = 0; b < numEqBands; ++b)
                {
                    const int u = used[(size_t) b];
                    if (u == 0) continue;
                    for (int k = 0; k < u; ++k)
                    {
                        auto& f0 = filt[0][(size_t) b][(size_t) k];
                        for (int i = start; i < start + len; ++i) L[i] = f0.process (L[i]);
                        if (R != nullptr)
                        {
                            auto& f1 = filt[1][(size_t) b][(size_t) k];
                            for (int i = start; i < start + len; ++i) R[i] = f1.process (R[i]);
                        }
                    }
                }
            }
        }

        std::array<std::atomic<float>, numEqBands> effGain {};

    private:
        static bool same (const EqBandParams& a, const EqBandParams& b)
        {
            return a.on == b.on && a.type == b.type && a.freq == b.freq && a.gainDb == b.gainDb && a.q == b.q && a.slope == b.slope;
        }
        static bool sameDet (const EqBandParams& a, const EqBandParams& b) { return a.freq == b.freq && a.q == b.q; }

        double sr = 48000.0;
        std::array<std::array<std::array<Biquad, 4>, numEqBands>, 2> filt;
        std::array<Biquad, numEqBands> det;
        std::array<Envelope, numEqBands> env;
        std::array<int, numEqBands> used {};
        std::array<float, numEqBands> lastGain {};
        EqParams last;
    };

    //==========================================================================
    struct StabilizerParams { float amount = 0.5f, speed = 0.5f, selectivity = 0.5f, low = 0.5f, mid = 1.0f, high = 0.8f, toneDb = 0.0f; };

    /** Resonance suppressor: a bank of narrow detectors finds bands that stick out above the local
        spectral envelope and turns just those down, continuously and per band. */
    class Stabilizer
    {
    public:
        static constexpr int numBands = 28;

        void prepare (double rate)
        {
            sr = rate;
            const double fMax = std::min (14000.0, sr * 0.45);
            for (int k = 0; k < numBands; ++k)
            {
                freq[(size_t) k] = (float) (120.0 * std::pow (fMax / 120.0, (double) k / (numBands - 1)));
                det[(size_t) k].set (Biquad::BandPass, sr, freq[(size_t) k], 3.5);
            }
            lastTone = 99.0f;
            reset();
        }
        void reset()
        {
            for (auto& d : det) d.reset();
            for (auto& e : env) e.reset (1.0e-8f);
            for (auto& ch : filt) for (auto& f : ch) { f.reset(); f.setIdentity(); }
            for (auto& t : tilt) for (auto& f : t) f.reset();
            red.fill (0.0f); applied.fill (0.0f);
        }

        void process (float* L, float* R, int n, const StabilizerParams& p) noexcept
        {
            const float att = 2.0f + 25.0f * (1.0f - p.speed), rel = 30.0f + 270.0f * (1.0f - p.speed);
            for (auto& e : env) e.set (sr, att, rel);
            const float smooth = 1.0f - std::exp (-(float) subBlock / (float) (sr * 0.001 * (5.0 + 40.0 * (1.0 - p.speed))));
            const float margin = 1.5f + 6.0f * (1.0f - p.selectivity);

            if (p.toneDb != lastTone)
            {
                lastTone = p.toneDb;
                for (auto& t : tilt) { t[0].set (Biquad::LowShelf, sr, 400.0, 0.6, -p.toneDb * 0.5); t[1].set (Biquad::HighShelf, sr, 2500.0, 0.6, p.toneDb * 0.5); }
            }

            for (int start = 0; start < n; start += subBlock)
            {
                const int len = std::min (subBlock, n - start);
                for (int k = 0; k < numBands; ++k)
                {
                    auto& d = det[(size_t) k]; auto& e = env[(size_t) k];
                    for (int i = start; i < start + len; ++i)
                    {
                        const float x = R != nullptr ? 0.5f * (L[i] + R[i]) : L[i];
                        const float y = d.process (x);
                        e.process (y * y);
                    }
                    lvl[(size_t) k] = powToDb (e.y);
                }
                for (int k = 0; k < numBands; ++k)
                {
                    float sum = 0.0f, wsum = 0.0f;
                    for (int j = -4; j <= 4; ++j)
                    {
                        if (j == 0 || k + j < 0 || k + j >= numBands) continue;
                        const float w = 1.0f / (float) std::abs (j);
                        sum += w * lvl[(size_t) (k + j)]; wsum += w;
                    }
                    const float ref = sum / wsum;
                    const float excess = lvl[(size_t) k] - ref - margin;
                    const float f = freq[(size_t) k];
                    const float lw = 1.0f - smoothstep (200.0f, 450.0f, f), hw = smoothstep (2500.0f, 5000.0f, f);
                    const float weight = lw * p.low + hw * p.high + (1.0f - lw - hw) * p.mid;
                    const float want = lvl[(size_t) k] > -75.0f ? std::clamp (excess * p.amount * 1.2f, 0.0f, 12.0f) * weight : 0.0f;
                    red[(size_t) k] += smooth * (want - red[(size_t) k]);
                    if (std::abs (red[(size_t) k] - applied[(size_t) k]) > 0.05f)
                    {
                        applied[(size_t) k] = red[(size_t) k];
                        for (auto& ch : filt) ch[(size_t) k].set (Biquad::Bell, sr, f, 3.5, -applied[(size_t) k]);
                    }
                    reduction[(size_t) k].store (applied[(size_t) k], std::memory_order_relaxed);
                }
                for (int k = 0; k < numBands; ++k)
                {
                    if (applied[(size_t) k] < 0.01f) continue;
                    auto& f0 = filt[0][(size_t) k];
                    for (int i = start; i < start + len; ++i) L[i] = f0.process (L[i]);
                    if (R != nullptr) { auto& f1 = filt[1][(size_t) k]; for (int i = start; i < start + len; ++i) R[i] = f1.process (R[i]); }
                }
            }
            if (std::abs (p.toneDb) > 0.01f)
                for (int i = 0; i < n; ++i)
                {
                    L[i] = tilt[0][1].process (tilt[0][0].process (L[i]));
                    if (R != nullptr) R[i] = tilt[1][1].process (tilt[1][0].process (R[i]));
                }
        }

        float bandFreq (int k) const { return freq[(size_t) k]; }
        std::array<std::atomic<float>, numBands> reduction {};

    private:
        double sr = 48000.0;
        std::array<float, numBands> freq {}, lvl {}, red {}, applied {};
        std::array<Biquad, numBands> det;
        std::array<Envelope, numBands> env;
        std::array<std::array<Biquad, numBands>, 2> filt;
        std::array<std::array<Biquad, 2>, 2> tilt;
        float lastTone = 99.0f;
    };

    //==========================================================================
    struct UnmaskParams { float amountDb = 4.0f, sens = 0.5f; };

    /** Compares the vocal with the music on the sidechain and lifts the vocal where it is masked. */
    class Unmask
    {
    public:
        static constexpr int numBands = 16;

        void prepare (double rate)
        {
            sr = rate;
            const double fMax = std::min (10000.0, sr * 0.45);
            for (int k = 0; k < numBands; ++k)
            {
                freq[(size_t) k] = (float) (150.0 * std::pow (fMax / 150.0, (double) k / (numBands - 1)));
                vDet[(size_t) k].set (Biquad::BandPass, sr, freq[(size_t) k], 1.4);
                mDet[(size_t) k].set (Biquad::BandPass, sr, freq[(size_t) k], 1.4);
                vEnv[(size_t) k].set (sr, 10.0f, 150.0f);
                mEnv[(size_t) k].set (sr, 10.0f, 150.0f);
            }
            reset();
        }
        void reset()
        {
            for (auto& d : vDet) d.reset(); for (auto& d : mDet) d.reset();
            for (auto& e : vEnv) e.reset(); for (auto& e : mEnv) e.reset();
            for (auto& ch : filt) for (auto& f : ch) { f.reset(); f.setIdentity(); }
            boost.fill (0.0f); applied.fill (0.0f);
        }

        /** side: mono music signal (may be nullptr = nothing to compare with). */
        void process (float* L, float* R, const float* side, int n, const UnmaskParams& p) noexcept
        {
            const float smooth = 1.0f - std::exp (-(float) subBlock / (float) (sr * 0.06));
            for (int start = 0; start < n; start += subBlock)
            {
                const int len = std::min (subBlock, n - start);
                for (int k = 0; k < numBands; ++k)
                {
                    for (int i = start; i < start + len; ++i)
                    {
                        const float x = R != nullptr ? 0.5f * (L[i] + R[i]) : L[i];
                        const float v = vDet[(size_t) k].process (x);
                        vEnv[(size_t) k].process (v * v);
                        const float m = side != nullptr ? mDet[(size_t) k].process (side[i]) : 0.0f;
                        mEnv[(size_t) k].process (m * m);
                    }
                    const float vDb = powToDb (vEnv[(size_t) k].y), mDb = powToDb (mEnv[(size_t) k].y);
                    const float masked = mDb - vDb + 6.0f * p.sens;
                    const float want = (side != nullptr && vDb > -60.0f) ? std::clamp (masked * 0.5f * (0.5f + p.sens), 0.0f, p.amountDb) : 0.0f;
                    boost[(size_t) k] += smooth * (want - boost[(size_t) k]);
                    if (std::abs (boost[(size_t) k] - applied[(size_t) k]) > 0.05f)
                    {
                        applied[(size_t) k] = boost[(size_t) k];
                        for (auto& ch : filt) ch[(size_t) k].set (Biquad::Bell, sr, freq[(size_t) k], 1.4, applied[(size_t) k] * 0.7);
                    }
                    lift[(size_t) k].store (applied[(size_t) k] * 0.7f, std::memory_order_relaxed);
                }
                for (int k = 0; k < numBands; ++k)
                {
                    if (applied[(size_t) k] < 0.01f) continue;
                    auto& f0 = filt[0][(size_t) k];
                    for (int i = start; i < start + len; ++i) L[i] = f0.process (L[i]);
                    if (R != nullptr) { auto& f1 = filt[1][(size_t) k]; for (int i = start; i < start + len; ++i) R[i] = f1.process (R[i]); }
                }
            }
        }

        float bandFreq (int k) const { return freq[(size_t) k]; }
        std::array<std::atomic<float>, numBands> lift {};

    private:
        double sr = 48000.0;
        std::array<float, numBands> freq {}, boost {}, applied {};
        std::array<Biquad, numBands> vDet, mDet;
        std::array<Envelope, numBands> vEnv, mEnv;
        std::array<std::array<Biquad, numBands>, 2> filt;
    };

    //==========================================================================
    enum SatMode { SatTape, SatTube, SatWarm, SatConsole, SatRetro, SatClip, numSatModes };
    struct SatParams { int mode = SatTape; float driveDb = 6.0f, toneDb = 0.0f, mix = 1.0f, air = 0.0f, outDb = 0.0f; };

    /** 2x oversampled saturation with six curves and an 'air' exciter. Latency is constant
        (the oversampling filters), also while the module is off. */
    class Saturation
    {
    public:
        void prepare (double rate, int maxBlock)
        {
            sr = rate;
            os = std::make_unique<juce::dsp::Oversampling<float>> (2, 1, juce::dsp::Oversampling<float>::filterHalfBandFIREquiripple, true, true);
            os->initProcessing ((size_t) maxBlock);
            latency = (int) std::lround (os->getLatencyInSamples());
            for (auto& d : dry) d.prepare (latency);
            const double osr = sr * 2.0;
            for (auto& c : chans)
            {
                c.airHp1.set (Biquad::HighPass, osr, 4500.0, 0.7071);
                c.airHp2.set (Biquad::HighPass, osr, 6000.0, 0.7071);
                c.tapeLp.set (Biquad::LowPass, osr, 15000.0, 0.6);
                c.retroLp.set (Biquad::LowPass, osr, 9000.0, 0.7071);
                c.dcA = (float) (1.0 - 2.0 * juce::MathConstants<double>::pi * 12.0 / osr);
            }
            dryBuf.setSize (2, maxBlock);
            fadeArr.assign ((size_t) maxBlock, 0.0f);
            fade.prepare (rate, 20.0f);
            lastTone = 99.0f;
            reset();
        }
        void reset()
        {
            if (os) os->reset();
            for (auto& d : dry) d.clear();
            for (auto& c : chans) { c.airHp1.reset(); c.airHp2.reset(); c.tapeLp.reset(); c.retroLp.reset(); c.dcX = c.dcY = 0.0f; c.toneLo.reset(); c.toneHi.reset(); }
            fade.v = 0.0f;
            levelDb = -20.0f; levelPrimed = false;
        }
        int getLatency() const noexcept { return latency; }

        static float curve (int mode, float u) noexcept
        {
            switch (mode)
            {
                case SatTube:    return (std::tanh (u + 0.3f) - 0.29131261f) / 0.91513696f;
                case SatWarm:    { const float c = std::clamp (u, -1.5f, 1.5f); return c - c * c * c * (4.0f / 27.0f); }
                case SatConsole: { const float a = std::abs (u); return u / std::cbrt (1.0f + a * a * a); }
                case SatRetro:   return std::sin (std::clamp (u, -pi * 0.5f, pi * 0.5f));
                case SatClip:    return std::clamp (u, -1.0f, 1.0f);
                default:         return std::tanh (u);
            }
        }

        void process (float* L, float* R, int n, bool on, const SatParams& p) noexcept
        {
            const int numCh = R != nullptr ? 2 : 1;
            for (int c = 0; c < numCh; ++c)
            {
                const float* src = c == 0 ? L : R;
                auto* d = dryBuf.getWritePointer (c);
                for (int i = 0; i < n; ++i) d[i] = dry[(size_t) c].process (src[i]);
            }

            if (fade.silent (on))
            {
                // keep the latency constant
                std::copy (dryBuf.getReadPointer (0), dryBuf.getReadPointer (0) + n, L);
                if (R != nullptr) std::copy (dryBuf.getReadPointer (1), dryBuf.getReadPointer (1) + n, R);
                os->reset();
                heat.store (0.0f, std::memory_order_relaxed);
                return;
            }

            if (p.toneDb != lastTone)
            {
                lastTone = p.toneDb;
                for (auto& c : chans) { c.toneLo.set (Biquad::LowShelf, sr, 300.0, 0.6, -p.toneDb * 0.5); c.toneHi.set (Biquad::HighShelf, sr, 3000.0, 0.6, p.toneDb * 0.5); }
            }

            // gain staging: the curve sees the vocal as if it sat at -34 dBFS RMS, so a drive setting gives the
            // same amount of saturation whatever level the vocal was recorded at (slow, sung parts only)
            {
                double e = 0.0;
                for (int c = 0; c < numCh; ++c) { const float* x = c == 0 ? L : R; for (int i = 0; i < n; ++i) e += (double) x[i] * x[i]; }
                const float blockDb = powToDb ((float) (e / (double) std::max (1, n * numCh)) + 1.0e-12f);
                if (blockDb > -55.0f && (! levelPrimed || blockDb > levelDb - 18.0f))
                {
                    if (! levelPrimed) { levelDb = blockDb; levelPrimed = true; }
                    else levelDb += (1.0f - std::exp (-(float) n / (float) (0.8 * sr))) * (blockDb - levelDb);
                }
            }
            const float stage = dbToGain (std::clamp (-34.0f - levelDb, -24.0f, 6.0f));

            float* chPtr[2] = { L, R != nullptr ? R : L };
            juce::dsp::AudioBlock<float> block (chPtr, (size_t) numCh, (size_t) n);
            auto up = os->processSamplesUp (block);
            const float k = dbToGain (p.driveDb) * 1.5f * stage;   // 0 dB drive = a faint colour, 6 dB = audible warmth, 12+ dB = clear distortion
            const float air = p.air;
            double diffAcc = 0.0, sigAcc = 0.0;
            for (int c = 0; c < numCh; ++c)
            {
                auto& st = chans[(size_t) c];
                float* x = up.getChannelPointer ((size_t) c);
                const int m = (int) up.getNumSamples();
                for (int i = 0; i < m; ++i)
                {
                    float u = x[i];
                    if (p.mode == SatRetro) u = st.retroLp.process (u);
                    float y = curve (p.mode, u * k) / k;
                    if (p.mode == SatTape) y = st.tapeLp.process (y);
                    // DC blocker (asymmetric curves)
                    const float dc = y - st.dcX + st.dcA * st.dcY; st.dcX = y; st.dcY = dc; y = dc;
                    if (air > 0.0f)
                    {
                        const float h = st.airHp1.process (x[i]);
                        y += air * 1.5f * st.airHp2.process (std::tanh (h * 6.0f) / 3.0f);
                    }
                    diffAcc += (double) (y - x[i]) * (y - x[i]);
                    sigAcc += (double) x[i] * x[i];
                    x[i] = y;
                }
            }
            os->processSamplesDown (block);

            const float outG = dbToGain (p.outDb);
            for (int i = 0; i < n; ++i) fadeArr[(size_t) i] = fade.next (on) * p.mix;
            for (int c = 0; c < numCh; ++c)
            {
                auto& st = chans[(size_t) c];
                float* x = c == 0 ? L : R;
                const float* d = dryBuf.getReadPointer (c);
                for (int i = 0; i < n; ++i)
                {
                    float y = x[i];
                    if (std::abs (p.toneDb) > 0.01f) y = st.toneHi.process (st.toneLo.process (y));
                    x[i] = d[i] + fadeArr[(size_t) i] * (y * outG - d[i]);
                }
            }
            heat.store (sigAcc > 1.0e-9 ? (float) std::sqrt (diffAcc / sigAcc) : 0.0f, std::memory_order_relaxed);
        }

        std::atomic<float> heat { 0.0f };

    private:
        float levelDb = -20.0f;
        bool levelPrimed = false;
        struct Chan
        {
            Biquad airHp1, airHp2, tapeLp, retroLp, toneLo, toneHi;
            float dcX = 0.0f, dcY = 0.0f, dcA = 0.999f;
        };
        double sr = 48000.0;
        std::unique_ptr<juce::dsp::Oversampling<float>> os;
        int latency = 0;
        std::array<FixedDelay, 2> dry;
        std::array<Chan, 2> chans;
        juce::AudioBuffer<float> dryBuf;
        std::vector<float> fadeArr;
        Fader fade;
        float lastTone = 99.0f;
    };
}
