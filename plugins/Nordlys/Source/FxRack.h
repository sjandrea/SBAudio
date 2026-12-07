#pragma once

#include <juce_dsp/juce_dsp.h>
#include <sbaudio_common/sbaudio_common.h>
#include "Params.h"

/*  FX rack: numFxSlots insert slots in series. Every slot can hold any effect type and has
    an on switch, a dry/wet mix and four generic parameters (0..1) whose meaning depends on the type.

    The generic parameters keep the parameter IDs stable no matter which effect is chosen
    (Logic automation stays valid), and fxText() / the mapping helpers below are the single place
    that defines what each knob means – used by the DSP, the host's value text and the GUI.

    NB: fxTypeNames is stored in projects – only append.
*/
namespace nordlys
{
    inline constexpr int numFxSlots = 4;

    enum FxType { fxOff = 0, fxDrive, fxCrush, fxFilter, fxPhaser, fxFlanger, fxChorus, fxTremolo,
                  fxEcho, fxReverb, fxComp, fxEq, fxWidth, numFxTypes };

    inline const juce::StringArray fxTypeNames { "Off", "Drive", "Bitcrusher", "Filter", "Phaser", "Flanger", "Chorus",
                                                 "Tremolo", "Echo", "Reverb", "Compressor", "EQ", "Stereo Width" };

    struct FxInfo
    {
        const char* label[4];   // knob captions (UTF-8), empty = unused
        float def[4];           // default values 0..100
        float mix;              // default mix 0..100
        const char* desc;       // one-line description (UTF-8)
    };

    inline const FxInfo& fxInfo (int type)
    {
        static const FxInfo info[numFxTypes] = {
            { { "", "", "", "" }, { 50, 50, 50, 50 }, 100, "Tom plass – velg en effekt." },
            { { "DRIVE", "TONE", "KARAKTER", "UT" }, { 40, 60, 30, 50 }, 100,
              "Metning: fra varm og myk (rør) til hard og skjev. Karakter gjør den asymmetrisk og røffere." },
            { { "BITS", "RATE", "GLATTING", "UT" }, { 45, 35, 20, 50 }, 100,
              "Lo-fi: færre bits og lavere samplingsfrekvens gir grums og digital aliasing." },
            { { "CUTOFF", "RESONANS", "LFO-FART", "LFO-DYBDE" }, { 60, 30, 30, 0 }, 100,
              "Low pass 24 dB med egen LFO som kan bevege filteret." },
            { { "FART", "DYBDE", "FEEDBACK", "FREKVENS" }, { 25, 60, 70, 45 }, 50,
              "Klassisk phaser – svevende hakk som vandrer opp og ned i frekvens." },
            { { "FART", "DYBDE", "FEEDBACK", "FORSINKELSE" }, { 20, 60, 75, 30 }, 50,
              "Flanger – jetfly-sveip. Feedback under 0 gir en hulere klang." },
            { { "FART", "DYBDE", "FORSINKELSE", "FEEDBACK" }, { 25, 45, 35, 50 }, 50,
              "Chorus – bredde og bevegelse, fra subtil dobling til tydelig vibrato." },
            { { "FART", "DYBDE", "FORM", "STEREO" }, { 45, 60, 0, 0 }, 100,
              "Tremolo og auto-pan. Form går fra myk sinus til hard hakking; Stereo gjør det til auto-pan." },
            { { "TID", "FEEDBACK", "TONE", "WOBBLE" }, { 70, 40, 50, 20 }, 30,
              "Tape-ekko synket til tempoet. Wobble gir båndets svaie, og høy feedback metter som et ekte båndekko." },
            { { "TYPE", "DECAY", "TONE", "PREDELAY" }, { 60, 40, 50, 10 }, 30,
              "Reverb (samme motor som Aura): Ambience, Room, Chamber, Hall, Plate og Vintage." },
            { { "TERSKEL", "RATIO", "ANGREP", "GAIN" }, { 50, 40, 30, 20 }, 100,
              "Kompressor – jevner ut nivået og gir trøkk. Lav mix gir parallellkompresjon." },
            { { "BASS", "MELLOM", "FREKVENS", "DISKANT" }, { 50, 50, 50, 50 }, 100,
              "Tre-bånds EQ: bass-shelf (120 Hz), mellomtone med valgbar frekvens og diskant-shelf (6 kHz)." },
            { { "BREDDE", "MONO BASS", "", "" }, { 75, 0, 50, 50 }, 100,
              "Stereobredde (M/S). Mono bass holder bassen i midten når bredden økes." },
        };
        return info[juce::jlimit (0, numFxTypes - 1, type)];
    }

    //==========================================================================
    // Mapping from the generic 0..1 knob values to real units (shared by DSP, host text and GUI).
    namespace fxmap
    {
        inline float expMap (float v, float lo, float hi) { return lo * std::pow (hi / lo, juce::jlimit (0.0f, 1.0f, v)); }
        inline float bip (float v) { return juce::jlimit (0.0f, 1.0f, v) * 2.0f - 1.0f; }

        inline float driveDb (float v)    { return v * 36.0f; }
        inline float driveToneHz (float v){ return expMap (v, 1000.0f, 18000.0f); }
        inline float outDb (float v)      { return bip (v) * 12.0f; }
        inline float crushBits (float v)  { return 16.0f - 14.0f * v; }
        inline float crushFactor (float v){ return expMap (v, 1.0f, 48.0f); }
        inline float smoothHz (float v)   { return expMap (1.0f - v, 1000.0f, 20000.0f); }
        inline float cutoffHz (float v)   { return expMap (v, 20.0f, 20000.0f); }
        inline float lfoHz (float v)      { return expMap (v, 0.05f, 10.0f); }
        inline float phaserHz (float v)   { return expMap (v, 0.02f, 10.0f); }
        inline float phaserCentre (float v){ return expMap (v, 150.0f, 4500.0f); }
        inline float fb (float v)         { return bip (v) * 0.95f; }
        inline float flangerMs (float v)  { return expMap (v, 0.3f, 9.0f); }
        inline float chorusHz (float v)   { return expMap (v, 0.05f, 5.0f); }
        inline float chorusMs (float v)   { return expMap (v, 3.0f, 30.0f); }
        inline float tremHz (float v)     { return expMap (v, 0.1f, 20.0f); }
        inline int   echoStep (float v)   { return juce::jlimit (0, delayTimeNames.size() - 1, juce::roundToInt (v * (float) (delayTimeNames.size() - 1))); }
        inline float echoToneHz (float v) { return expMap (v, 500.0f, 16000.0f); }
        inline int   revType (float v)    { return juce::jlimit (0, reverbTypeNames.size() - 1, juce::roundToInt (v * (float) (reverbTypeNames.size() - 1))); }
        inline float revDecay (float v)   { return expMap (v, 0.3f, 20.0f); }
        inline float compThresh (float v) { return -48.0f * (1.0f - v); }
        inline float compRatio (float v)  { return 1.0f + 19.0f * v * v; }
        inline float compAttMs (float v)  { return expMap (v, 0.1f, 100.0f); }
        inline float eqDb (float v)       { return bip (v) * 15.0f; }
        inline float eqMidHz (float v)    { return expMap (v, 150.0f, 6000.0f); }
        inline float widthAmt (float v)   { return v * 2.0f; }
        inline float monoBassHz (float v) { return v * 400.0f; }
    }

    /** Display text for knob k (0..3) of an effect type, value v in 0..1. */
    inline juce::String fxText (int type, int k, float v)
    {
        using namespace fxmap;
        using juce::String;
        auto hz = [] (float f) { return f < 100.0f ? String (f, f < 10.0f ? 2 : 1) + " Hz"
                                       : f < 1000.0f ? String (juce::roundToInt (f)) + " Hz" : String (f / 1000.0f, 1) + " kHz"; };
        auto db = [] (float d) { return (d > 0.05f ? "+" : "") + String (d, 1) + " dB"; };
        auto pct = [] (float x) { return String (juce::roundToInt (x * 100.0f)) + " %"; };
        auto bpct = [] (float x) { const int i = juce::roundToInt (x * 100.0f); return (i > 0 ? "+" : "") + String (i) + " %"; };
        auto ms = [] (float m) { return m < 10.0f ? String (m, 1) + " ms" : String (juce::roundToInt (m)) + " ms"; };

        switch (type)
        {
            case fxDrive:   return k == 0 ? "+" + String (driveDb (v), 1) + " dB" : k == 1 ? hz (driveToneHz (v)) : k == 2 ? pct (v) : db (outDb (v));
            case fxCrush:   return k == 0 ? String (crushBits (v), 1) + " bit" : k == 1 ? hz (48000.0f / crushFactor (v))
                                 : k == 2 ? hz (smoothHz (v)) : db (outDb (v));
            case fxFilter:  return k == 0 ? hz (cutoffHz (v)) : k == 1 ? pct (v) : k == 2 ? hz (lfoHz (v)) : pct (v);
            case fxPhaser:  return k == 0 ? hz (phaserHz (v)) : k == 1 ? pct (v) : k == 2 ? bpct (fb (v)) : hz (phaserCentre (v));
            case fxFlanger: return k == 0 ? hz (phaserHz (v)) : k == 1 ? pct (v) : k == 2 ? bpct (fb (v)) : ms (flangerMs (v));
            case fxChorus:  return k == 0 ? hz (chorusHz (v)) : k == 1 ? pct (v) : k == 2 ? ms (chorusMs (v)) : bpct (fb (v));
            case fxTremolo: return k == 0 ? hz (tremHz (v)) : k == 1 ? pct (v) : k == 2 ? (v < 0.02f ? String ("Sinus") : pct (v))
                                 : (v < 0.02f ? String ("Mono") : String (juce::roundToInt (v * 180.0f)) + juce::String (juce::CharPointer_UTF8 ("°")));
            case fxEcho:    return k == 0 ? delayTimeNames[echoStep (v)] : k == 1 ? pct (v) : k == 2 ? hz (echoToneHz (v)) : pct (v);
            case fxReverb:  return k == 0 ? reverbTypeNames[revType (v)] : k == 1 ? String (revDecay (v), 1) + " s"
                                 : k == 2 ? bpct (bip (v)) : ms (v * 200.0f);
            case fxComp:    return k == 0 ? String (compThresh (v), 1) + " dB" : k == 1 ? String (compRatio (v), 1) + ":1"
                                 : k == 2 ? ms (compAttMs (v)) : "+" + String (v * 24.0f, 1) + " dB";
            case fxEq:      return k == 2 ? hz (eqMidHz (v)) : db (eqDb (v));
            case fxWidth:   return k == 0 ? pct (widthAmt (v)) : k == 1 ? (v < 0.01f ? String ("Av") : hz (monoBassHz (v))) : String();
            default:        return pct (v);
        }
    }

    struct FxSlotSettings
    {
        int type = fxOff;
        bool on = true;
        float mix = 1.0f;
        float p[4] { 0.5f, 0.5f, 0.5f, 0.5f };
    };

    //==========================================================================
    namespace fxdsp
    {
        inline float onePoleCoef (float hz, double fs)
        {
            return 1.0f - std::exp (-juce::MathConstants<float>::twoPi * juce::jlimit (5.0f, 0.49f * (float) fs, hz) / (float) fs);
        }

        /** Topology-preserving state variable filter (low pass output). */
        struct Svf
        {
            float ic1 = 0.0f, ic2 = 0.0f;
            void reset() { ic1 = ic2 = 0.0f; }
            float lp (float x, float g, float k)
            {
                const float a1 = 1.0f / (1.0f + g * (g + k));
                const float v1 = a1 * (ic1 + g * (x - ic2));
                const float v2 = ic2 + g * v1;
                ic1 = 2.0f * v1 - ic1;
                ic2 = 2.0f * v2 - ic2;
                return v2;
            }
        };

        /** Circular delay line with fractional (linear) read. */
        struct Line
        {
            std::vector<float> buf;
            int mask = 0, w = 0;
            void prepare (int minSize) { int n = 1; while (n < minSize) n <<= 1; buf.assign ((size_t) n, 0.0f); mask = n - 1; w = 0; }
            void clear() { std::fill (buf.begin(), buf.end(), 0.0f); }
            void push (float x) { buf[(size_t) w] = x; w = (w + 1) & mask; }
            float read (float delay) const   // delay in samples (>= 1)
            {
                const float rp = (float) w - delay;
                const int i0 = (int) std::floor (rp);
                const float fr = rp - (float) i0;
                const float a = buf[(size_t) (i0 & mask)], b = buf[(size_t) ((i0 + 1) & mask)];
                return a + fr * (b - a);
            }
        };
    }

    //==========================================================================
    class FxSlot
    {
    public:
        void prepare (double sampleRate, int maxBlock)
        {
            fs = sampleRate;
            maxN = std::max (64, maxBlock);
            dryL.assign ((size_t) maxN, 0.0f);
            dryR.assign ((size_t) maxN, 0.0f);

            oversampler = std::make_unique<juce::dsp::Oversampling<float>> (2, 1, juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, false);
            oversampler->initProcessing ((size_t) maxN);

            const juce::dsp::ProcessSpec spec { fs, (juce::uint32) maxN, 2 };
            phaser.prepare (spec);
            chorus.prepare (spec);
            for (auto& f : eq)
            {
                // give every filter a biquad now, so changing the EQ never allocates on the audio thread
                *f.coefficients = juce::dsp::IIR::ArrayCoefficients<float>::makePeakFilter (fs, 1000.0, 0.7f, 1.0f);
                f.prepare ({ fs, (juce::uint32) maxN, 1 });
            }
            reverb.prepare (fs);
            for (auto& l : flangeLine) l.prepare ((int) (fs * 0.025) + 8);
            for (auto& l : echoLine) l.prepare ((int) (fs * 4.5) + 8);
            reset();
        }

        void reset()
        {
            oversampler->reset();
            phaser.reset();
            chorus.reset();
            for (auto& f : eq) f.reset();
            reverb.reset();
            for (auto& l : flangeLine) l.clear();
            for (auto& l : echoLine) l.clear();
            for (auto& s : svf) s.reset();
            for (auto& v : lpState) v = 0.0f;
            for (auto& v : dc) v = 0.0f;
            for (auto& v : hold) v = 0.0f;
            holdPhase = 1.0f;
            lfoPhase = 0.0f;
            echoTime = -1.0f;
            compEnv = 0.0f;
            sideLp = 0.0f;
            wowPhase = 0.0f;
            drift = driftTarget = 0.0f;
            eqCache[0] = -1000.0f;
            mixSm = -1.0f;
        }

        void process (float* l, float* r, int n, const FxSlotSettings& st, double bpm)
        {
            const int type = st.on ? st.type : fxOff;
            if (type != lastType)
            {
                reset();
                lastType = type;
            }
            if (type == fxOff || n <= 0) { mixSm = -1.0f; return; }

            std::copy (l, l + n, dryL.data());
            std::copy (r, r + n, dryR.data());

            const float* p = st.p;
            switch (type)
            {
                case fxDrive:   drive (l, r, n, p); break;
                case fxCrush:   crush (l, r, n, p); break;
                case fxFilter:  filter (l, r, n, p); break;
                case fxPhaser:  doPhaser (l, r, n, p); break;
                case fxFlanger: flanger (l, r, n, p); break;
                case fxChorus:  doChorus (l, r, n, p); break;
                case fxTremolo: tremolo (l, r, n, p); break;
                case fxEcho:    echo (l, r, n, p, bpm); break;
                case fxReverb:  doReverb (l, r, n, p); break;
                case fxComp:    comp (l, r, n, p); break;
                case fxEq:      doEq (l, r, n, p); break;
                case fxWidth:   width (l, r, n, p); break;
                default: break;
            }

            // dry/wet with a per-sample ramp so moving the mix knob does not click
            const float target = juce::jlimit (0.0f, 1.0f, st.mix);
            if (mixSm < 0.0f) mixSm = target;
            const float step = (target - mixSm) / (float) n;
            for (int i = 0; i < n; ++i)
            {
                mixSm += step;
                l[i] = dryL[(size_t) i] + mixSm * (l[i] - dryL[(size_t) i]);
                r[i] = dryR[(size_t) i] + mixSm * (r[i] - dryR[(size_t) i]);
            }
        }

        bool hasTail() const { return lastType == fxEcho || lastType == fxReverb; }

    private:
        //----------------------------------------------------------------------
        void drive (float* l, float* r, int n, const float* p)
        {
            using namespace fxmap;
            const float g = juce::Decibels::decibelsToGain (driveDb (p[0]));
            const float character = p[2];
            const float bias = 0.35f * character;
            const float biasOut = std::tanh (bias);
            const float hard = character * character;
            const float comp = 1.0f / std::sqrt (g);
            const float outG = juce::Decibels::decibelsToGain (outDb (p[3]));

            float* chans[] = { l, r };
            juce::dsp::AudioBlock<float> block (chans, 2, (size_t) n);
            auto up = oversampler->processSamplesUp (block);
            const int un = (int) up.getNumSamples();
            for (int c = 0; c < 2; ++c)
            {
                float* x = up.getChannelPointer ((size_t) c);
                for (int i = 0; i < un; ++i)
                {
                    const float in = x[i] * g;
                    const float soft = std::tanh (in + bias) - biasOut;
                    const float clip = juce::jlimit (-1.0f, 1.0f, in + bias) - juce::jlimit (-1.0f, 1.0f, bias);
                    x[i] = soft + hard * 0.5f * (clip - soft);
                }
            }
            oversampler->processSamplesDown (block);

            const float a = fxdsp::onePoleCoef (driveToneHz (p[1]), fs);
            const float dcA = fxdsp::onePoleCoef (12.0f, fs);
            for (int c = 0; c < 2; ++c)
            {
                float* x = chans[c];
                for (int i = 0; i < n; ++i)
                {
                    dc[c] += dcA * (x[i] - dc[c]);                     // DC blocker (the asymmetry adds an offset)
                    float y = x[i] - dc[c];
                    lpState[c] += a * (y - lpState[c]);
                    lpState[c + 2] += a * (lpState[c] - lpState[c + 2]); // 12 dB tone filter
                    x[i] = lpState[c + 2] * comp * outG;
                }
            }
        }

        void crush (float* l, float* r, int n, const float* p)
        {
            using namespace fxmap;
            const float levels = std::pow (2.0f, crushBits (p[0]) - 1.0f);
            const float inc = 1.0f / crushFactor (p[1]);
            const float a = fxdsp::onePoleCoef (smoothHz (p[2]), fs);
            const float outG = juce::Decibels::decibelsToGain (outDb (p[3]));
            for (int i = 0; i < n; ++i)
            {
                holdPhase += inc;
                if (holdPhase >= 1.0f)
                {
                    holdPhase -= 1.0f;
                    hold[0] = std::round (l[i] * levels) / levels;
                    hold[1] = std::round (r[i] * levels) / levels;
                }
                lpState[0] += a * (hold[0] - lpState[0]);
                lpState[1] += a * (hold[1] - lpState[1]);
                lpState[2] += a * (lpState[0] - lpState[2]);
                lpState[3] += a * (lpState[1] - lpState[3]);
                l[i] = lpState[2] * outG;
                r[i] = lpState[3] * outG;
            }
        }

        void filter (float* l, float* r, int n, const float* p)
        {
            using namespace fxmap;
            const float base = cutoffHz (p[0]);
            const float k = 2.0f - 1.9f * p[1];   // damping: high resonance near self-oscillation
            const float inc = lfoHz (p[2]) / (float) fs;
            const float depthOct = p[3] * 4.0f;
            for (int i = 0; i < n; i += 16)
            {
                const int m = std::min (16, n - i);
                const float lfo = std::sin (juce::MathConstants<float>::twoPi * lfoPhase);
                lfoPhase += inc * (float) m;
                lfoPhase -= std::floor (lfoPhase);
                const float fc = juce::jlimit (20.0f, 0.45f * (float) fs, base * std::exp2 (depthOct * lfo));
                const float g = std::tan (juce::MathConstants<float>::pi * fc / (float) fs);
                for (int j = i; j < i + m; ++j)
                {
                    l[j] = svf[1].lp (svf[0].lp (l[j], g, k), g, 1.41f);
                    r[j] = svf[3].lp (svf[2].lp (r[j], g, k), g, 1.41f);
                }
            }
        }

        void doPhaser (float* l, float* r, int n, const float* p)
        {
            using namespace fxmap;
            phaser.setRate (phaserHz (p[0]));
            phaser.setDepth (p[1]);
            phaser.setFeedback (fb (p[2]));
            phaser.setCentreFrequency (phaserCentre (p[3]));
            phaser.setMix (1.0f);
            float* chans[] = { l, r };
            juce::dsp::AudioBlock<float> block (chans, 2, (size_t) n);
            phaser.process (juce::dsp::ProcessContextReplacing<float> (block));
        }

        void flanger (float* l, float* r, int n, const float* p)
        {
            using namespace fxmap;
            const float inc = phaserHz (p[0]) / (float) fs;
            const float depth = p[1] * 0.9f;
            const float feedback = fb (p[2]);
            const float base = flangerMs (p[3]) * 0.001f * (float) fs;
            float* x[] = { l, r };
            for (int i = 0; i < n; ++i)
            {
                lfoPhase += inc;
                lfoPhase -= std::floor (lfoPhase);
                for (int c = 0; c < 2; ++c)
                {
                    float ph = lfoPhase + (c == 0 ? 0.0f : 0.25f);
                    ph -= std::floor (ph);
                    const float tri = 1.0f - 4.0f * std::abs (ph - 0.5f);   // -1..1
                    const float d = std::max (1.0f, base * (1.0f + depth * tri));
                    const float wet = flangeLine[c].read (d);
                    flangeLine[c].push (std::tanh (x[c][i] + feedback * wet));
                    x[c][i] = wet;
                }
            }
        }

        void doChorus (float* l, float* r, int n, const float* p)
        {
            using namespace fxmap;
            chorus.setRate (chorusHz (p[0]));
            chorus.setDepth (p[1]);
            chorus.setCentreDelay (chorusMs (p[2]));
            chorus.setFeedback (fb (p[3]));
            chorus.setMix (1.0f);
            float* chans[] = { l, r };
            juce::dsp::AudioBlock<float> block (chans, 2, (size_t) n);
            chorus.process (juce::dsp::ProcessContextReplacing<float> (block));
        }

        void tremolo (float* l, float* r, int n, const float* p)
        {
            using namespace fxmap;
            const float inc = tremHz (p[0]) / (float) fs;
            const float depth = p[1];
            const float sharp = 1.0f + 24.0f * p[2] * p[2];
            const float norm = 1.0f / std::tanh (sharp);
            const float offset = 0.5f * p[3];
            auto shape = [&] (float ph)
            {
                const float s = std::sin (juce::MathConstants<float>::twoPi * ph);
                return 0.5f + 0.5f * std::tanh (sharp * s) * norm;   // 0..1
            };
            for (int i = 0; i < n; ++i)
            {
                lfoPhase += inc;
                lfoPhase -= std::floor (lfoPhase);
                float phR = lfoPhase + offset;
                phR -= std::floor (phR);
                l[i] *= 1.0f - depth * shape (lfoPhase);
                r[i] *= 1.0f - depth * shape (phR);
            }
        }

        void echo (float* l, float* r, int n, const float* p, double bpm)
        {
            using namespace fxmap;
            const double beats = delayTimeBeats[echoStep (p[0])];
            const float target = juce::jlimit (16.0f, (float) echoLine[0].mask - 64.0f, (float) (beats * 60.0 / juce::jmax (20.0, bpm) * fs));
            if (echoTime < 0.0f) echoTime = target;
            const float feedback = std::min (1.0f, p[1]) * 1.02f;
            const float a = fxdsp::onePoleCoef (echoToneHz (p[2]), fs);
            const float hpA = fxdsp::onePoleCoef (80.0f, fs);
            const float wobble = p[3];
            const float wowInc = 0.7f / (float) fs;
            for (int i = 0; i < n; ++i)
            {
                echoTime += (target - echoTime) * 0.0003f;   // tape-like glide when the time changes
                wowPhase += wowInc;
                wowPhase -= std::floor (wowPhase);
                if ((i & 255) == 0) driftTarget = rng.nextFloat() * 2.0f - 1.0f;
                drift += (driftTarget - drift) * 0.0005f;
                const float mod = wobble * (float) fs * 0.003f * (0.7f * std::sin (juce::MathConstants<float>::twoPi * wowPhase) + 0.3f * drift);
                const float d = std::max (2.0f, echoTime + mod);
                float wet[2] = { echoLine[0].read (d), echoLine[1].read (d) };
                const float in[2] = { l[i], r[i] };
                for (int c = 0; c < 2; ++c)
                {
                    lpState[c] += a * (wet[c] - lpState[c]);              // tape gets darker every repeat
                    dc[c] += hpA * (lpState[c] - dc[c]);                  // and loses low end
                    const float fbSig = lpState[c] - dc[c];
                    echoLine[c].push (std::tanh (in[c] + feedback * fbSig));   // saturating loop: never runs away
                }
                l[i] = wet[0];
                r[i] = wet[1];
            }
        }

        void doReverb (float* l, float* r, int n, const float* p)
        {
            using namespace fxmap;
            aura::Settings rs;
            rs.algo = revType (p[0]);
            rs.decayS = revDecay (p[1]);
            rs.size = juce::jlimit (0.3f, 1.0f, 0.35f + rs.decayS / 12.0f);
            rs.tone = bip (p[2]);
            rs.preDelayMs = p[3] * 200.0f;
            rs.lowCutHz = 120.0f;
            rs.mod = 0.5f;
            float* chans[] = { l, r };
            reverb.process (chans, 2, 2, n, rs);
        }

        void comp (float* l, float* r, int n, const float* p)
        {
            using namespace fxmap;
            const float thr = compThresh (p[0]);
            const float ratio = compRatio (p[1]);
            const float attMs = compAttMs (p[2]);
            const float att = std::exp (-1.0f / (attMs * 0.001f * (float) fs));
            const float rel = std::exp (-1.0f / ((attMs * 8.0f + 60.0f) * 0.001f * (float) fs));
            const float makeup = juce::Decibels::decibelsToGain (p[3] * 24.0f);
            constexpr float knee = 6.0f;
            for (int i = 0; i < n; ++i)
            {
                const float x = std::max (std::abs (l[i]), std::abs (r[i]));
                const float c = x > compEnv ? att : rel;
                compEnv = x + c * (compEnv - x);
                const float lvl = juce::Decibels::gainToDecibels (compEnv, -120.0f);
                const float over = lvl - thr;
                float red = 0.0f;
                if (over > knee * 0.5f)       red = over * (1.0f - 1.0f / ratio);
                else if (over > -knee * 0.5f) red = (1.0f - 1.0f / ratio) * (over + knee * 0.5f) * (over + knee * 0.5f) / (2.0f * knee);
                const float g = juce::Decibels::decibelsToGain (-red) * makeup;
                l[i] *= g;
                r[i] *= g;
            }
        }

        void doEq (float* l, float* r, int n, const float* p)
        {
            using namespace fxmap;
            using AC = juce::dsp::IIR::ArrayCoefficients<float>;
            if (std::abs (p[0] - eqCache[0]) + std::abs (p[1] - eqCache[1]) + std::abs (p[2] - eqCache[2]) + std::abs (p[3] - eqCache[3]) > 1.0e-5f)
            {
                for (int k = 0; k < 4; ++k) eqCache[k] = p[k];
                const auto lo = AC::makeLowShelf (fs, 120.0, 0.7f, juce::Decibels::decibelsToGain (eqDb (p[0])));
                const auto mid = AC::makePeakFilter (fs, eqMidHz (p[2]), 0.9f, juce::Decibels::decibelsToGain (eqDb (p[1])));
                const auto hi = AC::makeHighShelf (fs, 6000.0, 0.7f, juce::Decibels::decibelsToGain (eqDb (p[3])));
                for (int c = 0; c < 2; ++c)
                {
                    *eq[(size_t) (c * 3 + 0)].coefficients = lo;
                    *eq[(size_t) (c * 3 + 1)].coefficients = mid;
                    *eq[(size_t) (c * 3 + 2)].coefficients = hi;
                }
            }
            float* x[] = { l, r };
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < n; ++i)
                {
                    float y = x[c][i];
                    for (int b = 0; b < 3; ++b)
                        y = eq[(size_t) (c * 3 + b)].processSample (y);
                    x[c][i] = y;
                }
        }

        void width (float* l, float* r, int n, const float* p)
        {
            using namespace fxmap;
            const float w = widthAmt (p[0]);
            const float monoHz = monoBassHz (p[1]);
            const float a = fxdsp::onePoleCoef (std::max (20.0f, monoHz), fs);
            for (int i = 0; i < n; ++i)
            {
                const float m = 0.5f * (l[i] + r[i]);
                float s = 0.5f * (l[i] - r[i]);
                if (monoHz > 1.0f)
                {
                    sideLp += a * (s - sideLp);
                    s -= sideLp;                // high-passed side: no stereo below the cutoff
                }
                s *= w;
                l[i] = m + s;
                r[i] = m - s;
            }
        }

        //----------------------------------------------------------------------
        double fs = 44100.0;
        int maxN = 512, lastType = fxOff;
        std::vector<float> dryL, dryR;
        float mixSm = -1.0f;

        std::unique_ptr<juce::dsp::Oversampling<float>> oversampler;
        juce::dsp::Phaser<float> phaser;
        juce::dsp::Chorus<float> chorus;
        std::array<juce::dsp::IIR::Filter<float>, 6> eq;
        float eqCache[4] { -1000.0f, 0, 0, 0 };
        aura::Engine reverb;
        fxdsp::Line flangeLine[2], echoLine[2];
        fxdsp::Svf svf[4];
        float lpState[4] {}, dc[2] {}, hold[2] {};
        float holdPhase = 1.0f, lfoPhase = 0.0f, echoTime = -1.0f, compEnv = 0.0f, sideLp = 0.0f;
        float wowPhase = 0.0f, drift = 0.0f, driftTarget = 0.0f;
        juce::Random rng { 4711 };
    };

    //==========================================================================
    class FxRack
    {
    public:
        void prepare (double fs, int maxBlock) { for (auto& s : slots) s.prepare (fs, maxBlock); }
        void reset() { for (auto& s : slots) s.reset(); }

        /** n must not exceed the maxBlock given to prepare(). */
        void process (float* l, float* r, int n, const std::array<FxSlotSettings, numFxSlots>& st, double bpm)
        {
            for (int i = 0; i < numFxSlots; ++i)
                slots[(size_t) i].process (l, r, n, st[(size_t) i], bpm);
        }

    private:
        std::array<FxSlot, numFxSlots> slots;
    };
}
