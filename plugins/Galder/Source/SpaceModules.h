#pragma once

#include "DspBasics.h"
#include <sbaudio_common/sbaudio_common.h>

// Space modules: dimension (doubler/chorus/ensemble/Haas), delay and reverb (the shared Aura engine).
// Delay and reverb have a 'throw' input: an automatable switch that sends single words into the effect.
namespace galder
{
    //==========================================================================
    enum DimMode { DimDouble, DimChorus, DimEnsemble, DimHaas, numDimModes };
    struct DimParams { int mode = DimDouble; float amount = 0.3f, width = 0.8f, depth = 0.5f, rateHz = 0.6f, lowCutHz = 250.0f; };

    class Dimension
    {
    public:
        void prepare (double rate, int maxBlock)
        {
            sr = rate;
            line.setMaxSamples ((int) (sr * 0.06) + 8);
            for (int v = 0; v < 4; ++v) walk[(size_t) v].prepare (sr, 0.4f + 0.13f * (float) v, (uint32_t) (31 + v * 17));
            juce::ignoreUnused (maxBlock);
            lastCut = -1.0f;
            reset();
        }
        void reset() { line.clear(); for (auto& h : hp) h.reset(); phase = 0.0f; fade.prepare (sr, 20.0f); fade.v = 0.0f; }

        void process (float* L, float* R, int n, bool on, const DimParams& p) noexcept
        {
            if (fade.silent (on)) { for (int i = 0; i < n; ++i) line.push (R != nullptr ? 0.5f * (L[i] + R[i]) : L[i]); return; }
            if (p.lowCutHz != lastCut) { lastCut = p.lowCutHz; for (auto& h : hp) h.set (Biquad::HighPass, sr, p.lowCutHz, 0.7071); }
            for (auto& w : walk) w.setRate (sr, p.rateHz * (p.mode == DimDouble ? 0.5f : 1.0f));
            const float ms = (float) sr * 0.001f;
            const float inc = p.rateHz / (float) sr;
            for (int i = 0; i < n; ++i)
            {
                const float f = fade.next (on);
                const float x = R != nullptr ? 0.5f * (L[i] + R[i]) : L[i];
                line.push (x);
                float wl = 0.0f, wr = 0.0f;
                phase += inc; if (phase >= 1.0f) phase -= 1.0f;
                const float s1 = std::sin (2.0f * pi * phase), s2 = std::sin (2.0f * pi * phase + pi * 0.5f);
                switch (p.mode)
                {
                    case DimChorus:
                        wl = line.read ((12.0f + 2.5f * p.depth * s1) * ms);
                        wr = line.read ((15.0f + 2.5f * p.depth * s2) * ms);
                        break;
                    case DimEnsemble:
                    {
                        const float d[4] = { 10.0f, 15.0f, 20.0f, 25.0f };
                        const float pan[4] = { 0.0f, 1.0f, 0.25f, 0.75f };
                        for (int v = 0; v < 4; ++v)
                        {
                            const float y = line.read ((d[v] + 3.0f * p.depth * walk[(size_t) v].next()) * ms) * 0.6f;
                            wl += y * (1.0f - pan[v]); wr += y * pan[v];
                        }
                        break;
                    }
                    case DimHaas:
                        wl = 0.0f;
                        wr = line.read ((6.0f + 14.0f * p.depth) * ms);
                        break;
                    default: // double tracking: two slowly drifting copies
                        wl = line.read ((18.0f + 1.5f * p.depth * walk[0].next()) * ms);
                        wr = line.read ((27.0f + 1.5f * p.depth * walk[1].next()) * ms);
                        break;
                }
                wl = hp[0].process (wl); wr = hp[1].process (wr);
                // width of the wet signal (M/S)
                const float m = 0.5f * (wl + wr), s = 0.5f * (wl - wr) * (p.width * 2.0f);
                wl = m + s; wr = m - s;
                const float g = f * p.amount;
                if (R != nullptr) { L[i] += g * wl; R[i] += g * wr; }
                else L[i] += g * 0.7f * (wl + wr);   // mono track: the doubled/chorused voices, without the width
            }
        }

    private:
        double sr = 48000.0;
        DelayLine line;
        std::array<RandomWalk, 4> walk;
        std::array<Biquad, 2> hp;
        Fader fade;
        float phase = 0.0f, lastCut = -1.0f;
    };

    //==========================================================================
    enum DelayMode { DelDigital, DelTape, DelAnalog, DelLofi, numDelayModes };

    inline const std::array<float, 13>& noteBeats()
    {
        static const std::array<float, 13> b { 0.125f, 1.0f / 6.0f, 0.25f, 0.375f, 1.0f / 3.0f, 0.5f, 0.75f, 2.0f / 3.0f, 1.0f, 1.5f, 2.0f, 3.0f, 4.0f };
        return b;
    }
    inline const juce::StringArray& noteNames()
    {
        static const juce::StringArray s { "1/32", "1/16T", "1/16", "1/16.", "1/8T", "1/8", "1/8.", "1/4T", "1/4", "1/4.", "1/2", "1/2.", "1/1" };
        return s;
    }

    struct DelayParams
    {
        int mode = DelDigital; bool sync = true; int note = 5; float timeMs = 250.0f, feedback = 0.3f, mix = 0.15f;
        bool pingPong = true; float hpHz = 200.0f, lpHz = 6000.0f, duck = 0.5f, mod = 0.2f;
        bool throwOn = false, throwOnly = false;
    };

    class Delay
    {
    public:
        void prepare (double rate)
        {
            sr = rate;
            for (auto& l : line) l.setMaxSamples ((int) (sr * 2.6) + 8);
            duckEnv.set (sr, 5.0f, 250.0f);
            wow.prepare (sr, 0.8f, 7); flutter.prepare (sr, 6.0f, 9);
            reset();
        }
        void reset()
        {
            for (auto& l : line) l.clear();
            for (auto& f : hp) f.reset(); for (auto& f : lp) f.reset();
            fb = { 0.0f, 0.0f }; duckEnv.reset(); timeS = -1.0f; throwG = 0.0f; lastHp = lastLp = -1.0f; lastMode = -1;
            crush = { 0.0f, 0.0f }; crushCount = 0;
        }

        void process (float* L, float* R, int n, bool on, const DelayParams& p, double bpm) noexcept
        {
            if (! on && fb[0] == 0.0f && fb[1] == 0.0f && idle) return;
            float lpHz = p.lpHz;
            if (p.mode == DelAnalog) lpHz = std::min (lpHz, 4500.0f);
            if (p.mode == DelLofi)   lpHz = std::min (lpHz, 3500.0f);
            if (p.hpHz != lastHp || lpHz != lastLp || p.mode != lastMode)
            {
                lastHp = p.hpHz; lastLp = lpHz; lastMode = p.mode;
                for (auto& f : hp) f.set (Biquad::HighPass, sr, p.hpHz, 0.7071);
                for (auto& f : lp) f.set (Biquad::LowPass, sr, lpHz, 0.7071);
            }
            const float bpmF = (float) (bpm > 20.0 ? bpm : 120.0);
            const float tMs = p.sync ? 60000.0f / bpmF * noteBeats()[(size_t) std::clamp (p.note, 0, 12)] : p.timeMs;
            const float target = std::clamp (tMs * 0.001f * (float) sr, 16.0f, (float) sr * 2.5f);
            if (timeS < 0.0f) timeS = target;
            const float glide = msToCoeff (p.mode == DelTape ? 300.0f : 60.0f, sr);
            const float thC = msToCoeff (6.0f, sr);
            const float fbk = std::clamp (p.feedback, 0.0f, 0.97f);
            const bool stereo = R != nullptr;
            float energy = 0.0f;

            for (int i = 0; i < n; ++i)
            {
                const float inL = L[i], inR = stereo ? R[i] : inL;
                const float xm = 0.5f * (inL + inR);
                throwG += thC * ((p.throwOn ? 1.0f : 0.0f) - throwG);
                const float feed = on ? (p.throwOnly ? throwG : 1.0f + throwG) : 0.0f;
                timeS += glide * (target - timeS);

                float modS = 0.0f;
                if (p.mode == DelTape || p.mode == DelAnalog)
                    modS = p.mod * (float) sr * 0.001f * (1.2f * wow.next() + 0.25f * flutter.next());
                else modS = p.mod * (float) sr * 0.0003f * wow.next();

                const float dl = line[0].read (timeS + modS), dr = line[1].read (timeS + modS * 0.8f);
                auto colour = [&] (float v, int c)
                {
                    v = lp[(size_t) c].process (hp[(size_t) c].process (v));
                    switch (p.mode)
                    {
                        case DelTape:   return std::tanh (v * 1.3f) / 1.3f;
                        case DelAnalog: return std::tanh (v * 1.8f) / 1.8f;
                        case DelLofi:
                        {
                            if (crushCount == 0) crush[(size_t) c] = std::round (v * 64.0f) / 64.0f;
                            return crush[(size_t) c];
                        }
                        default: return v;
                    }
                };
                const float cl = colour (dl, 0), cr = colour (dr, 1);
                if (p.mode == DelLofi && ++crushCount >= 3) crushCount = 0;

                if (p.pingPong)
                {
                    line[0].push (xm * feed + fbk * cr);
                    line[1].push (fbk * cl);
                }
                else
                {
                    line[0].push (inL * feed + fbk * cl);
                    line[1].push (inR * feed + fbk * cr);
                }
                fb = { cl, cr };

                const float inDb = powToDb (duckEnv.process (xm * xm));
                const float duckG = 1.0f - p.duck * 0.85f * smoothstep (-45.0f, -20.0f, inDb);
                const float mix = p.throwOnly ? p.mix : std::max (p.mix, 0.35f * throwG);
                const float wl = cl * duckG * mix, wr = cr * duckG * mix;
                energy += std::abs (cl) + std::abs (cr);
                L[i] = inL + (stereo ? wl : 0.5f * (wl + wr));
                if (stereo) R[i] = inR + wr;
            }
            idle = energy < 1.0e-6f;
        }

    private:
        double sr = 48000.0;
        std::array<DelayLine, 2> line;
        std::array<Biquad, 2> hp, lp;
        std::array<float, 2> fb {}, crush {};
        int crushCount = 0;
        Envelope duckEnv;
        RandomWalk wow, flutter;
        float timeS = -1.0f, throwG = 0.0f, lastHp = -1.0f, lastLp = -1.0f;
        int lastMode = -1;
        bool idle = true;
    };

    //==========================================================================
    struct ReverbParams
    {
        int algo = aura::Plate; float preDelayMs = 30.0f, decayS = 1.6f, size = 0.5f, tone = 0.0f, lowCutHz = 200.0f,
              highCutHz = 12000.0f, width = 1.0f, duck = 0.3f, mix = 0.15f;
        bool throwOn = false, throwOnly = false;
    };

    class Reverb
    {
    public:
        void prepare (double rate, int maxBlock)
        {
            sr = rate;
            engine.prepare (sr);
            wet.setSize (2, maxBlock);
            reset();
        }
        void reset() { engine.reset(); throwG = 0.0f; fade.prepare (sr, 30.0f); fade.v = 0.0f; tailLeft = 0; }

        void process (float* L, float* R, int n, bool on, const ReverbParams& p) noexcept
        {
            if (! on && fade.v <= 0.0f && tailLeft <= 0) return;
            tailLeft = on ? (int) (sr * (p.decayS * 1.5 + 0.5)) : tailLeft - n;

            const bool stereo = R != nullptr;
            auto* wl = wet.getWritePointer (0);
            auto* wr = wet.getWritePointer (1);
            const float thC = msToCoeff (8.0f, sr);
            for (int i = 0; i < n; ++i)
            {
                throwG += thC * ((p.throwOn ? 1.0f : 0.0f) - throwG);
                const float feed = fade.next (on) * (p.throwOnly ? throwG : 1.0f + throwG);
                wl[i] = L[i] * feed;
                wr[i] = (stereo ? R[i] : L[i]) * feed;
            }
            aura::Settings s;
            s.algo = std::clamp (p.algo, 0, (int) aura::numAlgos - 1);
            s.preDelayMs = p.preDelayMs; s.decayS = p.decayS; s.size = p.size; s.tone = p.tone;
            s.lowCutHz = p.lowCutHz; s.highCutHz = p.highCutHz; s.width = p.width; s.duck = p.duck; s.mod = 0.3f;
            float* ch[2] = { wl, wr };
            engine.process (ch, 2, 2, n, s);

            const float mix = p.throwOnly ? p.mix : std::max (p.mix, 0.3f * throwG);
            for (int i = 0; i < n; ++i)
            {
                if (stereo) { L[i] += mix * wl[i]; R[i] += mix * wr[i]; }
                else L[i] += mix * 0.5f * (wl[i] + wr[i]);
            }
        }

    private:
        double sr = 48000.0;
        aura::Engine engine;
        juce::AudioBuffer<float> wet;
        Fader fade;
        float throwG = 0.0f;
        int tailLeft = 0;
    };
}
