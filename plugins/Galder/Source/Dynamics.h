#pragma once

#include "DspBasics.h"

// Dynamics and repair modules: gate, breath control, de-plosive, level rider, compressor,
// serial compressor, de-esser and the output limiter. All work linked on stereo (or mono when R == nullptr).
namespace galder
{
    inline float linkedPower (const float* L, const float* R, int i) noexcept
    {
        const float a = L[i] * L[i];
        return R != nullptr ? std::max (a, R[i] * R[i]) : a;
    }

    //==========================================================================
    struct GateParams { float threshDb = -50.0f, rangeDb = 30.0f, attackMs = 1.0f, holdMs = 50.0f, releaseMs = 120.0f; };

    class Gate
    {
    public:
        void prepare (double rate) { sr = rate; hp.set (Biquad::HighPass, sr, 90.0, 0.7071); env.set (sr, 0.3f, 25.0f); reset(); }
        void reset() { hp.reset(); env.reset(); g = 1.0f; holdLeft = 0; open = false; }

        void process (float* L, float* R, int n, const GateParams& p) noexcept
        {
            const float att = msToCoeff (p.attackMs, sr), rel = msToCoeff (p.releaseMs, sr);
            const float floorG = dbToGain (-p.rangeDb);
            const int hold = (int) (p.holdMs * 0.001f * (float) sr);
            float minG = 1.0f;
            for (int i = 0; i < n; ++i)
            {
                const float x = R != nullptr ? 0.5f * (L[i] + R[i]) : L[i];
                const float h = hp.process (x);
                const float lvl = powToDb (env.process (h * h));
                if (lvl > p.threshDb) { open = true; holdLeft = hold; }
                else if (lvl < p.threshDb - 4.0f) { if (holdLeft > 0) --holdLeft; else open = false; }
                const float tgt = open ? 1.0f : floorG;
                g += (tgt > g ? att : rel) * (tgt - g);
                L[i] *= g; if (R != nullptr) R[i] *= g;
                minG = std::min (minG, g);
            }
            grDb.store (gainToDb (minG), std::memory_order_relaxed);
            isOpen.store (open, std::memory_order_relaxed);
        }

        std::atomic<float> grDb { 0.0f };
        std::atomic<bool> isOpen { false };

    private:
        double sr = 48000.0;
        Biquad hp; Envelope env;
        float g = 1.0f; int holdLeft = 0; bool open = false;
    };

    //==========================================================================
    struct BreathParams { float reduceDb = 12.0f, sens = 0.5f; };

    /** Finds breaths (quiet, noisy, unvoiced sounds between phrases) and turns them down. */
    class BreathControl
    {
    public:
        void prepare (double rate)
        {
            sr = rate;
            lowBp.set (Biquad::BandPass, sr, 400.0, 0.6);
            hiHp.set (Biquad::HighPass, sr, 2000.0, 0.7071);
            hiLp.set (Biquad::LowPass, sr, 8000.0, 0.7071);
            full.set (sr, 4.0f, 30.0f); lo.set (sr, 4.0f, 30.0f); hi.set (sr, 4.0f, 30.0f);
            zcr.setTime (sr, 15.0f);
            phrase.set (sr, 5.0f, 1500.0f);
            gs.set (sr, 10.0f, 70.0f);
            reset();
        }
        void reset() { lowBp.reset(); hiHp.reset(); hiLp.reset(); full.reset(); lo.reset(); hi.reset(); zcr.reset(); phrase.reset (-60.0f); gs.reset(); prev = 0.0f; }

        void process (float* L, float* R, int n, const BreathParams& p) noexcept
        {
            const float levelGap = 20.0f - 10.0f * p.sens;   // breaths sit this far below the phrase level
            const float tiltThr = -10.0f - 6.0f * p.sens;
            float maxScore = 0.0f;
            for (int i = 0; i < n; ++i)
            {
                const float x = R != nullptr ? 0.5f * (L[i] + R[i]) : L[i];
                const float fDb = powToDb (full.process (x * x));
                const float l = lowBp.process (x), h = hiLp.process (hiHp.process (x));
                const float loDb = powToDb (lo.process (l * l)), hiDb = powToDb (hi.process (h * h));
                const float z = zcr.process (((x >= 0.0f) != (prev >= 0.0f)) ? 1.0f : 0.0f);
                prev = x;
                const float ph = phrase.process (fDb);

                const float quiet = smoothstep (0.0f, 6.0f, (ph - levelGap) - fDb) * smoothstep (-75.0f, -65.0f, fDb);
                const float noisy = smoothstep (tiltThr, tiltThr + 8.0f, hiDb - loDb);
                const float unvoiced = smoothstep (0.04f, 0.10f, z);
                const float score = quiet * noisy * (0.4f + 0.6f * unvoiced);
                const float gdb = gs.process (score * p.reduceDb);
                const float g = dbToGain (-gdb);
                L[i] *= g; if (R != nullptr) R[i] *= g;
                maxScore = std::max (maxScore, gdb);
            }
            grDb.store (-maxScore, std::memory_order_relaxed);
        }

        std::atomic<float> grDb { 0.0f };

    private:
        double sr = 48000.0;
        Biquad lowBp, hiHp, hiLp;
        Envelope full, lo, hi, phrase, gs;
        OnePole zcr;
        float prev = 0.0f;
    };

    //==========================================================================
    /** Band split with 4th-order Butterworth filters. Used in parallel form (x - (1-g)·band), so the
        signal is untouched when no reduction is applied. Note: x - low(x) is NOT a clean high band
        (the low-pass phase lets the midrange leak through), so the high band has its own filters. */
    struct Split
    {
        Biquad a, b, c, d;
        void set (double sr, double f)
        {
            a.set (Biquad::LowPass, sr, f, butterQ (2, 0));  b.set (Biquad::LowPass, sr, f, butterQ (2, 1));
            c.set (Biquad::HighPass, sr, f, butterQ (2, 0)); d.set (Biquad::HighPass, sr, f, butterQ (2, 1));
        }
        void reset() { a.reset(); b.reset(); c.reset(); d.reset(); }
        inline float low (float x) noexcept  { return b.process (a.process (x)); }
        inline float high (float x) noexcept { return d.process (c.process (x)); }
    };

    struct PlosiveParams { float sens = 0.5f, freqHz = 150.0f, reduceDb = 12.0f; };

    /** Finds low-frequency bursts (p, b) and turns the lows down only while they last. */
    class DePlosive
    {
    public:
        void prepare (double rate)
        {
            sr = rate;
            mid.set (Biquad::BandPass, sr, 1000.0, 0.35);
            lowFast.set (sr, 1.0f, 40.0f); lowSlow.set (sr, 150.0f, 150.0f); midEnv.set (sr, 1.0f, 40.0f);
            hold.set (sr, 0.5f, 70.0f);
            reset();
        }
        void reset() { for (auto& s : split) s.reset(); mid.reset(); lowFast.reset(); lowSlow.reset(); midEnv.reset(); hold.reset(); lastF = -1.0f; }

        void process (float* L, float* R, int n, const PlosiveParams& p) noexcept
        {
            if (p.freqHz != lastF) { lastF = p.freqHz; for (auto& s : split) s.set (sr, p.freqHz); detSplit.set (sr, p.freqHz); }
            const float thr = 12.0f - 14.0f * p.sens;
            float maxG = 0.0f;
            for (int i = 0; i < n; ++i)
            {
                const float x = R != nullptr ? 0.5f * (L[i] + R[i]) : L[i];
                const float lx = detSplit.low (x);
                const float m = mid.process (x);
                const float lf = powToDb (lowFast.process (lx * lx)), ls = powToDb (lowSlow.process (lx * lx));
                const float md = powToDb (midEnv.process (m * m));
                const float score = smoothstep (thr, thr + 6.0f, lf - md) * smoothstep (3.0f, 9.0f, lf - ls) * smoothstep (-60.0f, -50.0f, lf);
                const float gdb = hold.process (score * p.reduceDb);
                const float g = dbToGain (-gdb);
                maxG = std::max (maxG, gdb);
                const float l0 = split[0].low (L[i]);
                L[i] = (L[i] - l0) + l0 * g;
                if (R != nullptr) { const float l1 = split[1].low (R[i]); R[i] = (R[i] - l1) + l1 * g; }
            }
            grDb.store (-maxG, std::memory_order_relaxed);
        }

        std::atomic<float> grDb { 0.0f };

    private:
        double sr = 48000.0;
        std::array<Split, 2> split; Split detSplit;
        Biquad mid;
        Envelope lowFast, lowSlow, midEnv, hold;
        float lastF = -1.0f;
    };

    //==========================================================================
    struct LevelParams { float targetDb = -18.0f, rangeDb = 6.0f, speedMs = 400.0f; };

    /** Vocal rider: rides the level towards a target before the compressors. */
    class LevelRider
    {
    public:
        void prepare (double rate) { sr = rate; reset(); }
        void reset() { rms.reset (1.0e-4f); gDb = 0.0f; }

        void process (float* L, float* R, int n, const LevelParams& p) noexcept
        {
            rms.set (sr, p.speedMs * 0.25f, p.speedMs * 0.5f);
            const float gc = msToCoeff (p.speedMs, sr);
            for (int i = 0; i < n; ++i)
            {
                const float x = R != nullptr ? 0.5f * (L[i] + R[i]) : L[i];
                const float lvl = powToDb (rms.process (x * x));
                if (lvl > -50.0f)
                {
                    const float want = std::clamp (p.targetDb - lvl, -p.rangeDb, p.rangeDb);
                    gDb += gc * (want - gDb);
                }
                const float g = dbToGain (gDb);
                L[i] *= g; if (R != nullptr) R[i] *= g;
            }
            grDb.store (gDb, std::memory_order_relaxed);
        }

        std::atomic<float> grDb { 0.0f };

    private:
        double sr = 48000.0;
        Envelope rms;
        float gDb = 0.0f;
    };

    //==========================================================================
    struct CompParams
    {
        int mode = 0;   // 0 Digital, 1 Vintage, 2 Opto, 3 FET
        float threshDb = -18.0f, ratio = 3.0f, attackMs = 5.0f, releaseMs = 100.0f, kneeDb = 6.0f,
              makeupDb = 0.0f, mix = 1.0f, scHpfHz = 80.0f;
        bool autoMakeup = true;
    };

    inline float staticGr (float inDb, float thr, float ratio, float knee) noexcept
    {
        const float over = inDb - thr;
        const float slope = 1.0f - 1.0f / std::max (1.0f, ratio);
        if (knee > 0.0f && std::abs (over) < knee * 0.5f)
        {
            const float k = over + knee * 0.5f;
            return slope * k * k / (2.0f * knee);
        }
        return over > 0.0f ? slope * over : 0.0f;
    }

    class Compressor
    {
    public:
        void prepare (double rate) { sr = rate; reset(); lastHp = -1.0f; }
        void reset() { for (auto& h : hp) h.reset(); rms.reset(); gr = 0.0f; makeS = 0.0f; satEnv = 0.0f; }

        void process (float* L, float* R, int n, const CompParams& p) noexcept
        {
            if (p.scHpfHz != lastHp) { lastHp = p.scHpfHz; for (auto& h : hp) h.set (Biquad::HighPass, sr, p.scHpfHz, 0.7071); }
            float att = p.attackMs, rel = p.releaseMs, knee = p.kneeDb, ratio = p.ratio;
            switch (p.mode)
            {
                case 1: knee = std::max (knee, 4.0f); break;                                         // Vintage VCA
                case 2: att = std::max (att, 10.0f); knee = std::max (knee, 12.0f); ratio = std::min (ratio, 10.0f); break; // Opto
                case 3: att *= 0.15f; rel *= 0.6f; break;                                            // FET
                default: break;
            }
            const float aC = msToCoeff (att, sr), rC = msToCoeff (rel, sr), rSlow = msToCoeff (rel * 6.0f, sr);
            rms.set (sr, 4.0f, 4.0f);
            const float autoMk = p.autoMakeup ? staticGr (-12.0f, p.threshDb, ratio, knee) * 0.75f : 0.0f;
            const float makeTarget = p.makeupDb + autoMk;
            const float mkC = msToCoeff (50.0f, sr);
            float maxGr = 0.0f;

            for (int i = 0; i < n; ++i)
            {
                const float sl = hp[0].process (L[i]);
                const float sp = R != nullptr ? std::max (sl * sl, [&] { const float s = hp[1].process (R[i]); return s * s; }()) : sl * sl;
                const float det = p.mode == 1 || p.mode == 2 ? rms.process (sp) * 2.0f : sp;
                const float inDb = powToDb (det);
                const float target = staticGr (inDb, p.threshDb, ratio, knee);

                float rc = rC;
                if (p.mode == 1) rc = msToCoeff (rel * (0.4f + 0.6f * std::exp (-gr / 6.0f)), sr);   // program dependent
                else if (p.mode == 2) rc = gr > 3.0f ? rC : rSlow;                                    // two-stage opto release
                gr += (target > gr ? aC : rc) * (target - gr);
                makeS += mkC * (makeTarget - makeS);
                const float g = dbToGain (makeS - gr);
                maxGr = std::max (maxGr, gr);

                auto shape = [&] (float x)
                {
                    if (p.mode == 3) { const float d = 1.0f + gr * 0.06f; return std::tanh (x * d) / d; }  // FET bite
                    if (p.mode == 1) { return x - 0.08f * x * x * x; }                                    // gentle VCA colour
                    return x;
                };
                const float wl = shape (L[i] * g);
                L[i] = L[i] + p.mix * (wl - L[i]);
                if (R != nullptr) { const float wr = shape (R[i] * g); R[i] = R[i] + p.mix * (wr - R[i]); }
            }
            grDb.store (-maxGr, std::memory_order_relaxed);
        }

        std::atomic<float> grDb { 0.0f };

    private:
        double sr = 48000.0;
        std::array<Biquad, 2> hp;
        Envelope rms;
        float gr = 0.0f, makeS = 0.0f, satEnv = 0.0f, lastHp = -1.0f;
    };

    //==========================================================================
    struct SerialParams { float amount = 0.5f, balance = 0.0f, color = 0.3f, mix = 1.0f, outputDb = 0.0f; };

    /** Three gentle compressors in series (opto leveler -> VCA body -> FET peak catcher) with
        thresholds that follow the vocal's own level, so 'Amount' means the same at any input level. */
    class SerialCompressor
    {
    public:
        void prepare (double rate)
        {
            sr = rate;
            ref.set (sr, 30.0f, 120.0f);
            det[0].set (sr, 30.0f, 60.0f); det[1].set (sr, 8.0f, 30.0f); det[2].set (sr, 3.0f, 3.0f);   // leveler sees phrases, body syllables
            primeSamples = (int) (0.3 * sr);
            reset();
        }
        void reset() { ref.reset(); for (auto& d : det) d.reset(); gr = {}; refDb = -20.0f; primed = 0; }

        void process (float* L, float* R, int n, const SerialParams& p) noexcept
        {
            const float b = std::clamp (p.balance, -1.0f, 1.0f);
            const float wA = 1.0f - 0.6f * b, wB = 1.0f, wC = 1.0f + 0.6f * b;
            // Thresholds relative to the vocal's own (singing) level: at 0 % nothing is touched; the
            // leveler and the body stage work on the louder-than-average parts, the peak stage only on
            // real peaks (a sung vocal has a crest factor of 12-18 dB).
            const float a = std::clamp (p.amount, 0.0f, 1.0f);
            const float thr[3]   = { 14.0f - 17.0f * a * wA, 16.0f - 14.0f * a * wB, 22.0f - 11.0f * a * wC };
            const float ratio[3] = { 2.0f, 3.0f, 8.0f };
            const float attC[3]  = { msToCoeff (15.0f, sr), msToCoeff (4.0f, sr), msToCoeff (0.3f, sr) };
            const float relFast[3] = { msToCoeff (80.0f, sr), msToCoeff (120.0f, sr), msToCoeff (50.0f, sr) };
            const float relSlowA = msToCoeff (900.0f, sr);
            const float drive = 1.0f + 2.5f * p.color;
            const float outG = dbToGain (p.outputDb);
            // fixed make-up: what the two RMS stages take from a phrase sung 3 dB above the vocal's own
            // level. A make-up that followed the reduction would turn it up in loud passages and down
            // in quiet ones – undoing the compression on the phrase scale.
            const float makeup = dbToGain (0.8f * (staticGr (3.0f, thr[0], ratio[0], 6.0f) + staticGr (3.0f, thr[1], ratio[1], 6.0f)));
            std::array<float, 3> maxGr {};
            // the song level settles quickly at the start (0.4 s), then follows ever slower (8 s), so
            // loud phrases are levelled against the song instead of against themselves
            const float tauMs = std::min (8000.0f, 400.0f + 1000.0f * (float) primed / (float) sr);
            const float refCoeffNow = msToCoeff (tauMs, sr);

            for (int i = 0; i < n; ++i)
            {
                const float dryL = L[i], dryR = R != nullptr ? R[i] : 0.0f;
                float xl = dryL, xr = dryR;
                const float pw = R != nullptr ? 0.5f * (xl * xl + xr * xr) : xl * xl;
                // the vocal's own level: a short power envelope, followed slowly in dB while singing
                // (pauses and breaths well below the current level are ignored)
                const float shortDb = powToDb (ref.process (pw) + 1.0e-12f);
                if (shortDb > -55.0f && (primed == 0 || shortDb > refDb - 15.0f))
                {
                    // first 0.3 s of singing: take the loudest level (an onset is quieter than the phrase)
                    if (primed == 0) refDb = shortDb;
                    else if (primed < primeSamples) refDb = std::max (refDb, shortDb);
                    else refDb += refCoeffNow * (shortDb - refDb);
                    ++primed;
                }

                float total = 0.0f;
                for (int s = 0; s < 3; ++s)
                {
                    const float sp = R != nullptr ? std::max (xl * xl, xr * xr) : xl * xl;
                    const float lv = powToDb (s == 2 ? sp : det[(size_t) s].process (sp) * (s == 0 ? 1.0f : 2.0f));
                    const float tgt = staticGr (lv, refDb + thr[s], ratio[s], 6.0f);
                    const float rc = s == 0 ? (gr[0] > 2.5f ? relFast[0] : relSlowA) : relFast[s];
                    gr[(size_t) s] += (tgt > gr[(size_t) s] ? attC[s] : rc) * (tgt - gr[(size_t) s]);
                    const float g = dbToGain (-gr[(size_t) s]);
                    xl *= g; xr *= g;
                    if (s == 1 && p.color > 0.0f)
                    {
                        xl = std::tanh (xl * drive) / drive + 0.02f * p.color * xl * xl;
                        xr = std::tanh (xr * drive) / drive + 0.02f * p.color * xr * xr;
                    }
                    total += gr[(size_t) s];
                    maxGr[(size_t) s] = std::max (maxGr[(size_t) s], gr[(size_t) s]);
                }
                juce::ignoreUnused (total);
                const float g = makeup * outG;
                L[i] = dryL + p.mix * (xl * g - dryL);
                if (R != nullptr) R[i] = dryR + p.mix * (xr * g - dryR);
            }
            for (int s = 0; s < 3; ++s) stageGr[(size_t) s].store (-maxGr[(size_t) s], std::memory_order_relaxed);
            grDb.store (-(maxGr[0] + maxGr[1] + maxGr[2]), std::memory_order_relaxed);
        }

        std::atomic<float> grDb { 0.0f };
        std::array<std::atomic<float>, 3> stageGr {};

    private:
        double sr = 48000.0;
        Envelope ref;
        std::array<Envelope, 3> det;
        std::array<float, 3> gr {};
        float refDb = -20.0f;
        int primed = 0, primeSamples = 14400;
    };

    //==========================================================================
    struct DeEssParams { int mode = 0; float freqHz = 6500.0f, amount = 0.5f, rangeDb = 10.0f; bool listen = false; };

    /** Relative de-esser: compares the sibilance band with the whole signal, so it works at any level. */
    class DeEsser
    {
    public:
        void prepare (double rate) { sr = rate; sib.set (sr, 0.5f, 40.0f); full.set (sr, 0.5f, 40.0f); reset(); }
        void reset() { for (auto& s : split) s.reset(); det.reset(); sib.reset(); full.reset(); g = 1.0f; lastF = -1.0f; }

        void process (float* L, float* R, int n, const DeEssParams& p) noexcept
        {
            if (p.freqHz != lastF) { lastF = p.freqHz; for (auto& s : split) s.set (sr, p.freqHz); det.set (sr, p.freqHz); }
            const float thrRel = -2.0f - 16.0f * p.amount;
            const float aC = msToCoeff (0.5f, sr), rC = msToCoeff (50.0f, sr);
            float maxGr = 0.0f;
            for (int i = 0; i < n; ++i)
            {
                const float x = R != nullptr ? 0.5f * (L[i] + R[i]) : L[i];
                const float hx = det.high (x);
                const float sDb = powToDb (sib.process (hx * hx)), fDb = powToDb (full.process (x * x));
                const float excess = fDb > -60.0f ? sDb - fDb - thrRel : -100.0f;
                const float grdb = std::clamp (excess * 1.2f, 0.0f, p.rangeDb);
                const float tgt = dbToGain (-grdb);
                g += (tgt < g ? aC : rC) * (tgt - g);
                maxGr = std::max (maxGr, -gainToDb (g));

                auto apply = [&] (float v, Split& s)
                {
                    const float hi = s.high (v);
                    if (p.listen) return hi;
                    return p.mode == 0 ? v - hi * (1.0f - g) : v * g;
                };
                L[i] = apply (L[i], split[0]);
                if (R != nullptr) R[i] = apply (R[i], split[1]);
            }
            grDb.store (-maxGr, std::memory_order_relaxed);
        }

        std::atomic<float> grDb { 0.0f };

    private:
        double sr = 48000.0;
        std::array<Split, 2> split; Split det;
        Envelope sib, full;
        float g = 1.0f, lastF = -1.0f;
    };

    //==========================================================================
    struct LimiterParams { bool on = true; float ceilingDb = -1.0f, releaseMs = 80.0f; };

    /** Look-ahead peak limiter (1.5 ms). The delay is always applied so the latency stays constant. */
    class Limiter
    {
    public:
        void prepare (double rate)
        {
            sr = rate;
            look = std::max (8, (int) std::lround (sr * 0.0015));
            for (auto& d : delay) d.prepare (look);
            need.assign ((size_t) look + 1, 1.0f);
            dqIdx.assign ((size_t) look + 2, 0);
            dqVal.assign ((size_t) look + 2, 1.0f);
            reset();
        }
        void reset()
        {
            for (auto& d : delay) d.clear();
            std::fill (need.begin(), need.end(), 1.0f);
            head = tail = 0; counter = 0; g = 1.0f;
        }
        int getLatency() const noexcept { return look; }

        void process (float* L, float* R, int n, const LimiterParams& p) noexcept
        {
            const float ceil = dbToGain (p.ceilingDb);
            const float aC = 1.0f - std::exp (-4.0f / (float) look);
            const float rC = msToCoeff (p.releaseMs, sr);
            float minG = 1.0f;
            const int cap = look + 2;
            for (int i = 0; i < n; ++i)
            {
                const float pk = std::max (std::abs (L[i]), R != nullptr ? std::abs (R[i]) : 0.0f);
                const float req = p.on && pk > ceil ? ceil / pk : 1.0f;

                // sliding minimum over the look-ahead window (monotonic deque)
                while (head != tail && dqVal[(size_t) ((tail - 1 + cap) % cap)] >= req) tail = (tail - 1 + cap) % cap;
                dqVal[(size_t) tail] = req; dqIdx[(size_t) tail] = counter; tail = (tail + 1) % cap;
                while (dqIdx[(size_t) head] <= counter - (look + 1)) head = (head + 1) % cap;
                const float tgt = dqVal[(size_t) head];
                ++counter;

                g += (tgt < g ? aC : rC) * (tgt - g);
                minG = std::min (minG, g);
                float yl = delay[0].process (L[i]) * g;
                float yr = R != nullptr ? delay[1].process (R[i]) * g : 0.0f;
                if (p.on) { yl = std::clamp (yl, -ceil, ceil); yr = std::clamp (yr, -ceil, ceil); }
                L[i] = yl; if (R != nullptr) R[i] = yr;
            }
            grDb.store (gainToDb (minG), std::memory_order_relaxed);
        }

        std::atomic<float> grDb { 0.0f };

    private:
        double sr = 48000.0;
        int look = 72;
        std::array<FixedDelay, 2> delay;
        std::vector<float> need, dqVal;
        std::vector<int64_t> dqIdx;
        int head = 0, tail = 0;
        int64_t counter = 0;
        float g = 1.0f;
    };
}
