// Galder tests: pitch detection/correction/harmony accuracy, dynamics behaviour, the vocal assistant
// on synthetic vocals, processor robustness (rates, block sizes, layouts, presets, state, latency)
// and the editor. Built and run by scripts/build.sh; any failed check fails the build.
//
//   GalderTests                         all tests
//   GalderTests pitch                   only sections whose name contains "pitch"
//   GalderTests --screenshot out.png    render the editor (docs/screenshot.png)

#include "PluginProcessor.h"
#include "PluginEditor.h"

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter();

using namespace galder;

namespace
{
    int failures = 0, checks = 0;
    juce::String filter;

    bool infoOnly = false;   // report without judging (e.g. pitch checks on a wet, processed vocal)

    void check (bool ok, const char* what, const juce::String& detail)
    {
        if (infoOnly) { printf ("  [info] %s  (%s)\n", what, detail.toRawUTF8()); return; }
        ++checks;
        if (! ok) ++failures;
        printf ("  [%s] %s  (%s)\n", ok ? " OK " : "FEIL", what, detail.toRawUTF8());
    }

    bool section (const char* name)
    {
        if (filter.isNotEmpty() && ! juce::String (name).containsIgnoreCase (filter)) return false;
        printf ("\n== %s\n", name);
        return true;
    }

    constexpr double SR = 48000.0;

    /** Voice-like tone: harmonics with a vowel-ish formant envelope, optional vibrato. */
    struct Voice
    {
        double phase = 0.0;
        float next (float hz, double sr, float vibCents = 0.0f, float vibRate = 5.5f, double t = 0.0)
        {
            const double f = hz * std::pow (2.0, vibCents * std::sin (2.0 * juce::MathConstants<double>::pi * vibRate * t) / 1200.0);
            phase += f / sr;
            if (phase > 1.0e6) phase -= 1.0e6;
            float s = 0.0f;
            for (int k = 1; k * f < std::min (8000.0, sr * 0.45); ++k)
            {
                const double fk = k * f;
                const double formant = 1.0 / (1.0 + std::pow ((fk - 700.0) / 400.0, 2.0)) + 0.6 / (1.0 + std::pow ((fk - 1200.0) / 300.0, 2.0))
                                     + 0.25 / (1.0 + std::pow ((fk - 2600.0) / 500.0, 2.0)) + 0.05;
                s += (float) (std::sin (2.0 * juce::MathConstants<double>::pi * phase * k) * formant / std::sqrt ((double) k));
            }
            return s * 0.25f;
        }
    };

    /** Median detected frequency of a signal (after 'skip' samples). */
    float detect (const std::vector<float>& x, double sr, int skip = 0)
    {
        PitchTracker t; t.prepare (sr);
        std::vector<float> f;
        for (size_t i = 0; i < x.size(); ++i)
            if (t.push (x[i]) && (int) i > skip && t.latest().voiced) f.push_back (t.latest().hz);
        if (f.empty()) return 0.0f;
        std::sort (f.begin(), f.end());
        return f[f.size() / 2];
    }

    /** Calls f (pointer, length, blockStart) over x in blocks of at most 'block' samples. */
    template <typename F> void blocks (std::vector<float>& x, int block, F&& f)
    {
        for (size_t pos = 0; pos < x.size(); pos += (size_t) block)
            f (x.data() + pos, (int) std::min<size_t> ((size_t) block, x.size() - pos), pos);
    }

    float centsOff (float a, float b) { return a > 0 && b > 0 ? 1200.0f * std::log2 (a / b) : 9999.0f; }

    std::unique_ptr<GalderProcessor> makeProc (double sr, int block, int channels = 2)
    {
        auto p = std::make_unique<GalderProcessor>();
        auto layout = p->getBusesLayout();
        layout.inputBuses.getReference (0) = channels == 1 ? juce::AudioChannelSet::mono() : juce::AudioChannelSet::stereo();
        layout.outputBuses.getReference (0) = layout.inputBuses[0];
        p->setBusesLayout (layout);
        p->setRateAndBufferSizeDetails (sr, block);
        p->prepareToPlay (sr, block);
        return p;
    }

    void set (GalderProcessor& p, const juce::String& id, float v)
    {
        if (auto* prm = p.apvts.getParameter (id)) prm->setValueNotifyingHost (prm->convertTo0to1 (v));
        else { printf ("  ukjent parameter %s\n", id.toRawUTF8()); ++failures; }
    }

    float get (GalderProcessor& p, const juce::String& id)
    {
        auto* v = p.apvts.getRawParameterValue (id);
        return v != nullptr ? v->load() : 0.0f;
    }

    /** Runs a mono signal through the processor (copied to all channels). Returns channel 0. */
    std::vector<float> run (GalderProcessor& p, const std::vector<float>& in, int block, int channels = 2, std::vector<float>* right = nullptr)
    {
        std::vector<float> out (in.size());
        if (right) right->resize (in.size());
        juce::AudioBuffer<float> buf (p.getTotalNumInputChannels(), block);
        juce::MidiBuffer midi;
        juce::Random rng (7);
        size_t pos = 0;
        while (pos < in.size())
        {
            const int n = (int) std::min<size_t> ((size_t) block, in.size() - pos);
            buf.setSize (p.getTotalNumInputChannels(), n, false, false, true);
            buf.clear();
            for (int c = 0; c < channels; ++c)
                for (int i = 0; i < n; ++i) buf.setSample (c, i, in[pos + (size_t) i]);
            p.processBlock (buf, midi);
            for (int i = 0; i < n; ++i)
            {
                out[pos + (size_t) i] = buf.getSample (0, i);
                if (right && channels > 1) (*right)[pos + (size_t) i] = buf.getSample (1, i);
            }
            pos += (size_t) n;
        }
        return out;
    }

    bool finite (const std::vector<float>& x) { for (auto v : x) if (! std::isfinite (v)) return false; return true; }
    float peakDb (const std::vector<float>& x, size_t from = 0) { float m = 0; for (size_t i = from; i < x.size(); ++i) m = std::max (m, std::abs (x[i])); return gainToDb (m); }
    float rmsDb (const std::vector<float>& x, size_t a, size_t b)
    {
        double s = 0; for (size_t i = a; i < b && i < x.size(); ++i) s += x[i] * x[i];
        return powToDb ((float) (s / std::max<size_t> (1, b - a)));
    }

    //==========================================================================
    void testPitch()
    {
        if (! section ("pitch: deteksjon, korreksjon, shift og harmoni")) return;

        for (float hz : { 82.4f, 110.0f, 220.0f, 440.0f, 880.0f })
        {
            Voice v; std::vector<float> x ((size_t) SR);
            for (size_t i = 0; i < x.size(); ++i) x[i] = v.next (hz, SR);
            const float d = detect (x, SR, 4800);
            check (std::abs (centsOff (d, hz)) < 8.0f, "YIN finner grunntonen", juce::String (hz, 1) + " Hz -> " + juce::String (d, 2) + " Hz");
        }

        auto stage = [] (PitchParams p, float hz, double sr, float vib = 0.0f)
        {
            PitchStage st; st.prepare (sr, 512);
            Voice v; std::vector<float> in ((size_t) (sr * 1.5)), L, R;
            for (size_t i = 0; i < in.size(); ++i) in[i] = v.next (hz, sr, vib, 5.5f, (double) i / sr);
            L = in; R = in;
            for (size_t pos = 0; pos < in.size(); pos += 512)
            {
                const int n = (int) std::min<size_t> (512, in.size() - pos);
                st.process (L.data() + pos, R.data() + pos, n, p);
            }
            return std::make_tuple (in, L, st.getLatency());
        };

        for (double sr : { 44100.0, 48000.0 })
            for (auto [hz, semis] : std::vector<std::pair<float, float>> { { 110.0f, 3.0f }, { 220.0f, -5.0f }, { 330.0f, 7.0f }, { 196.0f, 12.0f } })
            {
                PitchParams p; p.pitchOn = true; p.scale = Chromatic; p.amount = 0.0f; p.shift = semis;
                auto [in, out, lat] = stage (p, hz, sr);
                juce::ignoreUnused (in, lat);
                const float want = hz * std::pow (2.0f, semis / 12.0f);
                const float got = detect (out, sr, (int) (sr * 0.3));
                check (std::abs (centsOff (got, want)) < 15.0f, "PSOLA-transponering",
                       juce::String (hz) + " Hz " + juce::String (semis, 0) + " st @" + juce::String (sr / 1000.0, 1) + "k -> " + juce::String (got, 1) + " Hz (mål " + juce::String (want, 1) + ")");
            }

        {
            PitchParams p; p.pitchOn = true; p.key = 0; p.scale = Major; p.amount = 1.0f; p.speedMs = 0.0f; p.vibrato = 0.0f; p.humanize = 0.0f;
            const float sharpA = 220.0f * std::pow (2.0f, 38.0f / 1200.0f);
            auto [in, out, lat] = stage (p, sharpA, SR);
            juce::ignoreUnused (in, lat);
            const float got = detect (out, SR, (int) (SR * 0.3));
            check (std::abs (centsOff (got, 220.0f)) < 8.0f, "Korreksjon til C-dur (A3 +38 cent)", juce::String (got, 2) + " Hz");

            // G#3 is not in C major: pulled to A3 or G3
            const float gs = 207.65f;
            auto [in2, out2, lat2] = stage (p, gs + 1.0f, SR);
            juce::ignoreUnused (in2, lat2);
            const float g2 = detect (out2, SR, (int) (SR * 0.3));
            check (std::abs (centsOff (g2, 196.0f)) < 10.0f || std::abs (centsOff (g2, 220.0f)) < 10.0f, "Tone utenfor skala trekkes til skalatone", juce::String (g2, 1) + " Hz");
        }

        {
            // vibrato kept with Vibrato 100 %, removed with 0 %
            PitchParams p; p.pitchOn = true; p.scale = Chromatic; p.amount = 1.0f; p.speedMs = 0.0f; p.humanize = 0.0f;
            auto spread = [&] (float vibKeep)
            {
                p.vibrato = vibKeep;
                auto [in, out, lat] = stage (p, 220.0f, SR, 40.0f);
                juce::ignoreUnused (in, lat);
                PitchTracker t; t.prepare (SR);
                std::vector<float> c;
                for (size_t i = 0; i < out.size(); ++i)
                    if (t.push (out[i]) && i > (size_t) (SR * 0.4) && t.latest().voiced) c.push_back (centsOff (t.latest().hz, 220.0f));
                double sum = 0; for (auto v : c) sum += (double) v * v;
                return (float) std::sqrt (sum / (double) std::max<size_t> (1, c.size()));
            };
            const float keep = spread (1.0f), flat = spread (0.0f);
            check (keep > 20.0f && flat < 6.0f, "Vibrato beholdes/fjernes (RMS-avvik)", juce::String (keep, 0) + " vs " + juce::String (flat, 0) + " cent");
        }

        {
            // harmony: C4 in C major, third up -> E4; isolate it by subtracting the delayed dry signal
            PitchParams p; p.pitchOn = false; p.harmOn = true; p.key = 0; p.scale = Major; p.harmHuman = 0.0f; p.harmLevelDb = 0.0f;
            p.voices[0].on = true; p.voices[0].interval = 8; p.voices[0].gainDb = 0.0f; p.voices[0].pan = 0.0f;
            auto [in, out, lat] = stage (p, 261.63f, SR);
            std::vector<float> h (out.size(), 0.0f);
            for (size_t i = (size_t) lat; i < out.size(); ++i) h[i] = out[i] - in[i - (size_t) lat];
            const float got = detect (h, SR, (int) (SR * 0.3));
            check (std::abs (centsOff (got, 329.63f)) < 15.0f, "Harmoni: ters opp fra C4 i C-dur = E4", juce::String (got, 1) + " Hz");

            p.voices[0].interval = 4;   // third down from C4 = A3
            auto [in2, out2, lat2] = stage (p, 261.63f, SR);
            for (size_t i = (size_t) lat2; i < out2.size(); ++i) h[i] = out2[i] - in2[i - (size_t) lat2];
            const float g2 = detect (h, SR, (int) (SR * 0.3));
            check (std::abs (centsOff (g2, 220.0f)) < 15.0f, "Harmoni: ters ned fra C4 i C-dur = A3", juce::String (g2, 1) + " Hz");
        }

        {
            Scale s; s.set (9, Minor);   // A minor
            check (s.nearest (61.2f) == 60 || s.nearest (61.2f) == 62, "Skala: nærmeste tone", juce::String (s.nearest (61.2f)));
            check (harmonyNote (s, 57, 8) == 60, "Diatonisk ters opp fra A i a-moll = C", juce::String (harmonyNote (s, 57, 8)));
            check (harmonyNote (s, 60, 8) == 64, "Diatonisk ters opp fra C i a-moll = E", juce::String (harmonyNote (s, 60, 8)));
        }
    }

    //==========================================================================
    void testDynamics()
    {
        if (! section ("dynamikk: de-esser, gate, limiter, kompressor, de-plosiv, pust")) return;
        juce::Random rng (3);

        {
            DeEsser d; d.prepare (SR);
            Biquad bp; bp.set (Biquad::BandPass, SR, 7500.0, 1.5);
            Voice v;
            const int n = (int) SR * 2;
            std::vector<float> L ((size_t) n);
            for (int i = 0; i < n; ++i)
            {
                const bool sib = (i / (int) (SR * 0.25)) % 2 == 1;
                L[(size_t) i] = sib ? bp.process (rng.nextFloat() * 2.0f - 1.0f) * 0.6f : v.next (200.0f, SR);
            }
            float grVowel = 0, grSib = 0;
            for (int pos = 0; pos < n; pos += 256)
            {
                d.process (L.data() + pos, nullptr, std::min (256, n - pos), { 0, 6500.0f, 0.5f, 12.0f, false });
                const bool sib = (pos / (int) (SR * 0.25)) % 2 == 1;
                const float within = (float) (pos % (int) (SR * 0.25)) / (float) (SR * 0.25);
                if (within > 0.55f && within < 0.95f) { if (sib) grSib = std::min (grSib, d.grDb.load()); else grVowel = std::min (grVowel, d.grDb.load()); }
            }
            check (grSib < -4.0f && grVowel > -1.0f, "De-esser tar s-lyder, ikke vokaler", juce::String (grSib, 1) + " / " + juce::String (grVowel, 1) + " dB");
        }
        {
            Gate gt; gt.prepare (SR);
            std::vector<float> x ((size_t) SR);
            for (auto& s : x) s = (rng.nextFloat() * 2.0f - 1.0f) * 0.0003f;   // ~ -73 dBFS noise
            gt.process (x.data(), nullptr, (int) x.size(), { -50.0f, 30.0f, 1.0f, 50.0f, 100.0f });
            check (gt.grDb.load() < -20.0f, "Gate demper støy mellom frasene", juce::String (gt.grDb.load(), 1) + " dB");
        }
        {
            Limiter lm; lm.prepare (SR);
            std::vector<float> x ((size_t) SR);
            for (size_t i = 0; i < x.size(); ++i) x[i] = 2.0f * std::sin (2.0f * pi * 997.0f * (float) i / (float) SR);
            blocks (x, 480, [&] (float* d, int n, size_t) { lm.process (d, nullptr, n, { true, -1.0f, 80.0f }); });
            check (peakDb (x, 4800) <= -0.99f, "Limiter holder taket (-1 dB)", juce::String (peakDb (x, 4800), 2) + " dB");
        }
        {
            Compressor c; c.prepare (SR);
            for (int mode = 0; mode < 4; ++mode)
            {
                c.reset();
                Voice v; std::vector<float> x ((size_t) SR);
                for (auto& s : x) s = v.next (180.0f, SR) * 2.0f;
                blocks (x, 512, [&] (float* d, int n, size_t) { c.process (d, nullptr, n, { mode, -30.0f, 4.0f, 5.0f, 100.0f, 6.0f, 0.0f, 1.0f, 80.0f, false }); });
                check (c.grDb.load() < -6.0f && finite (x), "Kompressor reduserer (alle karakterer)", "modus " + juce::String (mode) + ": " + juce::String (c.grDb.load(), 1) + " dB");
            }
        }
        {
            SerialCompressor s; s.prepare (SR);
            auto grFor = [&] (float level)
            {
                s.reset();
                Voice v; std::vector<float> x ((size_t) SR * 3);
                for (size_t i = 0; i < x.size(); ++i) x[i] = v.next (200.0f, SR) * level * (1.0f + 0.8f * (float) std::sin (2.0 * 3.14159 * 1.5 * (double) i / SR));
                double sum = 0; int m = 0;
                blocks (x, 512, [&] (float* d, int n, size_t pos)
                {
                    s.process (d, nullptr, n, { 0.9f, 0.0f, 0.3f, 1.0f, 0.0f });
                    if (pos > (size_t) SR) { sum += s.grDb.load(); ++m; }
                });
                return (float) (sum / std::max (1, m));
            };
            const float a = grFor (0.5f), b = grFor (0.05f);
            check (std::abs (a - b) < 1.5f && a < -1.0f, "Seriekompressor: lik kompresjon uansett nivå", juce::String (a, 1) + " vs " + juce::String (b, 1) + " dB");
        }
        {
            DePlosive d; d.prepare (SR);
            Voice v;
            std::vector<float> x ((size_t) SR);
            for (size_t i = 0; i < x.size(); ++i)
            {
                x[i] = v.next (220.0f, SR) * 0.3f;
                const double t = (double) i / SR - 0.5;
                if (t > 0 && t < 0.06) x[i] += (float) (0.9 * std::exp (-t * 40.0) * std::sin (2.0 * 3.14159 * 45.0 * t));
            }
            float gr = 0;
            blocks (x, 128, [&] (float* b, int n, size_t) { d.process (b, nullptr, n, { 0.5f, 150.0f, 12.0f }); gr = std::min (gr, d.grDb.load()); });
            check (gr < -4.0f, "De-plosiv fanger et bass-smell", juce::String (gr, 1) + " dB");
        }
        {
            BreathControl b; b.prepare (SR);
            Voice v;
            std::vector<float> x ((size_t) SR * 3);
            Biquad bp; bp.set (Biquad::BandPass, SR, 2500.0, 0.5);
            for (size_t i = 0; i < x.size(); ++i)
            {
                const double t = (double) i / SR;
                const bool breath = t > 1.2 && t < 1.6;
                x[i] = breath ? bp.process (rng.nextFloat() * 2.0f - 1.0f) * 0.02f : (t < 1.1 || t > 1.7 ? v.next (200.0f, SR) * 0.4f : 0.0f);
            }
            float grBreath = 0, grSing = 0;
            for (size_t pos = 0; pos < x.size(); pos += 256)
            {
                b.process (x.data() + pos, nullptr, (int) std::min<size_t> (256, x.size() - pos), { 12.0f, 0.5f });
                const double t = (double) pos / SR;
                if (t > 1.3 && t < 1.55) grBreath = std::min (grBreath, b.grDb.load());
                if (t > 0.3 && t < 1.0) grSing = std::min (grSing, b.grDb.load());
            }
            check (grBreath < -6.0f && grSing > -1.5f, "Pustekontroll demper pust, ikke sang", juce::String (grBreath, 1) + " / " + juce::String (grSing, 1) + " dB");
        }
    }

    //==========================================================================
    /** Synthetic vocal phrase: notes from a scale, vibrato, sibilants, breaths and a noise floor. */
    std::vector<float> syntheticVocal (double sr, const std::vector<int>& notes, float detuneCents, float level, std::vector<float>* music = nullptr)
    {
        juce::Random rng (11);
        Voice v;
        Biquad sib; sib.set (Biquad::BandPass, sr, 7000.0, 1.2);
        const double noteLen = 0.45;
        const int total = (int) (sr * noteLen * (double) notes.size() * 1.25);
        std::vector<float> x ((size_t) total);
        if (music) music->assign ((size_t) total, 0.0f);
        Voice bass;
        double t = 0.0;
        size_t i = 0;
        for (size_t k = 0; k < notes.size(); ++k)
        {
            const float det = detuneCents * (rng.nextFloat() * 2.0f - 1.0f);
            const float hz = midiToHz ((float) notes[k] + det / 100.0f);
            const int len = (int) (sr * noteLen);
            for (int j = 0; j < len && i < x.size(); ++j, ++i, t += 1.0 / sr)
            {
                const float env = std::min (1.0f, (float) j / (float) (sr * 0.03)) * std::min (1.0f, (float) (len - j) / (float) (sr * 0.05));
                x[i] = v.next (hz, sr, 25.0f, 5.5f, t) * env * level;
                if (j < (int) (sr * 0.06) && k % 3 == 0) x[i] += sib.process (rng.nextFloat() * 2.0f - 1.0f) * level * 1.5f;   // "s"
            }
            const int gap = (int) (sr * noteLen * 0.25);
            for (int j = 0; j < gap && i < x.size(); ++j, ++i, t += 1.0 / sr)
                x[i] = k % 4 == 1 ? sib.process (rng.nextFloat() * 2.0f - 1.0f) * level * 0.02f : 0.0f;    // breath-ish
        }
        for (auto& s : x) s += (rng.nextFloat() * 2.0f - 1.0f) * 0.0002f;   // noise floor ~ -77 dBFS
        if (music)
            for (size_t j = 0; j < x.size(); ++j) (*music)[j] = bass.next (110.0f, sr) * 0.3f;
        return x;
    }

    void testAssistant()
    {
        if (! section ("assistent: analyse og forslag")) return;
        // A minor melody (A3..A4), in tune
        const std::vector<int> melody { 57, 60, 64, 62, 60, 59, 57, 64, 65, 64, 62, 60, 57, 59, 60, 62, 64, 67, 69, 67, 64, 62, 60, 59, 57,
                                        57, 60, 64, 62, 60, 59, 57, 64, 65, 64, 62, 60, 57 };
        auto x = syntheticVocal (SR, melody, 0.0f, 0.15f);
        auto a = analyse (x.data(), (int) x.size(), nullptr, SR);
        check (a.valid, "Analysen er gyldig", juce::String (a.activeSeconds, 1) + " s aktiv");
        const bool keyOk = (a.key == 9 && a.scale == Minor) || (a.key == 0 && a.scale == Major);
        check (keyOk, "Toneart: a-moll (eller parallell C-dur)", keyNames()[a.key] + " " + scaleNames()[a.scale] + ", sikkerhet " + juce::String (a.keyConfidence, 2));
        check (a.tuningCents < 12.0f, "Intonasjon: ren sang gir lavt avvik", juce::String (a.tuningCents, 1) + " cent");
        check (std::abs (a.lowMidi - 57.0f) < 1.5f && std::abs (a.highMidi - 67.0f) < 2.5f, "Toneomfang", midiName (a.lowMidi) + "-" + midiName (a.highMidi));
        check (a.noiseDb < -60.0f, "Støygulv funnet", juce::String (a.noiseDb, 1) + " dB");
        check (a.sibilanceDb > -14.0f, "S-lyder funnet", juce::String (a.sibilanceDb, 1) + " dB @ " + juce::String (a.sibilanceHz, 0) + " Hz");

        auto s = suggest (a, 0, 0.6f, 2);
        auto valueOf = [&] (const char* id) { for (auto& [k, v] : s.values) if (k == id) return v; return -999.0f; };
        check (std::abs (valueOf ("in_gain") - (-20.0f - a.medianDb)) < 0.5f, "Forslag: inngangsnivå mot -20 dB", juce::String (valueOf ("in_gain"), 1) + " dB");
        check (valueOf ("eq1_freq") > 55.0f && valueOf ("eq1_freq") < midiToHz (57.0f), "Forslag: lavkutt under laveste tone", juce::String (valueOf ("eq1_freq"), 0) + " Hz");
        check (valueOf ("ds_on") > 0.5f, "Forslag: de-esser på", "");
        check (valueOf ("pt_on") < 0.5f, "Forslag: tonekorreksjon av for ren sang (pop)", "");
        check (! s.notes.isEmpty(), "Forslag har forklaringer", juce::String (s.notes.size()) + " linjer");

        // out of tune -> pitch correction suggested
        auto y = syntheticVocal (SR, melody, 45.0f, 0.15f);
        auto b = analyse (y.data(), (int) y.size(), nullptr, SR);
        check (b.tuningCents > 15.0f, "Intonasjon: falsk sang gir høyt avvik", juce::String (b.tuningCents, 1) + " cent");
        auto s2 = suggest (b, 0, 0.6f, 2);
        float ptOn = 0; for (auto& [k, v] : s2.values) if (k == "pt_on") ptOn = v;
        check (ptOn > 0.5f, "Forslag: tonekorreksjon på for falsk sang", "");

        // every style/space/intensity gives a full, valid set of values
        int bad = 0;
        for (int st = 0; st < styleNames().size(); ++st)
            for (int sp = 0; sp < 4; ++sp)
                for (float in : { 0.0f, 0.5f, 1.0f })
                    for (auto& [id, v] : suggest (a, st, in, sp).values)
                    {
                        const auto* spec = findSpec (id);
                        if (spec == nullptr || ! std::isfinite (v) || v < spec->min - 1.0e-3f || v > spec->max + 1.0e-3f) { ++bad; printf ("    %s = %f\n", id.toRawUTF8(), v); }
                    }
        check (bad == 0, "Alle forslag er gyldige parameterverdier", juce::String (bad) + " feil");

        // with music on the sidechain
        std::vector<float> music;
        auto z = syntheticVocal (SR, melody, 0.0f, 0.15f, &music);
        auto c = analyse (z.data(), (int) z.size(), music.data(), SR);
        check (c.hasMusic, "Musikk på sidekjeden oppdages", juce::String (c.vocalToMusicDb, 1) + " dB");

        // the live assistant: capture through the processor
        auto p = makeProc (SR, 512);
        p->startAssistant();
        run (*p, x, 512);
        for (int w = 0; w < 100 && p->assistant.getState() != Assistant::State::Done; ++w)
        {
            if (w == 5) p->assistant.finishNow();
            juce::Thread::sleep (50);
        }
        check (p->assistant.getState() == Assistant::State::Done, "Assistenten lytter og analyserer i pluginen", juce::String (p->assistant.getActiveSeconds(), 1) + " s");
        p->applySuggestion (p->makeSuggestion());
        check (p->isModuleOn (ModSerial) && p->canUndoAssistant(), "Forslaget brukes på parameterne", "");
        p->undoAssistant();
        check (! p->isModuleOn (ModSerial), "Angre gjenoppretter", "");
    }

    //==========================================================================
    void testProcessor()
    {
        if (! section ("prosessor: latens, alle moduler, rater, blokker, presets, tilstand")) return;

        // presets keep the song's key
        {
            auto p = makeProc (SR, 512);
            auto progIndex = [&] (const char* name) { for (int i = 0; i < p->getNumPrograms(); ++i) if (p->getProgramName (i).startsWith (juce::CharPointer_UTF8 (name))) return i; return -1; };
            auto keyScale = [&] { return juce::String ((int) get (*p, "pt_key")) + "/" + juce::String ((int) get (*p, "pt_scale")); };
            p->setCurrentProgram (progIndex ("Tonekorreksjon: Naturlig"));
            check ((int) get (*p, "pt_scale") == Chromatic, "Preset uten kjent toneart korrigerer kromatisk", keyScale());
            set (*p, "pt_key", 7.0f); set (*p, "pt_scale", (float) Minor);
            p->setCurrentProgram (progIndex ("Tonekorreksjon: Naturlig"));
            const bool a = (int) get (*p, "pt_key") == 7 && (int) get (*p, "pt_scale") == Minor;
            const auto ksA = keyScale();
            p->setCurrentProgram (progIndex ("Pop: Moderne lead"));
            const bool b = (int) get (*p, "pt_key") == 7 && (int) get (*p, "pt_scale") == Minor;
            p->setCurrentProgram (progIndex ("Elektronisk: Hard tune"));
            const bool c = (int) get (*p, "pt_key") == 7 && (int) get (*p, "pt_scale") == Minor && get (*p, "pt_speed") < 1.0f;
            p->setCurrentProgram (progIndex ("Effekt: Robot"));
            const bool d = (int) get (*p, "pt_scale") == Chromatic;
            check (a && b && c && d, "Presets beholder sangens toneart (Robot er kromatisk med vilje)",
                   "Naturlig " + ksA + ", Pop " + juce::String (b ? "ok" : "feil") + ", Hard tune " + juce::String (c ? "ok" : "feil") + ", Robot " + juce::String (d ? "kromatisk" : "feil"));
        }

        // mono track: mono -> stereo is offered, and Dimension gives width there; on mono -> mono it still doubles
        {
            auto p = std::make_unique<GalderProcessor>();
            auto layout = p->getBusesLayout();
            layout.inputBuses.getReference (0) = juce::AudioChannelSet::mono();
            layout.outputBuses.getReference (0) = juce::AudioChannelSet::stereo();
            const bool ok = p->setBusesLayout (layout);
            check (ok, "Mono inn, stereo ut støttes (monospor i Logic)", ok ? "ja" : "nei");
            if (ok)
            {
                p->setRateAndBufferSizeDetails (SR, 512); p->prepareToPlay (SR, 512);
                set (*p, "dm_on", 1.0f); set (*p, "dm_amount", 60.0f);
                Voice v; const int N = (int) SR * 2;
                juce::AudioBuffer<float> buf (p->getTotalNumInputChannels() > 2 ? p->getTotalNumInputChannels() : 2, 512);
                juce::MidiBuffer midi; double em = 0, es = 0;
                for (int pos = 0; pos < N; pos += 512)
                {
                    buf.clear();
                    for (int i = 0; i < 512; ++i) buf.setSample (0, i, v.next (220.0f, SR) * 0.3f);
                    p->processBlock (buf, midi);
                    if (pos > SR / 2)
                        for (int i = 0; i < 512; ++i)
                        {
                            const double l = buf.getSample (0, i), r = buf.getSample (1, i);
                            em += 0.25 * (l + r) * (l + r); es += 0.25 * (l - r) * (l - r);
                        }
                }
                const float sideDb = powToDb ((float) (es / (em + 1.0e-20)));
                check (sideDb > -15.0f && std::isfinite (sideDb), "Dimensjon gir bredde på monospor (mono -> stereo)", "side " + juce::String (sideDb, 1) + " dB under midt");
            }
        }
        {
            auto run1 = [&] (bool dim)
            {
                auto p = makeProc (SR, 512, 1);
                set (*p, "dm_on", dim ? 1.0f : 0.0f); set (*p, "dm_amount", 60.0f);
                Voice v; std::vector<float> x ((size_t) SR * 2);
                for (auto& s : x) s = v.next (220.0f, SR) * 0.3f;
                return run (*p, x, 512, 1);
            };
            const auto a = run1 (false), b = run1 (true);
            double ed = 0, ea = 0;
            for (size_t i = (size_t) SR / 2; i < a.size(); ++i) { ed += (double) (b[i] - a[i]) * (b[i] - a[i]); ea += (double) a[i] * a[i]; }
            const float dDb = powToDb ((float) (ed / ea));
            check (dDb > -20.0f, "Dimensjon hørbar på rent monospor", "endring " + juce::String (dDb, 1) + " dB");
        }

        // latency: impulse with only the always-on stages
        {
            auto p = makeProc (SR, 512);
            set (*p, "eq_on", 0.0f);
            std::vector<float> x ((size_t) SR / 2, 0.0f);
            x[1000] = 0.5f;
            auto y = run (*p, x, 512);
            size_t at = 0; float mx = 0;
            for (size_t i = 0; i < y.size(); ++i) if (std::abs (y[i]) > mx) { mx = std::abs (y[i]); at = i; }
            check (std::abs ((int) at - 1000 - p->getCurrentLatency()) <= 1, "Rapportert latens stemmer (impuls)",
                   juce::String ((int) at - 1000) + " vs " + juce::String (p->getCurrentLatency()) + " samples");
        }
        // latency with pitch on: onset of a gated vocal
        {
            auto p = makeProc (SR, 512);
            set (*p, "eq_on", 0.0f); set (*p, "pt_on", 1.0f); set (*p, "pt_amount", 0.0f);
            Voice v; std::vector<float> x ((size_t) SR * 2, 0.0f);
            for (size_t i = (size_t) SR; i < x.size(); ++i) x[i] = v.next (220.0f, SR) * 0.3f;
            auto y = run (*p, x, 512);
            auto onset = [] (const std::vector<float>& s) { for (size_t i = 0; i < s.size(); ++i) if (std::abs (s[i]) > 0.02f) return (int) i; return -1; };
            const int d = onset (y) - onset (x);
            check (std::abs (d - p->getCurrentLatency()) < (int) (SR * 0.006), "Latens med Tonehøyde på stemmer",
                   juce::String (d) + " vs " + juce::String (p->getCurrentLatency()) + " samples");
        }

        // everything on, many sample rates / block sizes / layouts
        for (double sr : { 44100.0, 48000.0, 96000.0 })
            for (int channels : { 1, 2 })
            {
                auto p = makeProc (sr, 512, channels);
                for (int m = 0; m < numModules; ++m) set (*p, onId (m), 1.0f);
                set (*p, "pt_scale", Major); set (*p, "dl_throw", 1.0f);
                for (int b = 1; b <= numEqBands; ++b) { set (*p, "eq" + juce::String (b) + "_on", 1.0f); set (*p, "eq" + juce::String (b) + "_dyn", b % 2 ? 1.0f : 0.0f); }
                auto x = syntheticVocal (sr, { 57, 60, 64, 62, 60, 59, 57, 64 }, 20.0f, 0.4f);
                juce::Random rng (5);
                for (auto& s : x) s += (rng.nextFloat() - 0.5f) * 0.05f;
                bool ok = true; float pk = -100.0f;
                for (int block : { 64, 441, 512 })
                {
                    p->reset();
                    auto y = run (*p, x, block, channels);
                    ok &= finite (y);
                    pk = std::max (pk, peakDb (y));
                }
                check (ok && pk <= -0.9f, "Alle moduler på: endelig utgang under taket",
                       juce::String (sr / 1000.0, 1) + "k " + (channels == 1 ? "mono" : "stereo") + ", topp " + juce::String (pk, 2) + " dB");
            }

        // host blocks larger than announced
        {
            auto p = makeProc (SR, 256);
            set (*p, "rv_on", 1.0f); set (*p, "pt_on", 1.0f);
            auto x = syntheticVocal (SR, { 60, 62, 64 }, 0.0f, 0.3f);
            auto y = run (*p, x, 1500);
            check (finite (y), "Større blokker enn varslet", "1500 > 256");
        }

        // presets
        {
            auto p = makeProc (SR, 512);
            auto x = syntheticVocal (SR, { 57, 60, 64, 62 }, 10.0f, 0.3f);
            int bad = 0;
            for (int i = 0; i < p->presets->getNumFactoryPresets(); ++i)
            {
                p->setCurrentProgram (i);
                auto y = run (*p, x, 512);
                if (! finite (y) || peakDb (y) > 0.0f) { ++bad; printf ("    %s: %.2f dB\n", p->getProgramName (i).toRawUTF8(), peakDb (y)); }
            }
            check (bad == 0, "Alle fabrikkpresets gir gyldig lyd", juce::String (p->presets->getNumFactoryPresets()) + " presets");
        }

        // state: parameters and chain order
        {
            auto p = makeProc (SR, 512);
            auto chain = p->getChain();
            std::reverse (chain.begin(), chain.end());
            p->setChain (chain);
            set (*p, "c1_thresh", -33.0f); set (*p, "pt_key", 7.0f);
            juce::MemoryBlock mb;
            p->getStateInformation (mb);
            auto q = makeProc (SR, 512);
            q->setStateInformation (mb.getData(), (int) mb.getSize());
            check (q->getChain() == chain, "Tilstand: rekkefølgen i kjeden lagres", "");
            check (std::abs (q->apvts.getRawParameterValue ("c1_thresh")->load() + 33.0f) < 0.01f
                   && (int) q->apvts.getRawParameterValue ("pt_key")->load() == 7, "Tilstand: parametere lagres", "");
            // chain order actually changes the processing (EQ boost before vs after a limiter-like comp)
            q->setChain ({ 13, 12 });   // invalid -> default
            check (q->getChain() == defaultChain(), "Ugyldig rekkefølge gir standard", "");
        }

        // unique parameter ids, all have specs
        {
            std::set<juce::String> ids; bool dup = false;
            for (auto& s : paramSpecs()) dup |= ! ids.insert (s.id).second;
            check (! dup, "Unike parameter-ID-er", juce::String ((int) ids.size()) + " parametere");
        }
    }

    //==========================================================================
    void testEditor (const juce::String& screenshot)
    {
        if (screenshot.isEmpty() && ! section ("editor: alle sider")) return;
        auto p = makeProc (SR, 512);
        auto x = syntheticVocal (SR, { 57, 60, 64, 62, 60 }, 10.0f, 0.3f);
        if (screenshot.isNotEmpty())
        {
            p->setCurrentProgram (1);
            set (*p, "pt_on", 1.0f); set (*p, "pt_scale", Minor); set (*p, "pt_key", 9.0f);
        }
        run (*p, x, 512);
        std::unique_ptr<juce::AudioProcessorEditor> ed (p->createEditor());
        auto* ge = dynamic_cast<GalderEditor*> (ed.get());
        int pagesOk = 0;
        for (int page = -2; page < numModules; ++page)
        {
            ge->showPage (page);
            for (int k = 0; k < 3; ++k) { ge->resized(); ge->refreshDisplays(); }
            auto img = ed->createComponentSnapshot (ed->getLocalBounds());
            pagesOk += img.isValid() ? 1 : 0;
        }
        if (screenshot.isEmpty())
            check (pagesOk == numModules + 2, "Alle sider kan vises", juce::String (pagesOk) + " sider");
        else
        {
            ge->showPage (-2);
            // let the displays fill
            for (int k = 0; k < 60; ++k) { run (*p, std::vector<float> (x.begin() + (size_t) (k * 2048) % (x.size() - 2048), x.begin() + (size_t) (k * 2048) % (x.size() - 2048) + 2048), 512); ge->refreshDisplays(); }
            auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 2.0f);
            juce::File f (screenshot);
            f.deleteFile();
            juce::FileOutputStream os (f);
            juce::PNGImageFormat().writeImageToStream (img, os);
            printf ("Skjermbilde: %s\n", f.getFullPathName().toRawUTF8());
        }
    }

    //==========================================================================
    //  Real vocals (--ekte): recordings from disk, judged against an independent pitch reference
    //==========================================================================
    struct Recording { juce::String name, folder; std::vector<float> mono; double sr = 48000.0; float sideDb = -100.0f; };

    bool loadRecording (const juce::File& f, Recording& r, double maxSeconds)
    {
        juce::AudioFormatManager fm; fm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> rd (fm.createReaderFor (f));
        if (rd == nullptr) return false;
        const int n = (int) std::min<juce::int64> (rd->lengthInSamples, (juce::int64) (rd->sampleRate * maxSeconds));
        juce::AudioBuffer<float> b ((int) rd->numChannels, n);
        rd->read (&b, 0, n, 0, true, true);
        r.name = f.getFileNameWithoutExtension(); r.folder = f.getParentDirectory().getFullPathName(); r.sr = rd->sampleRate;
        r.mono.assign ((size_t) n, 0.0f);
        for (int c = 0; c < b.getNumChannels(); ++c)
            for (int i = 0; i < n; ++i) r.mono[(size_t) i] += b.getSample (c, i) / (float) b.getNumChannels();
        if (b.getNumChannels() >= 2)
        {
            double side = 0, mid = 0;
            for (int i = 0; i < n; ++i) { const double l = b.getSample (0, i), rr = b.getSample (1, i); side += (l - rr) * (l - rr); mid += (l + rr) * (l + rr); }
            r.sideDb = (float) (10.0 * std::log10 ((side + 1.0e-20) / (mid + 1.0e-20)));
        }
        return true;
    }

    void writeWav (const juce::File& f, const std::vector<float>& L, const std::vector<float>* R, double sr)
    {
        f.deleteFile();
        std::unique_ptr<juce::OutputStream> os (f.createOutputStream().release());
        if (os == nullptr) return;
        const int ch = R ? 2 : 1;
        std::unique_ptr<juce::AudioFormatWriter> w (juce::WavAudioFormat().createWriterFor (os.get(), sr, (unsigned) ch, 24, {}, 0));
        if (w == nullptr) return;
        os.release();
        juce::AudioBuffer<float> b (ch, (int) L.size());
        b.copyFrom (0, 0, L.data(), (int) L.size());
        if (R) b.copyFrom (1, 0, R->data(), (int) L.size());
        w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
    }

    /** Independent pitch reference: McLeod NSDF at full rate (FFT autocorrelation), 5 ms hop. */
    struct RefFrame { int64_t centre = 0; float hz = 0.0f, clarity = 0.0f, rmsDb = -150.0f; };

    std::vector<RefFrame> refPitch (const std::vector<float>& in, double sr)
    {
        std::vector<float> x = in;
        Biquad hp; hp.set (Biquad::HighPass, sr, 60.0, 0.7071);
        for (auto& s : x) s = hp.process (s);
        const int order = sr > 60000.0 ? 13 : 12, N = 1 << order, W = N / 2;
        juce::dsp::FFT fft (order);
        std::vector<float> buf ((size_t) N * 2), nsdf ((size_t) W), spec ((size_t) N * 2), hann ((size_t) W);
        for (int j = 0; j < W; ++j) hann[(size_t) j] = 0.5f - 0.5f * std::cos (2.0f * pi * (float) j / (float) W);
        // power (dB) of the windowed spectrum around a frequency (max over +-1 bin)
        auto powerAt = [&] (float hz)
        {
            const int k = (int) std::lround (hz * (float) N / (float) sr);
            float m = 0.0f;
            for (int b = std::max (1, k - 1); b <= std::min (N / 2 - 1, k + 1); ++b)
                m = std::max (m, spec[(size_t) 2 * b] * spec[(size_t) 2 * b] + spec[(size_t) 2 * b + 1] * spec[(size_t) 2 * b + 1]);
            return powToDb (m + 1.0e-30f);
        };
        const int hop = (int) std::lround (sr * 0.005);
        const int lagMin = (int) (sr / 1100.0), lagMax = std::min (W - 2, (int) (sr / 70.0));
        std::vector<RefFrame> out;
        for (size_t start = 0; start + (size_t) W < x.size(); start += (size_t) hop)
        {
            RefFrame fr; fr.centre = (int64_t) start + W / 2;
            const float* f = x.data() + start;
            double e = 0; for (int j = 0; j < W; ++j) e += (double) f[j] * f[j];
            fr.rmsDb = powToDb ((float) (e / W));
            if (fr.rmsDb > -75.0f)
            {
                std::fill (buf.begin(), buf.end(), 0.0f);
                std::copy (f, f + W, buf.begin());
                fft.performRealOnlyForwardTransform (buf.data());
                for (int k = 0; k < N; ++k) { const float re = buf[(size_t) 2 * k], im = buf[(size_t) 2 * k + 1]; buf[(size_t) 2 * k] = re * re + im * im; buf[(size_t) 2 * k + 1] = 0.0f; }
                fft.performRealOnlyInverseTransform (buf.data());
                const double scale = e / std::max (1.0e-20, (double) buf[0]);
                double m = 2.0 * e;
                for (int tau = 0; tau < W; ++tau)
                {
                    if (tau > 0) m -= (double) f[tau - 1] * f[tau - 1] + (double) f[W - tau] * f[W - tau];
                    nsdf[(size_t) tau] = m > 1.0e-12 ? (float) (2.0 * buf[(size_t) tau] * scale / m) : 0.0f;
                }
                // MPM peak picking: maxima of positive lobes, first one >= 0.9 x the highest
                std::vector<std::pair<int, float>> peaks;
                int tau = 1;
                while (tau < lagMax && nsdf[(size_t) tau] > 0.0f) ++tau;     // leave the zero-lag lobe
                while (tau < lagMax)
                {
                    while (tau < lagMax && nsdf[(size_t) tau] <= 0.0f) ++tau;
                    int best = -1; float bv = 0.0f;
                    while (tau < lagMax && nsdf[(size_t) tau] > 0.0f) { if (nsdf[(size_t) tau] > bv) { bv = nsdf[(size_t) tau]; best = tau; } ++tau; }
                    if (best >= lagMin) peaks.push_back ({ best, bv });
                }
                float top = 0.0f; for (auto& p : peaks) top = std::max (top, p.second);
                for (auto& [t, v] : peaks)
                    if (v >= 0.9f * top)
                    {
                        float lag = (float) t;
                        const float a = nsdf[(size_t) t - 1], b = nsdf[(size_t) t], c = nsdf[(size_t) t + 1];
                        const float den = a - 2.0f * b + c;
                        if (std::abs (den) > 1.0e-9f) lag += std::clamp (0.5f * (a - c) / den, -0.5f, 0.5f);
                        fr.hz = (float) (sr / lag); fr.clarity = v;
                        // octave check: a strong 2nd harmonic can out-correlate the fundamental. If the odd
                        // harmonics of f/2 (f/2 and 1.5 f) stand well above the noise between them, f/2 it is.
                        if (fr.hz / 2.0f >= 70.0f)
                        {
                            std::fill (spec.begin(), spec.end(), 0.0f);
                            for (int j = 0; j < W; ++j) spec[(size_t) j] = f[j] * hann[(size_t) j];
                            fft.performRealOnlyForwardTransform (spec.data());
                            const float h = fr.hz / 2.0f;
                            const float odd = std::min (powerAt (h), powerAt (3.0f * h));
                            const float gaps = std::max ({ powerAt (0.5f * h), powerAt (1.5f * h), powerAt (2.5f * h) });
                            if (odd > gaps + 15.0f && odd > powerAt (2.0f * h) - 35.0f) fr.hz = h;
                        }
                        break;
                    }
            }
            out.push_back (fr);
        }
        return out;
    }

    /** Level above which a frame counts as part of the performance (file's loud level - 35 dB). */
    float activeThreshold (const std::vector<RefFrame>& r)
    {
        std::vector<float> l; for (auto& f : r) if (f.rmsDb > -100.0f) l.push_back (f.rmsDb);
        if (l.empty()) return -60.0f;
        std::sort (l.begin(), l.end());
        return std::max (-65.0f, l[(size_t) (0.95 * (double) (l.size() - 1))] - 35.0f);
    }

    bool clearlyVoiced (const RefFrame& f, float thr) { return f.hz > 0.0f && f.clarity > 0.9f && f.rmsDb > thr; }

    /** A reference frame to trust: clearly voiced and within 30 cent of the median of its +-20 ms neighbours. */
    bool stableRef (const std::vector<RefFrame>& r, size_t i, float thr)
    {
        if (i >= r.size() || ! clearlyVoiced (r[i], thr)) return false;
        std::vector<float> n;
        for (size_t j = i >= 4 ? i - 4 : 0; j <= std::min (r.size() - 1, i + 4); ++j) if (r[j].hz > 0.0f) n.push_back (r[j].hz);
        if (n.size() < 7) return false;
        std::sort (n.begin(), n.end());
        return std::abs (centsOff (r[i].hz, n[n.size() / 2])) < 30.0f;
    }

    const RefFrame* refAt (const std::vector<RefFrame>& r, int64_t t, double sr)
    {
        if (r.empty()) return nullptr;
        const int64_t hop = (int64_t) std::lround (sr * 0.005);
        const int64_t i = (t - r.front().centre + hop / 2) / hop;
        return i >= 0 && i < (int64_t) r.size() ? &r[(size_t) i] : nullptr;
    }

    float percentile (std::vector<float> v, double p)
    {
        if (v.empty()) return 0.0f;
        std::sort (v.begin(), v.end());
        return v[(size_t) std::clamp (p * (double) (v.size() - 1), 0.0, (double) v.size() - 1.0)];
    }

    /** Deviation from the nearest note of a scale, over clearly voiced frames. */
    struct Intonation { float within = 0.0f, medianAbs = 0.0f; int frames = 0; };
    Intonation intonation (const std::vector<RefFrame>& r, float thr, const Scale& sc, float tol)
    {
        std::vector<float> d; int in = 0;
        for (auto& f : r)
            if (clearlyVoiced (f, thr))
            {
                const float m = hzToMidi (f.hz);
                const float dev = 100.0f * (m - (float) sc.nearest (m));
                d.push_back (std::abs (dev));
                in += std::abs (dev) <= tol ? 1 : 0;
            }
        Intonation res; res.frames = (int) d.size();
        if (! d.empty()) { res.within = (float) in / (float) d.size(); res.medianAbs = percentile (d, 0.5); }
        return res;
    }

    /** Median deviation of the note centre (120 ms moving average of fully voiced stretches) from a scale. */
    float centreDeviation (const std::vector<RefFrame>& r, float thr, const Scale& sc)
    {
        std::vector<float> d;
        for (size_t i = 12; i + 12 < r.size(); ++i)
        {
            bool ok = true; double s = 0;
            for (size_t j = i - 12; j <= i + 12; ++j) { if (! clearlyVoiced (r[j], thr)) { ok = false; break; } s += hzToMidi (r[j].hz); }
            if (! ok) continue;
            const float m = (float) (s / 25.0);
            d.push_back (std::abs (100.0f * (m - (float) sc.nearest (m))));
        }
        return percentile (d, 0.5);
    }

    /** Median distance of the pitch from its 120 ms moving average (vibrato and other movement), cent.
        A median, so a few octave errors in the reference cannot dominate it. */
    float wobble (const std::vector<RefFrame>& r, float thr)
    {
        std::vector<float> d;
        for (size_t i = 12; i + 12 < r.size(); ++i)
        {
            bool ok = true; double s = 0;
            for (size_t j = i - 12; j <= i + 12; ++j) { if (! clearlyVoiced (r[j], thr)) { ok = false; break; } s += hzToMidi (r[j].hz); }
            if (! ok) continue;
            d.push_back ((float) std::abs (100.0 * (hzToMidi (r[i].hz) - s / 25.0)));
        }
        return percentile (d, 0.5);
    }

    std::vector<float> runStage (const PitchParams& p, const std::vector<float>& x, double sr, int& latency, std::vector<float>* right = nullptr)
    {
        PitchStage st; st.prepare (sr, 512);
        std::vector<float> L = x, R = x;
        for (size_t pos = 0; pos < x.size(); pos += 512)
            st.process (L.data() + pos, R.data() + pos, (int) std::min<size_t> (512, x.size() - pos), p);
        latency = st.getLatency();
        if (right) *right = R;
        return L;
    }

    /** Removes 'lat' samples from the front (pads the end with silence). */
    std::vector<float> align (const std::vector<float>& y, int lat)
    {
        std::vector<float> a (y.size(), 0.0f);
        for (size_t i = (size_t) lat; i < y.size(); ++i) a[i - (size_t) lat] = y[i];
        return a;
    }

    /** Short-time energy above 9 kHz: share of 5 ms frames where the output has >10 dB more than the input. */
    float clickShare (const std::vector<float>& in, const std::vector<float>& out, double sr)
    {
        Biquad h1, h2, g1, g2;
        h1.set (Biquad::HighPass, sr, 9000.0, 0.54); h2.set (Biquad::HighPass, sr, 9000.0, 1.31);
        g1.set (Biquad::HighPass, sr, 9000.0, 0.54); g2.set (Biquad::HighPass, sr, 9000.0, 1.31);
        const int hop = (int) (sr * 0.005);
        int bad = 0, total = 0;
        double ei = 0, eo = 0;
        for (size_t i = 0; i < std::min (in.size(), out.size()); ++i)
        {
            const float a = h2.process (h1.process (in[i])), b = g2.process (g1.process (out[i]));
            ei += a * a; eo += b * b;
            if ((int) (i % (size_t) hop) == hop - 1)
            {
                const float di = powToDb ((float) (ei / hop)), dout = powToDb ((float) (eo / hop));
                if (dout > -70.0f) { ++total; bad += dout > di + 10.0f ? 1 : 0; }
                ei = eo = 0;
            }
        }
        return total ? (float) bad / (float) total : 0.0f;
    }

    std::unique_ptr<GalderProcessor> makeProcSC (double sr, int block)
    {
        auto p = std::make_unique<GalderProcessor>();
        auto layout = p->getBusesLayout();
        layout.inputBuses.getReference (0) = juce::AudioChannelSet::stereo();
        layout.outputBuses.getReference (0) = juce::AudioChannelSet::stereo();
        if (layout.inputBuses.size() > 1) layout.inputBuses.getReference (1) = juce::AudioChannelSet::stereo();
        p->setBusesLayout (layout);
        p->setRateAndBufferSizeDetails (sr, block);
        p->prepareToPlay (sr, block);
        return p;
    }

    /** Runs vocal (+ optional music on the sidechain) through the processor; 'after' is called per block. */
    template <typename After>
    void runFull (GalderProcessor& p, const std::vector<float>& in, const std::vector<float>* music, int block,
                  std::vector<float>& L, std::vector<float>& R, After&& after)
    {
        L.assign (in.size(), 0.0f); R.assign (in.size(), 0.0f);
        const int chans = p.getTotalNumInputChannels();
        juce::AudioBuffer<float> buf (std::max (chans, 2), block);
        juce::MidiBuffer midi;
        for (size_t pos = 0; pos < in.size(); pos += (size_t) block)
        {
            const int n = (int) std::min<size_t> ((size_t) block, in.size() - pos);
            buf.setSize (std::max (chans, 2), n, false, false, true);
            buf.clear();
            for (int i = 0; i < n; ++i)
            {
                buf.setSample (0, i, in[pos + (size_t) i]); buf.setSample (1, i, in[pos + (size_t) i]);
                if (music && chans >= 4) { const float m = pos + (size_t) i < music->size() ? (*music)[pos + (size_t) i] : 0.0f; buf.setSample (2, i, m); buf.setSample (3, i, m); }
            }
            p.processBlock (buf, midi);
            for (int i = 0; i < n; ++i) { L[pos + (size_t) i] = buf.getSample (0, i); R[pos + (size_t) i] = buf.getSample (1, i); }
            after (pos, n);
        }
    }

    juce::String fileSafe (juce::String s) { return s.replaceCharacters (" /:()'", "______"); }

    /** Dynamics of a signal over the input's active stretches: 400 ms RMS range (p95 - p10) and median crest. */
    struct Dyn { float rangeDb = 0.0f, crestDb = 0.0f, levelDb = -100.0f; };
    Dyn dynamicsOf (const std::vector<float>& y, const std::vector<float>& x, double sr, float activeDb)
    {
        const size_t w = (size_t) (sr * 0.4);
        std::vector<float> lv, cr;
        for (size_t i = 0; i + w < std::min (x.size(), y.size()); i += w / 2)
        {
            if (rmsDb (x, i, i + w) < activeDb) continue;
            const float r = rmsDb (y, i, i + w);
            lv.push_back (r);
            float pk = 0; for (size_t j = i; j < i + w; ++j) pk = std::max (pk, std::abs (y[j]));
            cr.push_back (gainToDb (pk) - r);
        }
        Dyn d;
        if (lv.size() > 4) { d.rangeDb = percentile (lv, 0.95) - percentile (lv, 0.10); d.crestDb = percentile (cr, 0.5); d.levelDb = percentile (lv, 0.5); }
        return d;
    }

    struct PresetDyn { juce::String name; float grDb; Dyn in, out; float gainDb; };
    std::vector<PresetDyn> lastPresetDyn;

    /** How hard every factory preset compresses this recording (spatial effects off, so only dynamics count). */
    void compressionReport (const Recording& rec, float gainDb)
    {
        const double sr = rec.sr;
        std::vector<float> x = rec.mono;
        for (auto& v : x) v *= dbToGain (gainDb);
        const std::vector<float> part (x.begin(), x.begin() + (std::ptrdiff_t) std::min (x.size(), (size_t) (sr * 40)));
        const float act = rmsDb (part, 0, part.size()) - 6.0f;
        const auto dIn = dynamicsOf (part, part, sr, act);
        printf ("\n  kompresjon, %s %+.0f dB inn: dynamikk %.1f dB, crest %.1f dB, nivå %.1f dB\n", rec.name.toRawUTF8(), gainDb, dIn.rangeDb, dIn.crestDb, dIn.levelDb);
        printf ("    %-34s %6s %6s %6s %6s %6s %6s | %6s %6s %6s\n", "preset", "K1", "K2", "Serie", "(C)", "Lim", "Sum", "dyn", "crest", "nivå");
        auto p = makeProc (sr, 256);
        auto measure = [&] (const juce::String& name)
        {
            set (*p, "dl_on", 0.0f); set (*p, "rv_on", 0.0f); set (*p, "dm_on", 0.0f); set (*p, "hm_on", 0.0f);
            p->reset();
            std::vector<float> L, R;
            std::array<double, 4> sum {}; int nAct = 0; double sumC = 0, sumHeat = 0;
            runFull (*p, part, nullptr, 256, L, R, [&] (size_t pos, int n)
            {
                if (pos < (size_t) sr || rmsDb (part, pos, pos + (size_t) n) < act) return;
                ++nAct;
                sum[0] -= p->isModuleOn (ModComp1) ? p->comp1.grDb.load() : 0.0f;
                sum[1] -= p->isModuleOn (ModComp2) ? p->comp2.grDb.load() : 0.0f;
                sum[2] -= p->isModuleOn (ModSerial) ? p->serial.grDb.load() : 0.0f;
                sumC   -= p->isModuleOn (ModSerial) ? p->serial.stageGr[2].load() : 0.0f;
                sum[3] -= p->limiter.grDb.load();
                if (p->isModuleOn (ModSaturation)) { const float h = p->saturation.heat.load() * get (*p, "sa_mix") / 100.0f; sumHeat += (double) h * h; }
            });
            const int lat = p->getCurrentLatency();
            const auto dOut = dynamicsOf (align (L, lat), part, sr, act);
            auto avg = [&] (double v) { return nAct ? (float) (v / nAct) : 0.0f; };
            juce::ignoreUnused (sumHeat);
            // saturation: what the preset's curve and exciter add, against the same module run linearly
            // (drive -40 dB, no air: same filters and latency), on the dry vocal, during singing
            float heatDb = -99.0f;
            if (p->isModuleOn (ModSaturation))
            {
                SatParams sp { (int) get (*p, "sa_mode"), get (*p, "sa_drive"), get (*p, "sa_tone"), get (*p, "sa_mix") * 0.01f, get (*p, "sa_air") * 0.01f, 0.0f };
                SatParams lin = sp; lin.driveDb = -40.0f; lin.air = 0.0f;
                auto runSat = [&] (const SatParams& q)
                {
                    Saturation sat; sat.prepare (sr, 256);
                    std::vector<float> y = part;
                    for (size_t pos = 0; pos < y.size(); pos += 256)
                        sat.process (y.data() + pos, nullptr, (int) std::min<size_t> (256, y.size() - pos), true, q);
                    return y;
                };
                const auto a = runSat (sp), b = runSat (lin);
                double ed = 0, es = 0;
                const size_t w = (size_t) (sr * 0.05);
                for (size_t i = (size_t) sr; i + w < part.size(); i += w)
                {
                    if (rmsDb (part, i, i + w) < act) continue;
                    for (size_t j = i; j < i + w; ++j) { ed += (double) (a[j] - b[j]) * (a[j] - b[j]); es += (double) b[j] * b[j]; }
                }
                if (es > 0) heatDb = powToDb ((float) (ed / es));
            }
            printf ("    %-34s %6.1f %6.1f %6.1f %6.1f %6.1f %6.1f | %6.1f %6.1f %6.1f | metn %6.1f dB\n", name.toRawUTF8(),
                    avg (sum[0]), avg (sum[1]), avg (sum[2]), avg (sumC), avg (sum[3]), avg (sum[0] + sum[1] + sum[2] + sum[3]),
                    dOut.rangeDb, dOut.crestDb, dOut.levelDb, heatDb);
            lastPresetDyn.push_back ({ name, avg (sum[0] + sum[1] + sum[2] + sum[3]), dIn, dOut, gainDb });
        };
        for (int i = 0; i < p->presets->getNumFactoryPresets(); ++i)
        {
            p->setCurrentProgram (i);
            measure (p->getProgramName (i));
        }
        // the assistant's chains (its input gain brings the vocal to a fixed working level first)
        const auto a = analyse (part.data(), (int) part.size(), nullptr, sr);
        const auto styles = styleNames();
        for (int st = 0; st < styles.size(); ++st)
        {
            p->setCurrentProgram (0);
            p->applySuggestion (suggest (a, st, 0.6f, 2));
            measure (u8s ("Assistent: ") + styles[st]);
        }
    }

    void testRealVocals (const juce::StringArray& files, const juce::String& musicFile, const juce::File& outDir)
    {
        outDir.createDirectory();
        Recording music; bool haveMusic = musicFile.isNotEmpty() && loadRecording (juce::File (musicFile), music, 60.0);
        struct KeyInfo { juce::String folder, name; int key, scale; float conf; bool wet; };
        std::vector<KeyInfo> keys;

        if (std::getenv ("GALDER_SERIAL_SWEEP"))
        {
            for (auto& path : files)
            {
                Recording rec;
                if (! loadRecording (juce::File (path), rec, 40.0)) continue;
                const float act = rmsDb (rec.mono, 0, rec.mono.size()) - 6.0f;
                printf ("%s\n", rec.name.toRawUTF8());
                for (float bal : { 0.0f })
                {
                    printf ("  balanse %+.1f:", bal);
                    for (float amt : { 0.0f, 0.4f, 0.7f, 1.0f })
                    {
                        SerialCompressor sc; sc.prepare (rec.sr);
                        auto x = rec.mono;
                        double sum = 0; int n = 0;
                        for (size_t pos = 0; pos < x.size(); pos += 256)
                        {
                            const int len = (int) std::min<size_t> (256, x.size() - pos);
                            const float lv = rmsDb (x, pos, pos + (size_t) len);
                            sc.process (x.data() + pos, nullptr, len, { amt, bal, 0.3f, 1.0f, 0.0f });
                            if (pos > (size_t) rec.sr && lv > act) { sum -= sc.grDb.load(); ++n; }
                        }
                        const auto d = dynamicsOf (x, rec.mono, rec.sr, act);
                        // slope of (out - in) against in, over 400 ms windows: -0.5 = halves the level differences
                        double sx = 0, sy = 0, sxx = 0, sxy = 0; int m = 0;
                        const size_t w = (size_t) (rec.sr * 0.4);
                        for (size_t i = 0; i + w < x.size(); i += w / 2)
                        {
                            const double li = rmsDb (rec.mono, i, i + w); if (li < act) continue;
                            const double dl = rmsDb (x, i, i + w) - li;
                            sx += li; sy += dl; sxx += li * li; sxy += li * dl; ++m;
                        }
                        const double slope = (m * sxy - sx * sy) / std::max (1.0e-9, m * sxx - sx * sx);
                        printf ("  %3.0f%%: %4.1f dB (dyn %.1f, helning %+.2f)", amt * 100, (float) (sum / std::max (1, n)), d.rangeDb, slope);
                    }
                    printf ("\n");
                }
            }
            return;
        }
        if (std::getenv ("GALDER_SHIFTSTATS"))   // what the correction does with "Tonekorreksjon: Naturlig" (C major)
        {
            for (auto& path : files)
            {
                Recording rec;
                if (! loadRecording (juce::File (path), rec, 600.0)) continue;
                const double sr = rec.sr; const auto& x = rec.mono;
                PitchParams p; p.pitchOn = true; p.key = 0; p.scale = Major; p.amount = 0.7f; p.speedMs = 80; p.humanize = 0.5f; p.vibrato = 1.0f;
                if (auto* k = std::getenv ("GALDER_KEY")) p.key = juce::String (k).getIntValue();
                if (auto* sc = std::getenv ("GALDER_SCALE")) p.scale = juce::String (sc).getIntValue();
                if (std::getenv ("GALDER_DEFAULTS")) { p.scale = Chromatic; p.amount = 0.8f; p.speedMs = 25; p.humanize = 0.3f; p.vibrato = 1.0f; }
                PitchStage st; st.prepare (sr, 512);
                std::vector<float> sh; int flips = 0, lastT = -1, big = 0; double lastPrint = -1;
                const int hop = 240;
                for (size_t pos = 0; pos < x.size(); pos += 512)
                {
                    const int n = (int) std::min<size_t> (512, x.size() - pos);
                    std::vector<float> L (x.begin() + (std::ptrdiff_t) pos, x.begin() + (std::ptrdiff_t) (pos + (size_t) n)), R = L;
                    st.process (L.data(), R.data(), n, p);
                    for (int i = 0; i < n; i += hop)
                    {
                        const int64_t t = (int64_t) (pos + (size_t) i) - 2000;
                        if (t < 0) continue;
                        const auto& c = st.debugCorrAt (t);
                        if (! c.voiced) { lastT = -1; continue; }
                        sh.push_back (std::abs (c.leadShift));
                        if (lastT >= 0 && c.targetNote != lastT && std::abs (c.midiIn - (float) c.targetNote) < 0.9f) ++flips;
                        lastT = c.targetNote;
                        if (std::abs (c.leadShift) > 0.6f)
                        {
                            ++big;
                            if ((double) t / sr - lastPrint > 0.3) { printf ("    %7.2f s: inn %.2f (midi), mål %d, skift %+.2f st\n", (double) t / sr, c.midiIn, c.targetNote, c.leadShift); lastPrint = (double) t / sr; }
                        }
                    }
                }
                printf ("%s: skift median %.2f st, 90 %% %.2f st, 99 %% %.2f st; %.1f %% av stemte rammer flyttes > 0.6 st; %d målbytter\n", rec.name.toRawUTF8(),
                        percentile (sh, 0.5), percentile (sh, 0.9), percentile (sh, 0.99), 100.0 * big / std::max<size_t> (1, sh.size()), flips);
            }
            return;
        }
        if (std::getenv ("GALDER_DIMTEST"))
        {
            for (auto& path : files)
            {
                Recording rec;
                if (! loadRecording (juce::File (path), rec, 30.0)) continue;
                const double sr = rec.sr; const auto& x = rec.mono;
                printf ("%s\n", rec.name.toRawUTF8());
                for (int mode = 0; mode < 4; ++mode)
                {
                    printf ("  type %d:", mode);
                    for (float amt : { 0.3f, 0.6f, 1.0f })
                    {
                        Dimension d; d.prepare (sr, 512);
                        std::vector<float> L = x, R = x;
                        for (size_t pos = 0; pos < x.size(); pos += 512)
                        {
                            const int n = (int) std::min<size_t> (512, x.size() - pos);
                            d.process (L.data() + pos, R.data() + pos, n, true, { mode, amt, 0.8f, 0.5f, 0.6f, 250.0f });
                        }
                        double em = 0, es = 0, ed = 0, ex = 0;
                        for (size_t i = (size_t) sr; i < x.size(); ++i)
                        {
                            const double m = 0.5 * (L[i] + R[i]), sd = 0.5 * (L[i] - R[i]);
                            em += m * m; es += sd * sd; ed += (m - x[i]) * (m - x[i]); ex += (double) x[i] * x[i];
                        }
                        printf ("  %3.0f %%: side %5.1f dB, midtendring %5.1f dB", amt * 100, powToDb ((float) (es / em)), powToDb ((float) (ed / ex)));
                    }
                    printf ("\n");
                }
                // whole plug-in, stereo, preset + Dimension on
                for (float amt : { 0.0f, 30.0f, 60.0f, 100.0f })
                {
                    auto p = makeProc (sr, 512);
                    p->setCurrentProgram (13);
                    set (*p, "dm_on", amt > 0 ? 1.0f : 0.0f); set (*p, "dm_amount", amt);
                    p->reset();
                    std::vector<float> L, R;
                    runFull (*p, x, nullptr, 512, L, R, [] (size_t, int) {});
                    double em = 0, es = 0;
                    for (size_t i = (size_t) sr; i < x.size(); ++i) { const double m = 0.5 * (L[i] + R[i]), sd = 0.5 * (L[i] - R[i]); em += m * m; es += sd * sd; }
                    printf ("  plugin (%s), Dimensjon %3.0f %%: side %5.1f dB under midt\n", p->getProgramName (13).toRawUTF8(), amt, -powToDb ((float) (es / em)));
                }
            }
            return;
        }
        if (std::getenv ("GALDER_SATCURVE"))
        {
            for (auto& path : files)
            {
                Recording rec;
                if (! loadRecording (juce::File (path), rec, 30.0)) continue;
                const double sr = rec.sr; const auto& x = rec.mono;
                const float act = rmsDb (x, 0, x.size()) - 6.0f;
                auto runSat = [&] (const SatParams& q)
                {
                    Saturation sat; sat.prepare (sr, 256);
                    std::vector<float> y = x;
                    for (size_t pos = 0; pos < y.size(); pos += 256)
                        sat.process (y.data() + pos, nullptr, (int) std::min<size_t> (256, y.size() - pos), true, q);
                    return y;
                };
                printf ("%s\n", rec.name.toRawUTF8());
                for (int mode = 0; mode < 6; ++mode)
                {
                    SatParams lin { mode, -40.0f, 0.0f, 1.0f, 0.0f, 0.0f };
                    const auto b = runSat (lin);
                    printf ("  type %d:", mode);
                    for (float d : { -6.0f, 0.0f, 3.0f, 6.0f, 12.0f })
                    {
                        SatParams q = lin; q.driveDb = d;
                        const auto a = runSat (q);
                        double ed = 0, es = 0; const size_t w = (size_t) (sr * 0.05);
                        for (size_t i = (size_t) sr; i + w < x.size(); i += w)
                        {
                            if (rmsDb (x, i, i + w) < act) continue;
                            for (size_t j = i; j < i + w; ++j) { ed += (double) (a[j] - b[j]) * (a[j] - b[j]); es += (double) b[j] * b[j]; }
                        }
                        printf ("  %+3.0f dB: %6.1f", d, powToDb ((float) (ed / es)));
                    }
                    SatParams q = lin; q.driveDb = -40.0f; q.air = 0.3f;
                    const auto a = runSat (q);
                    double ed = 0, es = 0;
                    for (size_t j = (size_t) sr; j < x.size(); ++j) { ed += (double) (a[j] - b[j]) * (a[j] - b[j]); es += (double) b[j] * b[j]; }
                    printf ("  | luft 30 %%: %6.1f\n", powToDb ((float) (ed / es)));
                }
            }
            return;
        }
        if (auto* win = std::getenv ("GALDER_CLICKDIAG"))   // "t0,t1": pitch stage only, what happens at each click
        {
            const auto parts = juce::StringArray::fromTokens (win, ",", "");
            const double t0 = parts[0].getDoubleValue(), t1 = parts[1].getDoubleValue();
            for (auto& path : files)
            {
                Recording rec;
                if (! loadRecording (juce::File (path), rec, 600.0)) continue;
                const double sr = rec.sr;
                const auto& x = rec.mono;
                PitchParams p; p.pitchOn = true; p.key = 0; p.scale = Major; p.amount = 0.7f; p.speedMs = 80; p.humanize = 0.5f; p.vibrato = 1.0f;
                if (auto* k = std::getenv ("GALDER_KEY")) p.key = juce::String (k).getIntValue();
                PitchStage st; st.prepare (sr, 512);
                const int lat = st.getLatency();
                std::vector<float> y (x.size()), shift (x.size()), hz (x.size());
                std::vector<char> vo (x.size());
                for (size_t pos = 0; pos < x.size(); pos += 512)
                {
                    const int n = (int) std::min<size_t> (512, x.size() - pos);
                    std::vector<float> L (x.begin() + (std::ptrdiff_t) pos, x.begin() + (std::ptrdiff_t) (pos + (size_t) n)), R = L;
                    const int before = st.debugLead().debugTrunc;
                    st.process (L.data(), R.data(), n, p);
                    if (st.debugLead().debugTrunc != before && std::getenv ("GALDER_TRUNC"))
                        printf ("  avkuttet korn ved %.3f s (ut), %d totalt, maks %lld samples\n", (double) (st.debugLead().debugTruncAt - lat) / sr, st.debugLead().debugTrunc, (long long) st.debugLead().debugTruncMax);
                    for (int i = 0; i < n; ++i)
                    {
                        y[pos + (size_t) i] = L[(size_t) i];
                        const int64_t tin = (int64_t) (pos + (size_t) i) - lat;   // input time being output now
                        const auto& c = st.debugCorrAt (std::max<int64_t> (0, tin));
                        shift[pos + (size_t) i] = c.leadShift; vo[pos + (size_t) i] = c.voiced ? 1 : 0; hz[pos + (size_t) i] = c.midiIn;
                    }
                }
                const auto ya = align (y, lat);
                if (auto* mk = std::getenv ("GALDER_MARKS"))   // "t0,t1": print the analysis marks (re-run to that point)
                {
                    const auto mp = juce::StringArray::fromTokens (mk, ",", "");
                    const double m0 = mp[0].getDoubleValue(), m1 = mp[1].getDoubleValue();
                    PitchStage s2; s2.prepare (sr, 512);
                    const size_t stop = std::min (x.size(), (size_t) ((m1 + 0.3) * sr));
                    for (size_t pos = 0; pos < stop; pos += 512)
                    {
                        const int n = (int) std::min<size_t> (512, stop - pos);
                        std::vector<float> L (x.begin() + (std::ptrdiff_t) pos, x.begin() + (std::ptrdiff_t) (pos + (size_t) n)), R = L;
                        s2.process (L.data(), R.data(), n, p);
                    }
                    const auto& src = s2.debugSource();
                    int64_t prev = -1;
                    for (int i = src.getMarkWrite() - 1000; i < src.getMarkWrite(); ++i)
                    {
                        if (! src.markValid (i)) continue;
                        const auto& m = src.mark (i);
                        const double t = (double) m.pos / sr;
                        if (t >= m0 && t <= m1)
                        {
                            const auto& fr = s2.debugTracker().frameAt (m.pos);
                            printf ("  mark %8.4f s  periode %6.1f  avstand %5lld  stemt %d  tracker %.1f Hz %d\n", t, m.period, (long long) (prev >= 0 ? m.pos - prev : 0), m.voiced ? 1 : 0, fr.hz, fr.voiced ? 1 : 0);
                        }
                        prev = m.pos;
                    }
                }
                if (auto* wv = std::getenv ("GALDER_WAVE"))   // sample dump around the strongest HF burst near t
                {
                    const size_t c = (size_t) (juce::String (wv).getDoubleValue() * sr);
                    Biquad q1, q2; q1.set (Biquad::HighPass, sr, 9000.0, 0.54); q2.set (Biquad::HighPass, sr, 9000.0, 1.31);
                    std::vector<float> hfo (x.size());
                    for (size_t i = c - 4800; i < c + 4800; ++i) hfo[i] = q2.process (q1.process (ya[i]));
                    size_t pk = c; for (size_t i = c - 2400; i < c + 2400; ++i) if (std::abs (hfo[i]) > std::abs (hfo[pk])) pk = i;
                    printf ("toppen ved %.5f s (utgangsindeks %zu, med latens %zu)\n", (double) pk / sr, pk, pk + (size_t) lat);
                    for (size_t i = pk - 40; i < pk + 40; ++i)
                        printf ("  %zu  inn %+.4f  ut %+.4f  diff %+.4f  hf %+.5f\n", i, x[i], ya[i], ya[i] - x[i], hfo[i]);
                }
                // 1 ms frames of energy above 9 kHz
                Biquad h1, h2, g1, g2;
                h1.set (Biquad::HighPass, sr, 9000.0, 0.54); h2.set (Biquad::HighPass, sr, 9000.0, 1.31);
                g1.set (Biquad::HighPass, sr, 9000.0, 0.54); g2.set (Biquad::HighPass, sr, 9000.0, 1.31);
                const int hop = (int) (sr * 0.001);
                double ei = 0, eo = 0;
                for (size_t i = 0; i < x.size(); ++i)
                {
                    const float a = h2.process (h1.process (x[i])), b = g2.process (g1.process (ya[i]));
                    ei += a * a; eo += b * b;
                    if ((int) (i % (size_t) hop) == hop - 1)
                    {
                        const double t = (double) i / sr;
                        const float di = powToDb ((float) (ei / hop)), dout = powToDb ((float) (eo / hop));
                        if (t >= t0 && t <= t1 && dout > -70.0f && dout > di + 10.0f)
                        {
                            const size_t o = i + (size_t) lat;   // index in the unaligned output where it was made
                            printf ("%8.3f s  hf ut %.1f inn %.1f | inn-nivå %.1f dB, stemt %d, midi %.2f, shift %+.3f  (shift 10 ms før %+.3f, etter %+.3f, stemt før %d etter %d)\n",
                                    t, dout, di, rmsDb (x, i - (size_t) hop * 5, i + (size_t) hop * 5), vo[std::min (o, x.size() - 1)], hz[std::min (o, x.size() - 1)], shift[std::min (o, x.size() - 1)],
                                    shift[std::min (o - 480, x.size() - 1)], shift[std::min (o + 480, x.size() - 1)], vo[std::min (o - 480, x.size() - 1)], vo[std::min (o + 480, x.size() - 1)]);
                        }
                        ei = eo = 0;
                    }
                }
                writeWav (outDir.getChildFile (fileSafe (rec.name) + "_klikkdiag.wav"), ya, nullptr, sr);
            }
            return;
        }
        if (auto* want = std::getenv ("GALDER_CLICKSCAN"))
        {
            // where does a preset add clicks? 5 ms frames whose energy above 9 kHz jumps well above the input's
            for (auto& path : files)
            {
                Recording rec;
                if (! loadRecording (juce::File (path), rec, 600.0)) continue;
                const double sr = rec.sr;
                for (int block : { 512 })
                {
                    auto p = makeProc (sr, block);
                    int prog = -1;
                    for (int i = 0; i < p->presets->getNumFactoryPresets(); ++i)
                        if (p->getProgramName (i).containsIgnoreCase (want)) { prog = i; break; }
                    if (prog < 0) { printf ("fant ikke preset %s\n", want); return; }
                    p->setCurrentProgram (prog);
                    if (auto* extra = std::getenv ("GALDER_SCAN_SET"))   // e.g. "pt_on=0,sc_on=0"
                        for (auto& kv : juce::StringArray::fromTokens (extra, ",", ""))
                            set (*p, kv.upToFirstOccurrenceOf ("=", false, false), kv.fromFirstOccurrenceOf ("=", false, false).getFloatValue());
                    p->reset();
                    std::vector<float> L, R;
                    runFull (*p, rec.mono, nullptr, block, L, R, [] (size_t, int) {});
                    const auto y = align (L, p->getCurrentLatency());
                    Biquad h1, h2, g1, g2;
                    h1.set (Biquad::HighPass, sr, 9000.0, 0.54); h2.set (Biquad::HighPass, sr, 9000.0, 1.31);
                    g1.set (Biquad::HighPass, sr, 9000.0, 0.54); g2.set (Biquad::HighPass, sr, 9000.0, 1.31);
                    const int hop = (int) (sr * 0.005);
                    double ei = 0, eo = 0; int events = 0; double lastT = -1;
                    printf ("%s, %s, blokk %d:\n", rec.name.toRawUTF8(), p->getProgramName (prog).toRawUTF8(), block);
                    for (size_t i = 0; i < std::min (rec.mono.size(), y.size()); ++i)
                    {
                        const float a = h2.process (h1.process (rec.mono[i])), b = g2.process (g1.process (y[i]));
                        ei += a * a; eo += b * b;
                        if ((int) (i % (size_t) hop) == hop - 1)
                        {
                            const float di = powToDb ((float) (ei / hop)), dout = powToDb ((float) (eo / hop));
                            const double t = (double) i / sr;
                            if (dout > -66.0f && dout > di + 10.0f)
                            {
                                ++events;
                                if (t - lastT > 0.05 && events < 400) printf ("    %7.3f s  hf ut %.1f dB, inn %.1f dB\n", t, dout, di);
                                lastT = t;
                            }
                            ei = eo = 0;
                        }
                    }
                    printf ("  %d rammer med klikk\n", events);
                    if (block == 512) writeWav (outDir.getChildFile (fileSafe (rec.name) + "_klikkscan.wav"), y, nullptr, sr);
                }
            }
            return;
        }
        if (std::getenv ("GALDER_COMP_ONLY"))
        {
            for (auto& path : files)
            {
                Recording rec;
                if (! loadRecording (juce::File (path), rec, 60.0)) continue;
                compressionReport (rec, 0.0f);
                compressionReport (rec, 10.0f);
            }
            return;
        }
        for (auto& path : files)
        {
            Recording rec;
            if (! loadRecording (juce::File (path), rec, 60.0)) { check (false, "Kan lese lydfil", path); continue; }
            const double sr = rec.sr;
            const auto& x = rec.mono;
            printf ("\n== ekte vokal: %s  (%.1f s, %.0f Hz)\n", rec.name.toRawUTF8(), (double) x.size() / sr, sr);
            const auto tag = fileSafe (rec.name);
            // stereo reverb/doubling: no monophonic pitch tool can be judged on it -> pitch checks are info only
            const bool wet = rec.sideDb > -15.0f;
            if (wet) printf ("  våt/behandlet vokal (side %.1f dB under midt): tonehøydekontrollene vises bare som info\n", -rec.sideDb);
            infoOnly = wet;
            writeWav (outDir.getChildFile (tag + "_00_tørr.wav"), x, nullptr, sr);

            const auto ref = refPitch (x, sr);
            const float thr = activeThreshold (ref);
            int clear = 0; for (auto& f : ref) clear += clearlyVoiced (f, thr) ? 1 : 0;
            printf ("  referanse: %d tydelig stemte rammer (%.1f s), aktiv terskel %.1f dB\n", clear, clear * 0.005, thr);
            if (clear < 400) { printf ("  for lite stemt sang – hopper over\n"); continue; }

            // ---- 1. Galder's tracker against the reference
            {
                PitchTracker t; t.prepare (sr);
                int both = 0, gross = 0, octave = 0, recall = 0, stable = 0; std::vector<float> fine;
                for (size_t i = 0; i < x.size(); ++i)
                    if (t.push (x[i]))
                    {
                        const auto& f = t.latest();
                        const auto* r = refAt (ref, f.time, sr);
                        if (r == nullptr) continue;
                        const size_t ri = (size_t) (r - ref.data());
                        if (! stableRef (ref, ri, thr)) continue;
                        ++stable;
                        if (! f.voiced) continue;
                        ++recall; ++both;
                        const float c = centsOff (f.hz, r->hz);
                        if (std::abs (c) > 50.0f) { ++gross; octave += std::abs (std::abs (c) - 1200.0f) < 100.0f ? 1 : 0; }
                        else fine.push_back (std::abs (c));
                    }
                if (auto* dump = std::getenv ("GALDER_DUMP"))
                {
                    juce::String csv ("t;ref;clarity;stable;tracker;voiced\n");
                    PitchTracker t2; t2.prepare (sr);
                    for (size_t i = 0; i < x.size(); ++i)
                        if (t2.push (x[i]))
                        {
                            const auto& f = t2.latest();
                            const auto* r = refAt (ref, f.time, sr);
                            if (r == nullptr) continue;
                            csv << juce::String ((double) f.time / sr, 3) << ";" << r->hz << ";" << r->clarity << ";" << (stableRef (ref, (size_t) (r - ref.data()), thr) ? 1 : 0)
                                << ";" << f.hz << ";" << (f.voiced ? 1 : 0) << "\n";
                        }
                    juce::File (juce::String (dump)).getChildFile (tag + ".csv").replaceWithText (csv);
                }
                const float recallShare = (float) recall / (float) std::max (1, stable);
                const float grossShare = both ? (float) gross / (float) both : 1.0f;
                check (recallShare > 0.90f, "Tracker finner stemt sang", juce::String (recallShare * 100.0f, 1) + " % av referansens stemte rammer");
                check (grossShare < 0.05f, "Tracker enig med referansen (avvik > 50 cent)",
                       juce::String (grossShare * 100.0f, 2) + " % grove feil, " + juce::String (octave) + " oktavfeil, median " + juce::String (percentile (fine, 0.5), 1) + " cent");
            }

            if (std::getenv ("GALDER_TRACKER_ONLY")) { infoOnly = false; continue; }

            // ---- 2. Assistant analysis, cross-checked with the reference
            auto a = analyse (x.data(), (int) x.size(), nullptr, sr);
            {
                { const bool w = infoOnly; infoOnly = false; check (a.valid, "Assistenten analyserer opptaket", juce::String (a.activeSeconds, 1) + " s aktiv"); infoOnly = w; }
                printf ("  analyse: nivå median %.1f dB, topp %.1f, støy %.1f, dynamikk %.1f dB, crest %.1f dB\n", a.medianDb, a.peakDb, a.noiseDb, a.dynRangeDb, a.crestDb);
                printf ("           %s–%s (%s), toneart %s %s (sikkerhet %.2f, %.0f %% av tonene i skalaen), intonasjon %.1f cent, stemt %.0f %%\n",
                        midiName (a.lowMidi).toRawUTF8(), midiName (a.highMidi).toRawUTF8(), voiceTypeName (a.medianMidi).toRawUTF8(),
                        keyNames()[a.key].toRawUTF8(), scaleNames()[a.scale].toRawUTF8(), a.keyConfidence, a.keyShare * 100.0f, a.tuningCents, a.voicedRatio * 100.0f);
                printf ("           s-lyder %.1f dB @ %.0f Hz (andel %.2f), plosiver %.1f/min, pust %.1f/min, rumling %.1f dB\n",
                        a.sibilanceDb, a.sibilanceHz, a.sibilantShare, a.plosivesPerMin, a.breathsPerMin, a.rumbleDb);
                juce::String res; for (auto& r : a.resonances) res << juce::String (r.hz, 0) << " Hz +" << juce::String (r.excessDb, 1) << "  ";
                printf ("           resonanser: %s\n", res.isEmpty() ? "ingen" : res.toRawUTF8());

                std::vector<float> m; for (size_t i = 0; i < ref.size(); ++i) if (stableRef (ref, i, thr)) m.push_back (hzToMidi (ref[i].hz));
                const float lo = percentile (m, 0.05), hi = percentile (m, 0.95);
                check (std::abs (a.lowMidi - lo) < 1.5f && std::abs (a.highMidi - hi) < 1.5f, "Toneomfang stemmer med referansen (5–95 %)",
                       midiName (a.lowMidi) + "–" + midiName (a.highMidi) + " vs " + midiName (lo) + "–" + midiName (hi));

                // the scale that fits the sung notes best (share of frames within 50 cent of a scale note)
                Scale sc; sc.set (a.key, a.scale);
                const auto inKey = intonation (ref, thr, sc, 50.0f);
                float bestShare = 0.0f; juce::String bestName;
                for (int k = 0; k < 12; ++k)
                    for (int mode : { (int) Major, (int) Minor })
                    {
                        Scale t; t.set (k, mode);
                        const auto w = intonation (ref, thr, t, 50.0f).within;
                        if (w > bestShare + 1.0e-4f) { bestShare = w; bestName = keyNames()[k] + " " + scaleNames()[mode]; }
                    }
                check (inKey.within >= bestShare - 0.03f, "Toneart: skalaen passer like godt som den beste",
                       keyNames()[a.key] + " " + scaleNames()[a.scale] + " " + juce::String (inKey.within * 100.0f, 1) + " % vs beste (" + bestName + ") "
                       + juce::String (bestShare * 100.0f, 1) + " %");
                keys.push_back ({ rec.folder, rec.name, a.key, a.scale, a.keyConfidence, wet });

                // noise floor: median level of the pauses (not digital silence, nothing sung)
                std::vector<float> pause;
                const size_t step = (size_t) (sr * 0.05);
                for (size_t i = 0; i + step < x.size(); i += step)
                {
                    const float d = rmsDb (x, i, i + step);
                    const auto* r = refAt (ref, (int64_t) (i + step / 2), sr);
                    if (d > -110.0f && d < thr && (r == nullptr || r->clarity < 0.6f)) pause.push_back (d);
                }
                const float floorRef = percentile (pause, 0.5);
                check (pause.size() < 10 || std::abs (a.noiseDb - floorRef) < 8.0f, "Støygulv stemmer med pausene",
                       juce::String (a.noiseDb, 1) + " vs " + juce::String (floorRef, 1) + " dB");
            }

            // ---- 3. Latency on real audio (pitch stage passes the dry signal at amount 0)
            {
                PitchParams p; p.pitchOn = true; p.amount = 0.0f; p.scale = Chromatic;
                int lat = 0;
                auto y = runStage (p, x, sr, lat);
                // per 100 ms window of clearly sung vocal: the lag with the best normalised correlation
                const int W = (int) (sr * 0.1), range = 800;
                int windows = 0, exact = 0; std::vector<float> sim;
                std::map<int, int> offs;
                for (size_t w0 = (size_t) range; w0 + (size_t) (W + lat + range) < x.size(); w0 += (size_t) W)
                {
                    const auto* r = refAt (ref, (int64_t) w0 + W / 2, sr);
                    if (r == nullptr || ! clearlyVoiced (*r, thr + 10.0f)) continue;
                    int bestLag = 0; double best = -2.0;
                    for (int lag = lat - range; lag <= lat + range; ++lag)
                    {
                        double s = 0, ex = 0, ey = 0;
                        for (int i = 0; i < W; ++i) { const double a = x[w0 + (size_t) i], b = y[w0 + (size_t) (i + lag)]; s += a * b; ex += a * a; ey += b * b; }
                        const double c = s / std::sqrt (ex * ey + 1.0e-30);
                        if (c > best) { best = c; bestLag = lag; }
                        if (lag == lat) sim.push_back ((float) c);
                    }
                    if (std::getenv ("GALDER_DIAG") && std::abs (bestLag - lat) > 2)
                    {
                        // how long has the voice been voiced before this window?
                        int voicedBefore = 0;
                        for (int64_t q = (int64_t) w0; q > 0; q -= (int64_t) (sr * 0.005))
                        {
                            const auto* rq = refAt (ref, q, sr);
                            if (rq == nullptr || rq->clarity < 0.6f) break;
                            ++voicedBefore;
                        }
                        printf ("    fase t=%.2f s: likhet %.2f, beste %+d, stemt i %d ms før\n", (double) w0 / sr, sim.back(), bestLag - lat, voicedBefore * 5);
                    }
                    ++windows; exact += std::abs (bestLag - lat) <= 2 ? 1 : 0;
                    if (std::abs (bestLag - lat) > 2) offs[bestLag - lat]++;
                }
                const float share = windows ? (float) exact / (float) windows : 0.0f;
                juce::String o; int shown = 0; for (auto& [k, v] : offs) if (shown++ < 6) o << k << "x" << v << " ";
                check (share > 0.85f && percentile (sim, 0.5) > 0.95f, "Latens og fase på ekte vokal (0 % korreksjon = forsinket original)",
                       juce::String (share * 100.0f, 1) + " % av " + juce::String (windows) + " vinduer på " + juce::String (lat) + " samples, likhet median "
                       + juce::String (percentile (sim, 0.5), 3) + ", 5 % " + juce::String (percentile (sim, 0.05), 3) + (o.isEmpty() ? "" : ", avvik: " + o));
            }

            // ---- 4. Transposition: measured interval against the reference
            for (float semis : { 3.0f, -5.0f })
            {
                PitchParams p; p.pitchOn = true; p.amount = 0.0f; p.scale = Chromatic; p.shift = semis;
                int lat = 0;
                auto y = align (runStage (p, x, sr, lat), lat);
                const auto ro = refPitch (y, sr);
                std::vector<float> d; int ok = 0;
                for (size_t i = 0; i < std::min (ref.size(), ro.size()); ++i)
                    if (clearlyVoiced (ref[i], thr) && ro[i].hz > 0.0f && ro[i].clarity > 0.8f)
                    {
                        const float c = centsOff (ro[i].hz, ref[i].hz) - semis * 100.0f;
                        d.push_back (c); ok += std::abs (c) < 50.0f ? 1 : 0;
                    }
                const float share = d.empty() ? 0.0f : (float) ok / (float) d.size();
                check (share > 0.90f && std::abs (percentile (d, 0.5)) < 10.0f, "Transponering på ekte vokal",
                       juce::String (semis, 0) + " st: " + juce::String (share * 100.0f, 1) + " % innen 50 cent, median " + juce::String (percentile (d, 0.5), 1) + " cent");
                if (semis > 0) writeWav (outDir.getChildFile (tag + "_01_shift+3.wav"), y, nullptr, sr);
            }

            // ---- 5. Correction: hard (speed 0, no vibrato), chromatic and in the detected key
            for (int mode = 0; mode < 2; ++mode)
            {
                PitchParams p; p.pitchOn = true; p.amount = 1.0f; p.speedMs = 0.0f; p.vibrato = 0.0f; p.humanize = 0.0f;
                p.key = mode == 0 ? 0 : a.key; p.scale = mode == 0 ? Chromatic : a.scale;
                Scale sc; sc.set (p.key, p.scale);
                int lat = 0;
                auto y = align (runStage (p, x, sr, lat), lat);
                const auto ro = refPitch (y, sr);
                const auto before = intonation (ref, thr, sc, 10.0f), after = intonation (ro, thr, sc, 10.0f);
                const juce::String what = mode == 0 ? "kromatisk" : keyNames()[a.key] + " " + scaleNames()[a.scale];
                check (after.within > 0.80f && after.medianAbs < 6.0f, "Hard korreksjon treffer tonene",
                       what + ": innen 10 cent " + juce::String (before.within * 100.0f, 0) + " % -> " + juce::String (after.within * 100.0f, 0)
                       + " %, median " + juce::String (before.medianAbs, 1) + " -> " + juce::String (after.medianAbs, 1) + " cent");
                const float clicks = clickShare (x, y, sr);
                check (clicks < 0.01f, "Korreksjon uten klikk/knitring (energi over 9 kHz)", juce::String (clicks * 100.0f, 2) + " % av rammene");
                if (mode == 1) writeWav (outDir.getChildFile (tag + "_02_hard_korreksjon.wav"), y, nullptr, sr);
            }
            if (std::getenv ("GALDER_DIAG"))
            {
                Scale sc; sc.set (a.key, a.scale);
                for (auto [amt, spd, vib, hum] : std::vector<std::array<float, 4>> { { 0.8f, 25, 1, 0 }, { 0.8f, 25, 1, 0.3f }, { 0.8f, 25, 1, 0.6f }, { 1, 50, 0, 0.3f } })
                {
                    PitchParams p; p.pitchOn = true; p.amount = amt; p.speedMs = spd; p.vibrato = vib; p.humanize = hum; p.key = a.key; p.scale = a.scale;
                    int lat = 0;
                    auto y = align (runStage (p, x, sr, lat), lat);
                    const auto ro = refPitch (y, sr);
                    const auto b0 = intonation (ref, thr, sc, 10.0f), b1 = intonation (ro, thr, sc, 10.0f);
                    printf ("    diag amount %.1f speed %.0f vib %.1f hum %.1f: median %.1f -> %.1f, senter %.1f -> %.1f, vibrato/uro %.1f -> %.1f cent\n", amt, spd, vib, hum,
                            b0.medianAbs, b1.medianAbs, centreDeviation (ref, thr, sc), centreDeviation (ro, thr, sc), wobble (ref, thr), wobble (ro, thr));
                }
            }
            {
                // natural setting: keeps vibrato, so judge on the 'centre' – median deviation must drop
                PitchParams p; p.pitchOn = true; p.amount = 0.8f; p.speedMs = 25.0f; p.vibrato = 1.0f; p.humanize = 0.3f; p.key = a.key; p.scale = a.scale;
                int lat = 0;
                auto y = align (runStage (p, x, sr, lat), lat);
                Scale sc; sc.set (a.key, a.scale);
                const auto ro = refPitch (y, sr);
                // vibrato is kept, so judge the note centres (120 ms average) and that the movement is not amplified
                const float c0 = centreDeviation (ref, thr, sc), c1 = centreDeviation (ro, thr, sc);
                const float w0 = wobble (ref, thr), w1 = wobble (ro, thr);
                check (c1 < 0.95f * c0 && w1 > 0.7f * w0 && w1 < 1.4f * w0, "Naturlig korreksjon: tonesentre nærmere, vibrato beholdt",
                       "senter " + juce::String (c0, 1) + " -> " + juce::String (c1, 1) + " cent, vibrato/uro (median) " + juce::String (w0, 1) + " -> " + juce::String (w1, 1) + " cent");
                writeWav (outDir.getChildFile (tag + "_03_naturlig_korreksjon.wav"), y, nullptr, sr);
            }

            // ---- 6. Harmony: third up in the detected key, isolated by subtracting the delayed dry
            {
                PitchParams p; p.harmOn = true; p.key = a.key; p.scale = a.scale; p.harmHuman = 0.0f; p.harmLevelDb = 0.0f;
                p.voices[0].on = true; p.voices[0].interval = 8; p.voices[0].gainDb = 0.0f;
                int lat = 0;
                auto y = runStage (p, x, sr, lat);
                std::vector<float> h (y.size(), 0.0f);
                for (size_t i = (size_t) lat; i < y.size(); ++i) h[i - (size_t) lat] = y[i] - x[i - (size_t) lat];
                const auto rh = refPitch (h, sr);
                Scale sc; sc.set (a.key, a.scale);
                int ok = 0, n = 0;
                for (size_t i = 0; i < std::min (ref.size(), rh.size()); ++i)
                    if (clearlyVoiced (ref[i], thr) && rh[i].hz > 0.0f && rh[i].clarity > 0.8f)
                    {
                        const float lead = hzToMidi (ref[i].hz);
                        const int want = harmonyNote (sc, sc.nearest (lead), 8);
                        const float got = hzToMidi (rh[i].hz) - (lead - (float) sc.nearest (lead));   // remove the lead's own deviation
                        ++n; ok += std::abs (got - (float) want) < 0.5f ? 1 : 0;
                    }
                const float share = n ? (float) ok / (float) n : 0.0f;
                check (share > 0.85f, "Harmoni: diatonisk ters over ekte vokal", juce::String (share * 100.0f, 1) + " % av rammene på riktig tone");
                std::vector<float> mixL = y;
                writeWav (outDir.getChildFile (tag + "_04_harmoni_ters.wav"), mixL, nullptr, sr);
            }

            infoOnly = false;

            // ---- 7. Full chain with the assistant's suggestion, every style
            {
                std::vector<float> L, R;
                const bool sc = haveMusic && std::abs (music.sr - sr) < 1.0;
                const auto styles = styleNames();
                for (int st = 0; st < styles.size(); ++st)
                {
                    auto p = sc ? makeProcSC (sr, 256) : makeProc (sr, 256);
                    auto s = suggest (sc ? analyse (x.data(), (int) x.size(), music.mono.data(), sr) : a, st, 0.6f, 2);
                    p->applySuggestion (s);
                    float ceiling = 0.0f, limOn = 0.0f, og = 0.0f;
                    for (auto& [id, v] : s.values) { if (id == "lm_ceiling") ceiling = v; if (id == "lm_on") limOn = v; if (id == "out_gain") og = v; }
                    if (limOn < 0.5f) ceiling = 0.0f;
                    ceiling += og;   // the output gain sits after the limiter
                    const auto t0 = juce::Time::getMillisecondCounterHiRes();
                    runFull (*p, x, sc ? &music.mono : nullptr, 256, L, R, [] (size_t, int) {});
                    const double secs = (juce::Time::getMillisecondCounterHiRes() - t0) / 1000.0;
                    const float pk = std::max (peakDb (L), peakDb (R));
                    const float outRms = rmsDb (L, 0, L.size());
                    check (finite (L) && finite (R) && pk <= ceiling + 0.1f, "Assistentkjede på ekte vokal",
                           styles[st] + ": topp " + juce::String (pk, 2) + " dB (tak " + juce::String (ceiling, 1) + "), RMS " + juce::String (outRms, 1)
                           + " dB, " + juce::String (s.values.size()) + " verdier, CPU " + juce::String (secs / ((double) x.size() / sr) * 100.0, 1) + " % av sanntid");
                    if (st == 0 || st == 2 || st == styles.size() - 1)
                        writeWav (outDir.getChildFile (tag + "_1" + juce::String (st) + "_assistent_" + fileSafe (styles[st]) + ".wav"), L, &R, sr);
                    if (st == 0)
                        for (auto& n : s.notes) printf ("    · %s\n", n.toRawUTF8());
                }
            }

            // ---- 8. Cleanup modules on real singing: what do they turn down, and when?
            {
                auto p = makeProc (sr, 256);
                auto s = suggest (a, 0, 0.6f, 2);
                p->applySuggestion (s);
                set (*p, "pt_on", 0.0f); set (*p, "hm_on", 0.0f);                 // keep the modules time-aligned with the input
                set (*p, "br_on", 1.0f); set (*p, "gt_on", 1.0f); set (*p, "ds_on", 1.0f); set (*p, "pl_on", 1.0f);
                // per-block class of the input: sung vowel / sibilant / quiet
                Biquad hf1, hf2; hf1.set (Biquad::HighPass, sr, 4000.0, 0.54); hf2.set (Biquad::HighPass, sr, 4000.0, 1.31);
                std::vector<float> hf (x.size()); for (size_t i = 0; i < x.size(); ++i) hf[i] = hf2.process (hf1.process (x[i]));
                std::vector<float> L, R;
                std::array<std::vector<float>, 4> grVoiced, grSib;   // breath, gate, de-ess, plosive
                const int lat = p->getCurrentLatency();
                juce::ignoreUnused (lat);
                runFull (*p, x, nullptr, 256, L, R, [&] (size_t pos, int n)
                {
                    const auto* r = refAt (ref, (int64_t) pos + n / 2, sr);
                    if (r == nullptr) return;
                    const float all = rmsDb (x, pos, pos + (size_t) n), high = rmsDb (hf, pos, pos + (size_t) n);
                    const std::array<float, 4> gr { p->breath.grDb.load(), p->gate.grDb.load(), p->deesser.grDb.load(), p->plosive.grDb.load() };
                    if (clearlyVoiced (*r, thr) && all > thr + 10.0f && high < all - 15.0f)
                        for (size_t k = 0; k < 4; ++k) grVoiced[k].push_back (gr[k]);
                    else if (r->clarity < 0.6f && all > thr + 5.0f && high > all - 4.0f)
                        for (size_t k = 0; k < 4; ++k) grSib[k].push_back (gr[k]);
                });
                auto mean = [] (const std::vector<float>& v) { double s = 0; for (auto f : v) s += f; return v.empty() ? 0.0f : (float) (s / (double) v.size()); };
                printf ("  %d sunget-blokker, %d s-lyd-blokker\n", (int) grVoiced[0].size(), (int) grSib[0].size());
                check (mean (grVoiced[0]) > -1.0f, "Pustekontroll lar sangen være", juce::String (mean (grVoiced[0]), 2) + " dB i snitt på sunget vokal");
                check (mean (grVoiced[1]) > -1.0f, "Gate lar sangen være", juce::String (mean (grVoiced[1]), 2) + " dB i snitt på sunget vokal");
                check (mean (grVoiced[3]) > -1.0f, "De-plosiv lar sangen være", juce::String (mean (grVoiced[3]), 2) + " dB i snitt på sunget vokal");
                if (grSib[2].size() > 20)
                    check (mean (grSib[2]) < mean (grVoiced[2]) - 2.0f && mean (grVoiced[2]) > -2.0f, "De-esser tar s-lyder, ikke vokaler (ekte vokal)",
                           juce::String (mean (grSib[2]), 1) + " dB på s-lyder vs " + juce::String (mean (grVoiced[2]), 1) + " dB på vokaler");
            }

            // ---- 9. All factory presets on the recording
            {
                auto p = makeProc (sr, 512);
                std::vector<float> L, R;
                int bad = 0; double worst = 0.0;
                const std::vector<float> part (x.begin(), x.begin() + (std::ptrdiff_t) std::min (x.size(), (size_t) (sr * 20)));
                for (int i = 0; i < p->presets->getNumFactoryPresets(); ++i)
                {
                    p->setCurrentProgram (i); p->reset();
                    const auto t0 = juce::Time::getMillisecondCounterHiRes();
                    runFull (*p, part, nullptr, 512, L, R, [] (size_t, int) {});
                    worst = std::max (worst, (juce::Time::getMillisecondCounterHiRes() - t0) / 1000.0 / ((double) part.size() / sr));
                    const float pk = std::max (peakDb (L), peakDb (R));
                    if (! finite (L) || ! finite (R) || pk > 0.0f) { ++bad; printf ("    %s: topp %.2f dB\n", p->getProgramName (i).toRawUTF8(), pk); }
                }
                check (bad == 0, "Alle fabrikkpresets på ekte vokal", juce::String (p->presets->getNumFactoryPresets()) + " presets, tyngste " + juce::String (worst * 100.0, 1) + " % av sanntid");
            }
        }

        // ---- keys of recordings in the same folder (one song) should agree (or be relative major/minor)
        for (size_t i = 0; i < keys.size(); ++i)
            for (size_t j = i + 1; j < keys.size(); ++j)
                if (keys[i].folder == keys[j].folder && ! keys[i].wet && ! keys[j].wet)   // short wet FX clips may use other notes
                {
                    Scale a; a.set (keys[i].key, keys[i].scale);
                    Scale b; b.set (keys[j].key, keys[j].scale);
                    int same = 0; for (int n = 60; n < 72; ++n) same += a.contains (n) == b.contains (n) ? 1 : 0;
                    check (same >= 11, "Samme toneart i samme sang",
                           keys[i].name + ": " + keyNames()[keys[i].key] + " " + scaleNames()[keys[i].scale] + " / " + keys[j].name + ": "
                           + keyNames()[keys[j].key] + " " + scaleNames()[keys[j].scale]);
                }
        printf ("\nLydfiler: %s\n", outDir.getFullPathName().toRawUTF8());
    }
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI init;
    if (argc > 2 && juce::String (argv[1]) == "--screenshot")
    {
        testEditor (juce::String (juce::CharPointer_UTF8 (argv[2])));
        return 0;
    }
    if (argc > 1 && juce::String (argv[1]) == "--ekte")
    {
        // GalderTests --ekte [--ut mappe] [--musikk fil] vokal1.wav vokal2.wav ...
        juce::StringArray files; juce::String musicFile;
        juce::File out = juce::File::getCurrentWorkingDirectory().getChildFile ("galder-ekte");
        for (int i = 2; i < argc; ++i)
        {
            const juce::String arg { juce::CharPointer_UTF8 (argv[i]) };
            if (arg == "--ut" && i + 1 < argc) out = juce::File (juce::String (juce::CharPointer_UTF8 (argv[++i])));
            else if (arg == "--musikk" && i + 1 < argc) musicFile = juce::String (juce::CharPointer_UTF8 (argv[++i]));
            else files.add (arg);
        }
        const auto t0 = juce::Time::getMillisecondCounterHiRes();
        testRealVocals (files, musicFile, out);
        printf ("\n%d av %d kontroller OK (%.1f s)%s\n", checks - failures, checks, (juce::Time::getMillisecondCounterHiRes() - t0) / 1000.0,
                failures ? "  –  FEIL!" : "");
        return failures == 0 ? 0 : 1;
    }
    if (argc > 1) filter = argv[1];
    const auto t0 = juce::Time::getMillisecondCounterHiRes();
    testPitch();
    testDynamics();
    testAssistant();
    testProcessor();
    testEditor ({});
    printf ("\n%d av %d kontroller OK (%.1f s)%s\n", checks - failures, checks, (juce::Time::getMillisecondCounterHiRes() - t0) / 1000.0,
            failures ? "  –  FEIL!" : "");
    return failures == 0 ? 0 : 1;
}
