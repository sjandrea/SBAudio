#include "VocalAssistant.h"

namespace galder
{
    namespace
    {
        float percentile (std::vector<float> v, float p)
        {
            if (v.empty()) return -100.0f;
            const size_t k = (size_t) std::clamp ((double) p * (double) (v.size() - 1), 0.0, (double) (v.size() - 1));
            std::nth_element (v.begin(), v.begin() + (long) k, v.end());
            return v[k];
        }

        float pearson (const float* a, const float* b, int n)
        {
            double ma = 0, mb = 0;
            for (int i = 0; i < n; ++i) { ma += a[i]; mb += b[i]; }
            ma /= n; mb /= n;
            double sab = 0, saa = 0, sbb = 0;
            for (int i = 0; i < n; ++i) { sab += (a[i] - ma) * (b[i] - mb); saa += (a[i] - ma) * (a[i] - ma); sbb += (b[i] - mb) * (b[i] - mb); }
            return (float) (sab / std::sqrt (std::max (1.0e-12, saa * sbb)));
        }

        struct StyleDef
        {
            float bright, warmth;
            float serial, serialBalance;
            bool comp1; int c1mode; float c1ratio, c1attack, c1release;
            bool comp2; float c2ratio;
            int satMode; float satDrive, air;
            float deess;
            int rvAlgo; float rvDecay, rvPre, rvMix;
            bool delay; int dlNote; float dlFb, dlMix; int dlMode;
            int dimMode; float dimAmount;
            float ptSpeed, ptAmount, ptHuman; bool ptAlways;
            float stab, lowCut;
        };

        const StyleDef& styleDef (int s)
        {
            static const StyleDef defs[] = {
                // bright warm  serial bal   c1 mode ratio att rel     c2 ratio  sat drive air  deess rv     dec  pre  mix   dl note fb   mix  mode   dim amt   pt spd amt hum  always stab cut
                { 0.80f, 0.30f, 0.55f, 0.2f, true, 1, 3.0f, 5.0f, 100.0f, false, 2.0f, SatTape, 5.0f, 0.25f, 0.60f, aura::Plate, 1.6f, 40.0f, 0.14f, true, 8, 0.25f, 0.08f, DelDigital, DimDouble, 0.15f, 20.0f, 0.85f, 0.30f, false, 0.45f, 90.0f },  // Pop
                { 0.60f, 0.40f, 0.65f, 0.5f, true, 3, 4.0f, 3.0f, 80.0f, false, 2.0f, SatConsole, 8.0f, 0.10f, 0.55f, aura::Room, 1.0f, 20.0f, 0.10f, true, 6, 0.20f, 0.07f, DelTape, DimDouble, 0.10f, 50.0f, 0.60f, 0.40f, false, 0.40f, 100.0f }, // Rock
                { 0.75f, 0.50f, 0.70f, 0.6f, true, 3, 4.0f, 2.0f, 60.0f, true, 2.0f, SatWarm, 6.0f, 0.20f, 0.70f, aura::Room, 0.8f, 15.0f, 0.06f, true, 5, 0.15f, 0.06f, DelDigital, DimHaas, 0.12f, 10.0f, 0.90f, 0.20f, false, 0.50f, 100.0f },     // Hip-hop
                { 0.70f, 0.60f, 0.50f, -0.1f, true, 2, 3.0f, 10.0f, 200.0f, false, 2.0f, SatTube, 5.0f, 0.30f, 0.60f, aura::Hall, 2.2f, 50.0f, 0.16f, true, 9, 0.30f, 0.10f, DelTape, DimChorus, 0.10f, 30.0f, 0.80f, 0.30f, false, 0.45f, 80.0f }, // R&B
                { 0.40f, 0.50f, 0.35f, -0.4f, true, 2, 2.5f, 10.0f, 250.0f, false, 2.0f, SatTape, 3.0f, 0.10f, 0.45f, aura::Chamber, 1.4f, 30.0f, 0.12f, false, 8, 0.2f, 0.0f, DelTape, -1, 0.0f, 90.0f, 0.50f, 0.50f, false, 0.35f, 75.0f }, // Singer-songwriter
                { 0.55f, 0.55f, 0.45f, -0.3f, true, 2, 3.0f, 10.0f, 250.0f, false, 2.0f, SatTube, 3.0f, 0.20f, 0.55f, aura::Hall, 2.8f, 60.0f, 0.20f, true, 8, 0.35f, 0.10f, DelTape, DimDouble, 0.10f, 60.0f, 0.70f, 0.40f, false, 0.40f, 80.0f }, // Ballade
                { 0.30f, 0.60f, 0.25f, -0.5f, true, 2, 2.0f, 15.0f, 300.0f, false, 2.0f, SatTube, 2.0f, 0.00f, 0.40f, aura::Chamber, 1.2f, 20.0f, 0.12f, false, 8, 0.2f, 0.0f, DelTape, -1, 0.0f, 150.0f, 0.30f, 0.60f, false, 0.30f, 70.0f }, // Jazz
                { 0.85f, 0.30f, 0.60f, 0.3f, true, 0, 4.0f, 3.0f, 80.0f, false, 2.0f, SatConsole, 6.0f, 0.35f, 0.65f, aura::Plate, 2.0f, 50.0f, 0.15f, true, 6, 0.40f, 0.12f, DelDigital, DimEnsemble, 0.20f, 0.0f, 1.00f, 0.00f, true, 0.50f, 100.0f }, // Elektronisk
                { 0.50f, 0.45f, 0.40f, -0.2f, true, 1, 3.0f, 8.0f, 150.0f, false, 2.0f, SatTape, 4.0f, 0.15f, 0.50f, aura::Plate, 1.3f, 30.0f, 0.12f, true, 2, 0.10f, 0.10f, DelTape, -1, 0.0f, 60.0f, 0.60f, 0.40f, false, 0.40f, 85.0f },  // Country
                { 0.50f, 0.55f, 0.55f, 0.0f, true, 2, 3.0f, 10.0f, 200.0f, false, 2.0f, SatWarm, 2.0f, 0.05f, 0.55f, aura::Room, 0.6f, 10.0f, 0.00f, false, 8, 0.2f, 0.0f, DelDigital, -1, 0.0f, 100.0f, 0.0f, 0.5f, false, 0.50f, 80.0f },  // Tale
            };
            return defs[std::clamp (s, 0, (int) (sizeof (defs) / sizeof (defs[0])) - 1)];
        }

        /** Target tonal balance (dB relative to 1 kHz) for a style. */
        float targetDb (const StyleDef& sd, float hz)
        {
            if (hz < 1000.0f)
            {
                const float oct = std::log2 (1000.0f / hz);
                float t = (2.0f + 1.0f * sd.warmth) * std::min (oct, 2.3f);
                if (hz < 120.0f) t -= 12.0f * std::log2 (120.0f / hz);   // natural roll-off under the voice
                return t;
            }
            return -(6.0f - 2.5f * sd.bright) * std::log2 (hz / 1000.0f);
        }

        juce::String fmtHz (float hz) { return hz >= 1000.0f ? juce::String (hz / 1000.0f, 1) + " kHz" : juce::String (juce::roundToInt (hz)) + " Hz"; }
        juce::String fmtDb (float db) { return (db > 0 ? "+" : "") + juce::String (db, 1) + " dB"; }
    }

    juce::String midiName (float midi)
    {
        const int m = (int) std::lround (midi);
        return keyNames()[((m % 12) + 12) % 12] + juce::String (m / 12 - 1);
    }

    juce::String voiceTypeName (float med)
    {
        if (med < 48.0f) return "bass";
        if (med < 53.0f) return u8s ("baryton");
        if (med < 59.0f) return "tenor";
        if (med < 65.0f) return "alt / mezzo";
        return "sopran";
    }

    //==========================================================================
    AnalysisResult analyse (const float* x, int n, const float* music, double sr)
    {
        AnalysisResult r;
        r.sampleRate = sr;
        if (x == nullptr || n < (int) (sr * 1.0)) return r;
        r.totalSeconds = (float) (n / sr);

        // ---- level frames (~21 ms) with band energies for plosive/breath detection
        const int H = std::max (256, (int) std::lround (sr * 0.0213));
        const int numFrames = n / H;
        std::vector<float> fDb ((size_t) numFrames), fPk ((size_t) numFrames), fLf ((size_t) numFrames), fMid ((size_t) numFrames),
                           fHi ((size_t) numFrames), fLo1k ((size_t) numFrames);
        {
            Biquad lf1, lf2, midBp, hi1, lo1;
            lf1.set (Biquad::LowPass, sr, 120.0, 0.7071); lf2.set (Biquad::LowPass, sr, 120.0, 0.7071);
            midBp.set (Biquad::BandPass, sr, 1000.0, 0.4);
            hi1.set (Biquad::HighPass, sr, 2000.0, 0.7071); lo1.set (Biquad::LowPass, sr, 1000.0, 0.7071);
            for (int f = 0; f < numFrames; ++f)
            {
                double s = 0, sl = 0, sm = 0, sh = 0, so = 0; float pk = 0;
                for (int i = f * H; i < (f + 1) * H; ++i)
                {
                    const float v = x[i];
                    s += v * v; pk = std::max (pk, std::abs (v));
                    const float l = lf2.process (lf1.process (v)); sl += l * l;
                    const float m = midBp.process (v); sm += m * m;
                    const float h = hi1.process (v); sh += h * h;
                    const float o = lo1.process (v); so += o * o;
                }
                fDb[(size_t) f] = powToDb ((float) (s / H));
                fPk[(size_t) f] = gainToDb (pk);
                fLf[(size_t) f] = powToDb ((float) (sl / H)); fMid[(size_t) f] = powToDb ((float) (sm / H));
                fHi[(size_t) f] = powToDb ((float) (sh / H)); fLo1k[(size_t) f] = powToDb ((float) (so / H));
            }
        }

        std::vector<float> nonSilent;
        for (auto d : fDb) if (d > -110.0f) nonSilent.push_back (d);
        if (nonSilent.empty()) return r;
        r.noiseDb = percentile (nonSilent, 0.10f);
        const float loudAll = percentile (nonSilent, 0.95f);
        const float actThr = std::max ({ r.noiseDb + 10.0f, -60.0f, loudAll - 40.0f });
        std::vector<char> active ((size_t) numFrames, 0);
        std::vector<float> act, actPk;
        for (int f = 0; f < numFrames; ++f)
            if (fDb[(size_t) f] > actThr) { active[(size_t) f] = 1; act.push_back (fDb[(size_t) f]); actPk.push_back (fPk[(size_t) f]); }
        if (act.size() < 20) return r;

        r.activeSeconds = (float) act.size() * (float) H / (float) sr;
        r.medianDb = percentile (act, 0.5f);
        r.quietDb = percentile (act, 0.10f);
        r.loudDb = percentile (act, 0.95f);
        r.dynRangeDb = r.loudDb - r.quietDb;
        r.peakDb = *std::max_element (actPk.begin(), actPk.end());
        r.crestDb = percentile (actPk, 0.99f) - r.medianDb;

        // ---- pitch
        PitchTracker tr;
        tr.prepare (sr);
        std::vector<PitchTracker::Frame> pf;
        for (int i = 0; i < n; ++i) if (tr.push (x[i])) pf.push_back (tr.latest());
        std::vector<char> voicedAt ((size_t) numFrames, 0);
        std::vector<float> midi; midi.reserve (pf.size());
        std::vector<float> smooth, steady;
        {
            // smoothed pitch within voiced runs (~130 ms) for tuning and key
            std::vector<float> run;
            auto flush = [&]
            {
                const int w = 12;
                for (int i = 0; i < (int) run.size(); ++i)
                {
                    float s = 0; int c = 0;
                    for (int j = std::max (0, i - w); j <= std::min ((int) run.size() - 1, i + w); ++j) { s += run[(size_t) j]; ++c; }
                    if (run.size() >= 10) smooth.push_back (s / (float) c);
                }
                // median of +-6 frames (~65 ms): scoops, slides and single octave errors drop out of the range
                if (run.size() >= 10)
                    for (int i = 0; i < (int) run.size(); ++i)
                    {
                        float win[13]; int c = 0;
                        for (int j = std::max (0, i - 6); j <= std::min ((int) run.size() - 1, i + 6); ++j) win[c++] = run[(size_t) j];
                        std::nth_element (win, win + c / 2, win + c);
                        steady.push_back (win[c / 2]);
                    }
                run.clear();
            };
            for (auto& f : pf)
            {
                const int lf = (int) std::clamp<int64_t> (f.time / H, 0, numFrames - 1);
                if (f.voiced && f.time >= 0 && active[(size_t) lf])
                {
                    const float m = hzToMidi (f.hz);
                    midi.push_back (m);
                    run.push_back (m);
                    voicedAt[(size_t) lf] = 1;
                }
                else if (! run.empty()) flush();
            }
            flush();
        }
        if (midi.size() > 20)
        {
            r.voicedRatio = std::min (1.0f, (float) midi.size() * (float) tr.getHopSamples() / (float) (act.size() * (size_t) H));
            const auto& rangeSrc = steady.size() > 20 ? steady : midi;
            r.lowMidi = percentile (rangeSrc, 0.05f);
            r.highMidi = percentile (rangeSrc, 0.95f);
            r.medianMidi = percentile (rangeSrc, 0.5f);

            // global tuning offset (circular mean of cents), then the spread around it
            double cs = 0, sn = 0;
            for (auto m : smooth) { const double a = 2.0 * juce::MathConstants<double>::pi * (m - std::round (m)); cs += std::cos (a); sn += std::sin (a); }
            const float offset = (float) (std::atan2 (sn, cs) / (2.0 * juce::MathConstants<double>::pi));
            double dev = 0;
            for (auto m : smooth)
            {
                const float mm = m - offset;
                dev += std::abs (mm - std::round (mm));
            }
            // pitch classes from the median-filtered pitch: a moving average smears note changes into
            // the semitones between them, which then look like notes of another key
            for (auto m : (steady.size() > 20 ? steady : smooth))
            {
                const int pc = (((int) std::lround (m - offset)) % 12 + 12) % 12;
                r.pitchClasses[(size_t) pc] += 1.0f;
            }
            r.tuningCents = smooth.empty() ? 0.0f : (float) (dev / smooth.size() * 100.0);

            // Key: the diatonic note set that holds most of the sung notes (what matters for correction
            // and harmony), then major or its relative minor by the Krumhansl profiles. Confidence: how
            // much more of the singing the best set holds than the runner-up (they differ by one note).
            static const float major[12] = { 6.35f, 2.23f, 3.48f, 2.33f, 4.38f, 4.09f, 2.52f, 5.19f, 2.39f, 3.66f, 2.29f, 2.88f };
            static const float minor[12] = { 6.33f, 2.68f, 3.52f, 5.38f, 2.60f, 3.53f, 2.54f, 4.75f, 3.98f, 2.69f, 3.34f, 3.17f };
            static const int steps[7] = { 0, 2, 4, 5, 7, 9, 11 };
            float total = 0.0f; for (auto v : r.pitchClasses) total += v;
            std::array<float, 12> share {};
            for (int k = 0; k < 12; ++k)
            {
                for (int st : steps) share[(size_t) k] += r.pitchClasses[(size_t) ((k + st) % 12)];
                share[(size_t) k] /= std::max (1.0f, total);
            }
            int k1 = 0, k2 = 1;
            for (int k = 0; k < 12; ++k) if (share[(size_t) k] > share[(size_t) k1]) k1 = k;
            k2 = k1 == 0 ? 1 : 0;
            for (int k = 0; k < 12; ++k) if (k != k1 && share[(size_t) k] > share[(size_t) k2]) k2 = k;
            auto corr = [&] (int tonic, const float* profile)
            {
                float rot[12];
                for (int i = 0; i < 12; ++i) rot[i] = r.pitchClasses[(size_t) ((i + tonic) % 12)];
                return pearson (rot, profile, 12);
            };
            const int relMinor = (k1 + 9) % 12;
            if (corr (relMinor, minor) > corr (k1, major)) { r.key = relMinor; r.scale = Minor; }
            else                                           { r.key = k1; r.scale = Major; }
            r.keyShare = share[(size_t) k1];
            r.keyConfidence = std::clamp ((share[(size_t) k1] - share[(size_t) k2]) / 0.06f, 0.0f, 1.0f)
                            * std::clamp ((share[(size_t) k1] - 0.78f) / 0.12f, 0.0f, 1.0f);   // a key that leaves >20 % outside would pull those notes wrong
        }

        // ---- spectrum (active frames), sibilance
        const int order = sr > 60000.0 ? 13 : 12;
        const int N = 1 << order;
        juce::dsp::FFT fft (order);
        std::vector<float> win ((size_t) N), buf ((size_t) N * 2), power ((size_t) N / 2 + 1, 0.0f);
        for (int i = 0; i < N; ++i) win[(size_t) i] = 0.5f - 0.5f * std::cos (2.0f * pi * (float) i / (float) N);
        const float binHz = (float) sr / (float) N;
        auto bin = [&] (float hz) { return std::clamp ((int) std::lround (hz / binHz), 1, N / 2); };
        std::vector<float> hfRatios;
        double sibCentroidAcc = 0; int sibFrames = 0, specFrames = 0;
        for (int start = 0; start + N <= n; start += N / 2)
        {
            const int lf = std::min (numFrames - 1, (start + N / 2) / H);
            if (! active[(size_t) lf]) continue;
            for (int i = 0; i < N; ++i) buf[(size_t) i] = x[start + i] * win[(size_t) i];
            std::fill (buf.begin() + N, buf.end(), 0.0f);
            fft.performFrequencyOnlyForwardTransform (buf.data(), true);
            double tot = 0, hf = 0, cen = 0, cw = 0;
            for (int k = 1; k <= N / 2; ++k)
            {
                const float p = buf[(size_t) k] * buf[(size_t) k];
                power[(size_t) k] += p;
                const float hz = (float) k * binHz;
                if (hz > 80.0f) tot += p;
                if (hz >= 5000.0f && hz <= 11000.0f) hf += p;
                if (hz >= 4000.0f && hz <= 11000.0f) { cen += p * hz; cw += p; }
            }
            ++specFrames;
            const float ratio = powToDb ((float) (hf / std::max (1.0e-20, tot)));
            hfRatios.push_back (ratio);
            if (ratio > -8.0f && cw > 0) { sibCentroidAcc += cen / cw; ++sibFrames; }
        }
        if (specFrames > 0)
        {
            auto bandPow = [&] (float lo, float hi)
            {
                double s = 0; for (int k = bin (lo); k <= bin (hi); ++k) s += power[(size_t) k];
                return powToDb ((float) (s / specFrames));
            };
            float ref = 0.5f * (bandPow (891.0f, 1122.0f) + bandPow (1000.0f, 1260.0f));
            for (int b = 0; b < AnalysisResult::numBands; ++b)
            {
                const float fc = 20.0f * std::pow (2.0f, (float) b / 3.0f);
                r.bandHz[(size_t) b] = fc;
                r.bandDb[(size_t) b] = fc < (float) sr * 0.5f ? bandPow (fc * 0.891f, fc * 1.122f) - ref : -60.0f;
            }
            r.rumbleDb = bandPow (25.0f, 70.0f) - bandPow (150.0f, 600.0f);

            // resonances: 1/24-octave grid, fine (1/12 oct) vs coarse (1 oct) smoothing
            std::vector<float> gridHz, fine, coarse;
            for (float f = 150.0f; f < std::min (8000.0f, (float) sr * 0.45f); f *= std::pow (2.0f, 1.0f / 24.0f))
            {
                gridHz.push_back (f);
                fine.push_back (bandPow (f * std::pow (2.0f, -1.0f / 24.0f), f * std::pow (2.0f, 1.0f / 24.0f)));
            }
            coarse.resize (fine.size());
            for (size_t i = 0; i < fine.size(); ++i)
            {
                float s = 0; int c = 0;
                for (int j = (int) i - 12; j <= (int) i + 12; ++j) if (j >= 0 && j < (int) fine.size()) { s += fine[(size_t) j]; ++c; }
                coarse[i] = s / (float) c;
            }
            std::vector<Resonance> peaks;
            for (size_t i = 1; i + 1 < fine.size(); ++i)
            {
                const float e = fine[i] - coarse[i];
                if (e > 3.5f && fine[i] >= fine[i - 1] && fine[i] >= fine[i + 1] && gridHz[i] > 200.0f && gridHz[i] < 6500.0f)
                    peaks.push_back ({ gridHz[i], e });
            }
            std::sort (peaks.begin(), peaks.end(), [] (auto& a, auto& b) { return a.excessDb > b.excessDb; });
            for (auto& p : peaks)
            {
                bool farEnough = true;
                for (auto& q : r.resonances) if (std::abs (std::log2 (p.hz / q.hz)) < 1.0f / 3.0f) farEnough = false;
                if (farEnough) r.resonances.push_back (p);
                if (r.resonances.size() >= 3) break;
            }
        }
        if (! hfRatios.empty())
        {
            r.sibilanceDb = percentile (hfRatios, 0.95f);
            r.sibilantShare = (float) sibFrames / (float) hfRatios.size();
            if (sibFrames > 0) r.sibilanceHz = (float) (sibCentroidAcc / sibFrames);
        }

        // ---- plosives and breaths
        {
            int plosives = 0, lastP = -1000;
            for (int f = 1; f < numFrames; ++f)
            {
                const bool burst = fLf[(size_t) f] - fLf[(size_t) f - 1] > 10.0f && fLf[(size_t) f] - fMid[(size_t) f] > 0.0f
                                && fLf[(size_t) f] > r.noiseDb + 20.0f;
                if (burst && f - lastP > 7) { ++plosives; lastP = f; }
            }
            int breaths = 0, run = 0;
            for (int f = 0; f < numFrames; ++f)
            {
                const float d = fDb[(size_t) f];
                const bool cand = d > r.noiseDb + 6.0f && d < r.medianDb - 14.0f && fHi[(size_t) f] - fLo1k[(size_t) f] > -6.0f && ! voicedAt[(size_t) f];
                if (cand) ++run;
                else { if (run >= 7 && run <= 60) ++breaths; run = 0; }
            }
            const float minutes = std::max (0.25f, r.activeSeconds / 60.0f);
            r.plosivesPerMin = (float) plosives / minutes;
            r.breathsPerMin = (float) breaths / minutes;
        }

        // ---- music on the sidechain
        if (music != nullptr)
        {
            std::vector<float> md;
            for (int f = 0; f < numFrames; ++f)
            {
                double s = 0;
                for (int i = f * H; i < (f + 1) * H; ++i) s += music[i] * music[i];
                const float d = powToDb ((float) (s / H));
                if (d > -70.0f) md.push_back (d);
            }
            if (md.size() > (size_t) numFrames / 4)
            {
                r.hasMusic = true;
                r.musicDb = percentile (md, 0.5f);
                r.vocalToMusicDb = r.medianDb - r.musicDb;
            }
        }

        r.valid = true;
        return r;
    }

    //==========================================================================
    Suggestion suggest (const AnalysisResult& a, int style, float I, int space)
    {
        Suggestion s;
        if (! a.valid) return s;
        const auto& sd = styleDef (style);
        const float k = 0.4f + 1.2f * clamp01 (I);
        const float spaceMul[4] = { 0.0f, 0.5f, 1.0f, 1.6f };
        const float sm = spaceMul[std::clamp (space, 0, 3)];
        auto set = [&] (const juce::String& id, float v) { s.values.push_back ({ id, v }); };
        auto note = [&] (const char* utf8, const juce::String& extra = {}) { s.notes.add (u8s (utf8) + extra); };
        const bool speech = style == 9;

        // ---- level
        const float inGain = std::clamp (-20.0f - a.medianDb, -18.0f, 18.0f);
        constexpr float kMakeupComp = -3.7f;   // measured on real vocals: EQ cuts, low cut and de-esser take about 3.5-4 dB
        set ("in_gain", inGain);
        // level-matched: the vocal comes out about as loud as it went in (the input gain only sets the working
        // level for the modules; the compressors' make-up lifts the quiet parts, which is taken back here too)
        // out_gain sits after the limiter, so a positive value is capped at 11 dB and the limiter ceiling is lowered
        // by it below (the output never peaks above -1 dBFS)
        const float outGain = std::clamp (-inGain - kMakeupComp, -24.0f, 11.0f);
        set ("out_gain", outGain); set ("mix", 100.0f); set ("width", 100.0f);
        const float L0 = a.medianDb + inGain, noise = a.noiseDb + inGain;
        if (std::abs (inGain) > 3.0f)
            note ("Nivå: vokalen ligger på ", fmtDb (a.medianDb) + " (median RMS). Inngang settes til " + fmtDb (inGain) + u8s (" så alle moduler får et godt arbeidsnivå."));

        // ---- gate / noise
        const float snr = a.medianDb - a.noiseDb;
        if (snr < 22.0f)
            note ("Mye bakgrunnsstøy (bare ", juce::String (snr, 0) + u8s (" dB under vokalen). Gaten settes forsiktig – vurder Renske (de-noise) foran Galder."));
        if (noise > -72.0f && snr > 18.0f)
        {
            set (onId (ModGate), 1.0f);
            set ("gt_thresh", std::clamp (noise + 9.0f, -80.0f, L0 - 14.0f));
            set ("gt_range", std::clamp ((L0 - noise) * 0.45f, 6.0f, 24.0f));
            set ("gt_attack", 1.0f); set ("gt_hold", 60.0f); set ("gt_release", 180.0f);
            note ("Gate på: støygulvet ligger rundt ", fmtDb (a.noiseDb) + ".");
        }
        else set (onId (ModGate), 0.0f);

        // ---- breaths / plosives
        const bool breathOn = a.breathsPerMin > (speech ? 2.0f : 4.0f);
        set (onId (ModBreath), breathOn ? 1.0f : 0.0f);
        if (breathOn)
        {
            set ("br_reduce", 6.0f + 8.0f * I); set ("br_sens", 50.0f);
            note ("Pust: fant ca. ", juce::String (juce::roundToInt (a.breathsPerMin)) + u8s (" pust i minuttet – de dempes litt, men beholdes."));
        }
        const bool plosOn = a.plosivesPerMin > 1.5f || a.rumbleDb > -22.0f;
        set (onId (ModPlosive), plosOn ? 1.0f : 0.0f);
        if (plosOn)
        {
            set ("pl_sens", 55.0f); set ("pl_freq", 150.0f); set ("pl_reduce", 12.0f);
            note ("De-plosiv på: ", juce::String (a.plosivesPerMin, 1) + u8s (" smell (p/b) i minuttet."));
        }

        // ---- level rider
        const bool rideOn = a.dynRangeDb > 14.0f;
        set (onId (ModLevel), rideOn ? 1.0f : 0.0f);
        if (rideOn)
        {
            set ("lv_target", -20.0f); set ("lv_range", std::clamp ((a.dynRangeDb - 10.0f) * 0.5f, 3.0f, 8.0f)); set ("lv_speed", 500.0f);
            note ("Stor dynamikk (", juce::String (a.dynRangeDb, 0) + u8s (" dB mellom svake og sterke partier): Nivå-rideren jevner ut før kompressorene."));
        }

        // ---- stabilizer
        const float resScore = a.resonances.empty() ? 0.0f : a.resonances.front().excessDb;
        set (onId (ModStabilizer), 1.0f);
        set ("st_amount", std::clamp (sd.stab * k * 100.0f * (0.8f + 0.04f * resScore), 10.0f, 90.0f));
        set ("st_speed", speech ? 60.0f : 50.0f); set ("st_select", 50.0f);
        set ("st_low", 50.0f); set ("st_mid", 100.0f); set ("st_high", 80.0f); set ("st_tone", 0.0f);

        // ---- EQ (tonal balance against the style's target)
        auto bandAt = [&] (float hz)
        {
            int best = 0;
            for (int b = 0; b < AnalysisResult::numBands; ++b)
                if (std::abs (std::log2 (a.bandHz[(size_t) b] / hz)) < std::abs (std::log2 (a.bandHz[(size_t) best] / hz))) best = b;
            return best;
        };
        auto devIn = [&] (float lo, float hi, float* peakHz = nullptr)
        {
            float sum = 0, mx = -100; int c = 0;
            for (int b = bandAt (lo); b <= bandAt (hi); ++b)
            {
                const float d = a.bandDb[(size_t) b] - targetDb (sd, a.bandHz[(size_t) b]);
                sum += d; ++c;
                if (d > mx) { mx = d; if (peakHz) *peakHz = a.bandHz[(size_t) b]; }
            }
            return c > 0 ? sum / (float) c : 0.0f;
        };
        auto band = [&] (int b, bool on, int type, float f, float g, float q, bool dyn = false, float thr = -30.0f, float range = -6.0f, int slope = 1)
        {
            const juce::String p = "eq" + juce::String (b) + "_";
            set (p + "on", on ? 1.0f : 0.0f); set (p + "type", (float) type); set (p + "freq", f); set (p + "gain", g);
            set (p + "q", q); set (p + "slope", (float) slope); set (p + "dyn", dyn ? 1.0f : 0.0f); set (p + "thresh", thr); set (p + "range", range);
        };
        set (onId (ModEq), 1.0f);
        {
            float cut = sd.lowCut;
            if (a.lowMidi > 0.0f) cut = std::clamp (midiToHz (a.lowMidi) * 0.7f, 60.0f, std::max (sd.lowCut, 70.0f));
            band (1, true, EqLowCut, cut, 0, 0.7f, false, -30, -6, a.rumbleDb > -22.0f ? 2 : 1);
            note ("Lavkutt på ", fmtHz (cut) + (a.lowMidi > 0.0f ? u8s (" – under den dypeste tonen (") + midiName (a.lowMidi) + ")." : juce::String (".")));

            const float body = devIn (100.0f, 200.0f);
            if (body < -3.0f) band (2, true, EqLowShelf, 160.0f, std::min (4.0f, -body * 0.5f * k), 0.7f);
            else band (2, false, EqLowShelf, 120.0f, 0, 0.7f);

            float mudHz = 300.0f; const float mud = devIn (200.0f, 450.0f, &mudHz);
            if (mud > 1.5f)
            {
                const float g = -std::min (6.0f, mud * 0.6f * k);
                band (3, true, EqBell, mudHz, g, 1.2f);
                note ("Grumsete lavmellomtone rundt ", fmtHz (mudHz) + ": " + fmtDb (g) + ".");
            }
            else band (3, false, EqBell, 250.0f, 0, 1.0f);

            float boxHz = 700.0f; const float box = devIn (500.0f, 1000.0f, &boxHz);
            if (box > 1.5f)
            {
                const float g = -std::min (5.0f, box * 0.6f * k);
                band (4, true, EqBell, boxHz, g, 1.5f);
                note ("Boksete klang rundt ", fmtHz (boxHz) + ": " + fmtDb (g) + ".");
            }
            else band (4, false, EqBell, 500.0f, 0, 1.0f);

            if (! a.resonances.empty() && a.resonances.front().excessDb > 5.0f)
            {
                const auto& rs = a.resonances.front();
                const float g = -std::min (6.0f, (rs.excessDb - 3.0f) * k);
                band (5, true, EqBell, rs.hz, g, 5.0f);
                note ("Resonans ved ", fmtHz (rs.hz) + " (" + fmtDb (rs.excessDb) + u8s (" over omgivelsene): smalt kutt, og Stabilisatoren tar resten."));
            }
            else band (5, false, EqBell, 1500.0f, 0, 1.0f);

            float presHz = 3500.0f; const float pres = devIn (2000.0f, 5000.0f, &presHz);
            if (pres < -1.5f)
            {
                const float g = std::min (5.0f, -pres * 0.6f * k);
                band (6, true, EqBell, 3200.0f, g, 0.9f);
                note ("For lite presens (2–5 kHz): ", fmtDb (g) + u8s (" rundt 3,2 kHz for tydeligere tekst."));
            }
            else if (pres > 3.0f)
            {
                const float thr = L0 + a.bandDb[(size_t) bandAt (presHz)] - 9.0f;
                band (6, true, EqBell, presHz, 0.0f, 2.0f, true, std::clamp (thr, -60.0f, 0.0f), -std::min (6.0f, pres * k));
                note ("Skarp topp rundt ", fmtHz (presHz) + u8s (": dynamisk kutt som bare virker når det blir hardt."));
            }
            else band (6, false, EqBell, 3500.0f, 0, 1.0f);

            const float air = devIn (9000.0f, 16000.0f);
            float airGain = 0.0f;
            if (air < -2.0f) airGain = std::min (6.0f, -air * 0.45f * k);
            airGain += sd.bright * 1.0f * k;
            if (airGain > 0.5f)
            {
                band (7, true, EqHighShelf, 10000.0f, std::min (7.0f, airGain), 0.7f);
                note ("Luft: høy hylle ", fmtDb (std::min (7.0f, airGain)) + u8s (" fra 10 kHz."));
            }
            else band (7, false, EqHighShelf, 10000.0f, 0, 0.7f);
            band (8, false, EqHighCut, 18000.0f, 0, 0.7f);
        }

        // ---- compressors
        set (onId (ModComp1), sd.comp1 ? 1.0f : 0.0f);
        set ("c1_mode", (float) sd.c1mode); set ("c1_thresh", std::clamp (L0 + 10.0f - 6.0f * k, -40.0f, -6.0f));
        set ("c1_ratio", 1.0f + 0.7f * (sd.c1ratio - 1.0f));   // character, not squashing: 3:1 -> 2.4:1
        set ("c1_attack", sd.c1attack); set ("c1_release", sd.c1release); set ("c1_knee", 6.0f); set ("c1_makeup", 0.0f); set ("c1_auto", 1.0f);
        set ("c1_mix", 100.0f); set ("c1_schpf", 100.0f);
        float serial = std::clamp (0.8f * sd.serial * k + (a.dynRangeDb > 18.0f ? 0.1f : 0.0f), 0.1f, 0.9f);
        set (onId (ModSerial), 1.0f);
        set ("sc_amount", serial * 100.0f);
        set ("sc_balance", std::clamp (sd.serialBalance + (a.crestDb > 18.0f ? 0.3f : 0.0f), -1.0f, 1.0f) * 100.0f);
        set ("sc_color", 30.0f); set ("sc_mix", 100.0f); set ("sc_out", 0.0f);
        set (onId (ModComp2), sd.comp2 ? 1.0f : 0.0f);
        set ("c2_mode", 2.0f); set ("c2_thresh", std::clamp (L0 + 6.0f - 3.0f * k, -40.0f, -6.0f)); set ("c2_ratio", sd.c2ratio);
        set ("c2_attack", 15.0f); set ("c2_release", 300.0f); set ("c2_knee", 10.0f); set ("c2_makeup", 0.0f); set ("c2_auto", 1.0f);
        set ("c2_mix", 100.0f); set ("c2_schpf", 100.0f);
        note ("Kompresjon: seriekompressor ", juce::String (juce::roundToInt (serial * 100.0f)) + u8s (" %")
              + (a.crestDb > 18.0f ? u8s (" med vekt på toppene (høy crest-faktor: ") + juce::String (a.crestDb, 0) + " dB)." : juce::String ("."))
              + (sd.comp1 ? u8s (" Kompressor 1 gir karakter.") : juce::String()));

        // ---- de-esser
        const float sib = a.sibilanceDb;
        const bool deessOn = sib > -14.0f || sd.bright > 0.6f;
        set (onId (ModDeEss), deessOn ? 1.0f : 0.0f);
        set ("ds_mode", 0.0f);
        set ("ds_freq", std::clamp (a.sibilanceHz, 4500.0f, 9500.0f));
        set ("ds_amount", std::clamp (sd.deess * k * 100.0f + (sib + 8.0f) * 3.0f, 20.0f, 90.0f));
        set ("ds_range", 6.0f + 6.0f * I); set ("ds_listen", 0.0f);
        if (deessOn)
            note ("De-esser rundt ", fmtHz (std::clamp (a.sibilanceHz, 4500.0f, 9500.0f))
                  + (sib > -6.0f ? u8s (" – kraftige s-lyder.") : u8s (" – moderate s-lyder.")));

        // ---- saturation
        set (onId (ModSaturation), 1.0f);
        set ("sa_mode", (float) sd.satMode); set ("sa_drive", 0.8f * sd.satDrive * k);   // a touch of colour, not audible distortion set ("sa_tone", 0.0f);
        const float dull = devIn (9000.0f, 16000.0f);
        set ("sa_air", std::clamp ((0.6f * sd.air * k + (dull < -8.0f ? 0.1f : 0.0f)) * 100.0f, 0.0f, 45.0f));
        set ("sa_mix", 100.0f); set ("sa_out", 0.0f);

        // ---- unmask (only with music on the sidechain)
        set (onId (ModUnmask), a.hasMusic ? 1.0f : 0.0f);
        set ("um_amount", 3.0f + 2.0f * I); set ("um_sens", 50.0f);
        if (a.hasMusic)
            note ("Musikk på sidekjeden: vokalen ligger ", fmtDb (a.vocalToMusicDb) + u8s (" mot musikken. Unmask løfter vokalen der den maskeres."));

        // ---- space
        const bool dimOn = sd.dimMode >= 0 && sd.dimAmount > 0.0f && space > 0;
        set (onId (ModDimension), dimOn ? 1.0f : 0.0f);
        if (dimOn)
        {
            set ("dm_mode", (float) sd.dimMode); set ("dm_amount", std::clamp (sd.dimAmount * (0.7f + 0.6f * I) * 100.0f, 0.0f, 60.0f));
            set ("dm_width", 80.0f); set ("dm_depth", 50.0f); set ("dm_rate", 0.6f); set ("dm_lowcut", 250.0f);
        }
        const bool delayOn = sd.delay && sm > 0.0f;
        set (onId (ModDelay), delayOn ? 1.0f : 0.0f);
        set ("dl_mode", (float) sd.dlMode); set ("dl_sync", 1.0f); set ("dl_note", (float) sd.dlNote);
        set ("dl_fb", sd.dlFb * 100.0f); set ("dl_mix", std::clamp (sd.dlMix * sm, 0.0f, 0.4f) * 100.0f);
        set ("dl_pingpong", 1.0f); set ("dl_hp", 250.0f); set ("dl_lp", 5000.0f); set ("dl_duck", 60.0f); set ("dl_mod", 20.0f);
        set ("dl_throw", 0.0f); set ("dl_throwonly", 0.0f);
        const bool reverbOn = sm > 0.0f && sd.rvMix > 0.0f;
        set (onId (ModReverb), reverbOn ? 1.0f : 0.0f);
        set ("rv_algo", (float) sd.rvAlgo);
        set ("rv_decay", sd.rvDecay * (space == 3 ? 1.3f : (space == 1 ? 0.7f : 1.0f)));
        set ("rv_predelay", sd.rvPre); set ("rv_size", 50.0f); set ("rv_tone", 0.0f);
        set ("rv_lowcut", 250.0f); set ("rv_highcut", 10000.0f); set ("rv_width", 100.0f); set ("rv_duck", 35.0f);
        set ("rv_mix", std::clamp (sd.rvMix * sm, 0.0f, 0.4f) * 100.0f);
        set ("rv_throw", 0.0f); set ("rv_throwonly", 0.0f);
        if (reverbOn) note ("Rom: ", aura::algoNames[sd.rvAlgo] + " " + juce::String (sd.rvDecay, 1) + " s" + (delayOn ? juce::String (" + delay ") + noteNames()[sd.dlNote] : juce::String()) + ".");

        // ---- pitch
        const bool keyKnown = a.keyConfidence > 0.3f;
        set ("pt_key", (float) a.key);
        set ("pt_scale", (float) (keyKnown ? a.scale : Chromatic));
        const bool pitchOn = sd.ptAmount > 0.0f && (sd.ptAlways || a.tuningCents > 16.0f);
        set (onId (ModPitch), pitchOn ? 1.0f : 0.0f);
        set ("pt_amount", std::clamp (sd.ptAmount * (a.tuningCents > 30.0f ? 1.0f : 0.85f), 0.0f, 1.0f) * 100.0f);
        set ("pt_speed", sd.ptSpeed); set ("pt_human", sd.ptHuman * 100.0f); set ("pt_vibrato", 100.0f);
        set ("pt_shift", 0.0f); set ("pt_formant", 0.0f); set ("pt_mix", 100.0f);
        if (a.medianMidi > 0.0f)
            note ("Stemme: ", voiceTypeName (a.medianMidi) + ", fra " + midiName (a.lowMidi) + " til " + midiName (a.highMidi) + ".");
        if (keyKnown)
            note ("Toneart: ", keyNames()[a.key] + " " + scaleNames()[a.scale].toLowerCase() + u8s (" (sikkerhet ") + juce::String (juce::roundToInt (a.keyConfidence * 100.0f)) + " %).");
        else if (a.medianMidi > 0.0f)
            note ("Tonearten er usikker – Tonehøyde står på kromatisk. Velg toneart selv for bedre resultat.");
        if (a.medianMidi > 0.0f)
            note ("Intonasjon: i snitt ", juce::String (juce::roundToInt (a.tuningCents)) + u8s (" cent fra nærmeste tone")
                  + (pitchOn ? u8s (" – tonekorreksjon slås på.") : u8s (" – bra, tonekorreksjon står av.")));

        // ---- output
        set (onId (ModLimiter), 1.0f); set ("lm_ceiling", -1.0f - std::max (0.0f, outGain)); set ("lm_release", 80.0f);
        set (onId (ModHarmony), 0.0f);
        return s;
    }

    //==========================================================================
    void Assistant::startListening (double sampleRate, float maxSeconds, float targetActiveSeconds)
    {
        state = State::Idle;
        while (capturing.load()) juce::Thread::yield();   // the audio thread may be inside capture()
        sr = sampleRate;
        const int len = (int) (sr * maxSeconds);
        vocalBuf.assign ((size_t) len, 0.0f);
        musicBuf.assign ((size_t) len, 0.0f);
        writePos = 0; activeSamples = 0; musicSeen = false; analyseRequested = false;
        targetActive = (int64_t) (sr * targetActiveSeconds);
        if (! isThreadRunning()) startThread();
        state = State::Listening;
    }

    void Assistant::finishNow()
    {
        if (state == State::Listening) { state = State::Analysing; analyseRequested = true; notify(); }
    }

    void Assistant::cancel() { if (state == State::Listening) state = State::Idle; }

    float Assistant::getProgress() const noexcept
    {
        if (state == State::Done) return 1.0f;
        return targetActive > 0 ? std::min (1.0f, (float) activeSamples.load() / (float) targetActive) : 0.0f;
    }

    void Assistant::capture (const float* vocal, const float* music, int n) noexcept
    {
        if (state.load() != State::Listening) return;
        capturing = true;
        struct Done { std::atomic<bool>& f; ~Done() { f = false; } } done { capturing };
        if (state.load() != State::Listening) return;
        int w = writePos.load (std::memory_order_relaxed);
        const int cap = (int) vocalBuf.size();
        const int m = std::min (n, cap - w);
        if (m <= 0) { state = State::Analysing; analyseRequested = true; return; }
        float e = 0.0f;
        for (int i = 0; i < m; ++i) { vocalBuf[(size_t) (w + i)] = vocal[i]; e += vocal[i] * vocal[i]; }
        if (music != nullptr)
        {
            float me = 0.0f;
            for (int i = 0; i < m; ++i) { musicBuf[(size_t) (w + i)] = music[i]; me += music[i] * music[i]; }
            if (me > 1.0e-7f * (float) m) musicSeen.store (true, std::memory_order_relaxed);
        }
        if (e / (float) m > 1.0e-5f) activeSamples += m;   // above ~ -50 dBFS
        writePos.store (w + m, std::memory_order_release);
        if (activeSamples.load() >= targetActive) { state = State::Analysing; analyseRequested = true; }
    }

    void Assistant::run()
    {
        while (! threadShouldExit())
        {
            wait (100);
            if (! analyseRequested.exchange (false)) continue;
            const int n = writePos.load (std::memory_order_acquire);
            auto res = analyse (vocalBuf.data(), n, musicSeen.load() ? musicBuf.data() : nullptr, sr);
            {
                const juce::ScopedLock l (lock);
                result = res;
            }
            state = res.valid ? State::Done : State::Idle;
        }
    }
}
