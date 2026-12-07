// Delta tests. Built and run by scripts/build.sh; any failed check fails the build.
//
//   DeltaTests            all tests
//   DeltaTests stft       only sections whose name contains "stft"
//   DeltaTests fil <lydfil>   separate a real file with Core ML and write the stems next to it (manual check)

#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "CoreMLNetwork.h"
#include "IsolatedSessions.h"

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter();

using namespace delta;
using namespace juce;

namespace
{
    int failures = 0, checks = 0;
    String filter;

    void check (bool ok, const char* what, const String& detail)
    {
        ++checks;
        if (! ok) ++failures;
        printf ("  [%s] %s  (%s)\n", ok ? " OK " : "FEIL", String (CharPointer_UTF8 (what)).toRawUTF8(), detail.toRawUTF8());
    }
    String fmt (double v, const char* unit = " dB") { return String (v, 1) + unit; }

    bool section (const char* name)
    {
        if (filter.isNotEmpty() && ! String (name).containsIgnoreCase (filter)) return false;
        printf ("\n== %s\n", name);
        return true;
    }

    double snrDb (const float* ref, const float* x, int n)
    {
        double e = 0, d = 0;
        for (int i = 0; i < n; ++i) { e += (double) ref[i] * ref[i]; d += ((double) x[i] - ref[i]) * ((double) x[i] - ref[i]); }
        return 10.0 * std::log10 ((e + 1e-20) / (d + 1e-20));
    }

    //==========================================================================
    // Minimal .npz reader (float32 arrays only)
    struct Npy { std::vector<int> shape; std::vector<float> data; };

    std::map<String, Npy> loadNpz (const File& f)
    {
        std::map<String, Npy> out;
        ZipFile zip (f);
        for (int i = 0; i < zip.getNumEntries(); ++i)
        {
            auto* e = zip.getEntry (i);
            std::unique_ptr<InputStream> in (zip.createStreamForEntry (i));
            if (in == nullptr) continue;
            MemoryBlock mb;
            in->readIntoMemoryBlock (mb);
            auto* p = (const uint8*) mb.getData();
            if (mb.getSize() < 12 || p[0] != 0x93) continue;
            const int major = p[6];
            const size_t hl = major == 1 ? (size_t) (p[8] | (p[9] << 8)) : (size_t) (p[8] | (p[9] << 8) | (p[10] << 16) | (p[11] << 24));
            const size_t off = major == 1 ? 10 : 12;
            const String header (CharPointer_UTF8 ((const char*) p + off), hl);
            if (! header.contains ("'<f4'")) continue;
            Npy a;
            for (auto& t : StringArray::fromTokens (header.fromFirstOccurrenceOf ("(", false, false).upToFirstOccurrenceOf (")", false, false), ",", ""))
                if (t.trim().isNotEmpty()) a.shape.push_back (t.trim().getIntValue());
            size_t n = 1;
            for (int s : a.shape) n *= (size_t) s;
            a.data.resize (n);
            std::memcpy (a.data.data(), p + off + hl, n * sizeof (float));
            out[e->filename.upToLastOccurrenceOf (".npy", false, false)] = std::move (a);
        }
        return out;
    }

    //==========================================================================
    /** Fake network: everything goes to "other" (identity through STFT + iSTFT). */
    struct IdentityNet : StemNetwork
    {
        explicit IdentityNet (int L) : len (L) {}
        int getSegmentLength() const override { return len; }
        bool run (const float*, const float* spec, float* freq, float* time, String&) override
        {
            const int T = getNumFrames();
            const size_t per = (size_t) 4 * nbins * T;
            std::fill (freq, freq + per * numModelSources, 0.0f);
            std::copy (spec, spec + per, freq + per * mOther);
            std::fill (time, time + (size_t) numModelSources * 2 * len, 0.0f);
            ++calls;
            return true;
        }
        int len, calls = 0;
    };

    AudioBuffer<float> testMusic (double sr, double seconds, int seed = 3)
    {
        Random rng (seed);
        const int n = (int) (sr * seconds);
        AudioBuffer<float> b (2, n);
        for (int i = 0; i < n; ++i)
        {
            const double t = i / sr;
            const float tone = 0.2f * (float) std::sin (2 * MathConstants<double>::pi * 220.0 * t)
                             + 0.1f * (float) std::sin (2 * MathConstants<double>::pi * 659.0 * t + 0.3);
            const float noise = 0.05f * (rng.nextFloat() * 2.0f - 1.0f) * (std::fmod (t, 0.5) < 0.04 ? 1.0f : 0.1f);
            b.setSample (0, i, tone + noise);
            b.setSample (1, i, 0.8f * tone - noise);
        }
        return b;
    }

    //==========================================================================
    void testStft()
    {
        if (! section ("stft")) return;
        const auto ref = File (DELTA_MODEL_DIR).getChildFile ("reference.npz");
        const int L = 343980;
        DemucsStft stft (L);
        check (stft.getNumFrames() == 336, "T = ceil(L/hop)", String (stft.getNumFrames()));

        if (ref.existsAsFile())
        {
            auto npz = loadNpz (ref);
            auto& mix = npz["mix"];
            auto& spec = npz["spec"];
            check (mix.data.size() == (size_t) 2 * L && spec.data.size() == (size_t) 4 * nbins * 336, "referansedata lest",
                   String ((int) mix.data.size()) + " / " + String ((int) spec.data.size()));
            if (spec.data.size() == (size_t) 4 * nbins * 336)
            {
                std::vector<float> mine (spec.data.size());
                const float* x[2] = { mix.data.data(), mix.data.data() + L };
                stft.forward (x, mine.data());
                check (snrDb (spec.data.data(), mine.data(), (int) mine.size()) > 80.0, "STFT = HTDemucs._spec",
                       fmt (snrDb (spec.data.data(), mine.data(), (int) mine.size())));
            }
        }
        else
            printf ("  (hopper over sammenligning: %s mangler)\n", ref.getFullPathName().toRawUTF8());

        // band-limited (the network's spectrogram has no Nyquist bin)
        AudioBuffer<float> music (2, L);
        for (int i = 0; i < L; ++i)
            for (int c = 0; c < 2; ++c)
                music.setSample (c, i, 0.3f * (float) std::sin (0.013 * i + c) + 0.2f * (float) std::sin (0.9 * i) + 0.1f * (float) std::sin (2.6 * i + 2 * c));
        std::vector<float> spec ((size_t) 4 * nbins * stft.getNumFrames());
        const float* x[2] = { music.getReadPointer (0), music.getReadPointer (1) };
        stft.forward (x, spec.data());
        std::vector<float> l ((size_t) L), r ((size_t) L);
        float* o[2] = { l.data(), r.data() };
        stft.inverse (spec.data(), o);
        const int edge = 6 * hop;   // _spec crops 2 frames at each end, like HTDemucs itself
        const double s = jmin (snrDb (x[0] + edge, l.data() + edge, L - 2 * edge), snrDb (x[1] + edge, r.data() + edge, L - 2 * edge));
        check (s > 90.0, "iSTFT(STFT(x)) = x (innenfor kantene)", fmt (s));
    }


    void testResample()
    {
        if (! section ("resample")) return;
        AudioBuffer<float> a (1, 144000);
        for (int i = 0; i < a.getNumSamples(); ++i)
            a.setSample (0, i, 0.3f * (float) std::sin (0.031 * i) + 0.2f * (float) std::sin (0.77 * i + 1.0) + 0.1f * (float) std::sin (2.3 * i));
        auto b = resample (resample (a, 48000.0, 44100.0), 44100.0, 48000.0);
        const int n = jmin (a.getNumSamples(), b.getNumSamples()) - 2000;
        const double s = snrDb (a.getReadPointer (0) + 1000, b.getReadPointer (0) + 1000, n);
        check (b.getNumSamples() >= a.getNumSamples() && b.getNumSamples() <= a.getNumSamples() + 2, "lengde bevart",
               String (b.getNumSamples()) + " / " + String (a.getNumSamples()));
        check (s > 85.0, "48k -> 44,1k -> 48k uten tidsforskyvning", fmt (s));
    }

    void testChunking()
    {
        if (! section ("chunking")) return;
        // a short segment keeps this fast; the chunking logic is length-independent
        for (auto [overlap, shifts, name] : { std::tuple<float, int, const char*> { 0.25f, 0, "overlapp 25 %, ingen shift" },
                                              { 0.5f, 2, "overlapp 50 %, 2 shifts" },
                                              { 0.75f, 4, "overlapp 75 %, 4 shifts" } })
        {
            IdentityNet net (16384 * 8);
            auto mix = testMusic (44100.0, 9.3);
            std::array<AudioBuffer<float>, numModelSources> out;
            String err;
            int last = 0;
            const bool ok = separate (net, mix, out, { overlap, shifts }, [&] (float p) { last = (int) (p * 100); return true; }, err);
            double s = 0, leak = 0;
            if (ok)
            {
                const int e = shifts > 1 ? 0 : 6 * hop;   // without shifts the song's own edges are chunk edges
                const int cnt = mix.getNumSamples() - 2 * e;
                s = jmin (snrDb (mix.getReadPointer (0) + e, out[mOther].getReadPointer (0) + e, cnt),
                          snrDb (mix.getReadPointer (1) + e, out[mOther].getReadPointer (1) + e, cnt));
                leak = out[mVocals].getMagnitude (0, mix.getNumSamples());
            }
            check (ok && s > 55.0 && leak < 1.0e-6 && last == 100, name, fmt (s) + ", " + String (net.calls) + " kall");
        }

        IdentityNet net (16384);
        auto mix = testMusic (44100.0, 2.0);
        std::array<AudioBuffer<float>, numModelSources> out;
        String err;
        int calls = 0;
        const bool ok = separate (net, mix, out, { 0.25f, 0 }, [&] (float) { return ++calls < 3; }, err);
        check (! ok && err == "cancelled", "avbryt stopper jobben", err);
    }

    void testRefiner()
    {
        if (! section ("refiner")) return;
        const double sr = 48000.0;
        const int n = (int) (sr * 3.0);
        Random rng (7);
        // six "raw stems": distinct tones + noise; mix = their sum
        std::array<AudioBuffer<float>, numModelSources> raw;
        AudioBuffer<float> mix (2, n);
        mix.clear();
        const double freqs[] = { 0, 80, 1500, 300, 600, 1000 };
        for (int s = 0; s < numModelSources; ++s)
        {
            raw[(size_t) s].setSize (2, n);
            for (int i = 0; i < n; ++i)
            {
                float v = s == mDrums ? (std::fmod (i / sr, 0.5) < 0.02 ? (rng.nextFloat() - 0.5f) : 0.0f)
                                      : 0.15f * (float) std::sin (2 * MathConstants<double>::pi * freqs[s] * i / sr);
                raw[(size_t) s].setSample (0, i, v);
                raw[(size_t) s].setSample (1, i, s == mVocals ? v : 0.7f * v);
            }
            mix.addFrom (0, 0, raw[(size_t) s], 0, 0, n);
            mix.addFrom (1, 0, raw[(size_t) s], 1, 0, n);
        }
        // the network's estimate leaks a bit of bass into "other"
        AudioBuffer<float> leaky (raw[mOther]);
        leaky.addFrom (0, 0, raw[mBass], 0, 0, n, 0.3f);
        leaky.addFrom (1, 0, raw[mBass], 1, 0, n, 0.3f);

        auto runRefiner = [&] (RefineOptions o, std::array<AudioBuffer<float>, numStems>& stems, Analysis& an)
        {
            for (auto& b : stems) { b.setSize (2, n); b.clear(); }
            Refiner r (sr, n, o);
            int64 pos = 0;
            const bool ok = r.run (
                [&] (int which, int64 start, int cnt, float* l, float* rr)
                {
                    const auto& src = which == 0 ? mix : which == 1 + mOther ? leaky : raw[(size_t) (which - 1)];
                    for (int i = 0; i < cnt; ++i)
                    {
                        const int64 k = start + i;
                        l[i] = k >= 0 && k < n ? src.getSample (0, (int) k) : 0.0f;
                        rr[i] = k >= 0 && k < n ? src.getSample (1, (int) k) : 0.0f;
                    }
                },
                [&] (const float* const* const* st, int cnt)
                {
                    for (int s = 0; s < numStems; ++s)
                        for (int c = 0; c < 2; ++c)
                            stems[(size_t) s].copyFrom (c, (int) pos, st[s][c], cnt);
                    pos += cnt;
                    return true;
                },
                nullptr);
            an = r.analysis;
            return ok && pos == n;
        };

        std::array<AudioBuffer<float>, numStems> stems;
        Analysis an;
        bool ok = runRefiner ({ 0, false, 0.5f }, stems, an);
        const double raw0 = snrDb (raw[mVocals].getReadPointer (0), stems[vocals].getReadPointer (0), n);
        check (ok && raw0 > 80.0, "Forfining av: stemmene uendret", fmt (raw0));

        ok = runRefiner ({ 1, false, 0.5f }, stems, an);
        AudioBuffer<float> sum (2, n);
        sum.clear();
        for (auto& st : stems) { sum.addFrom (0, 0, st, 0, 0, n); sum.addFrom (1, 0, st, 1, 0, n); }
        const double sumSnr = snrDb (mix.getReadPointer (0), sum.getReadPointer (0), n);
        check (ok && sumSnr > 60.0, "Forfining myk: stemmene summerer til originalen", fmt (sumSnr));

        auto bassIn = [&] (const AudioBuffer<float>& b)
        {
            // energy at 80 Hz via correlation with the bass tone
            double c = 0;
            for (int i = 0; i < n; ++i) c += b.getSample (0, i) * raw[mBass].getSample (0, i);
            return std::abs (c) / n;
        };
        const double leakBefore = bassIn (leaky), leakSoft = bassIn (stems[other]);
        const AudioBuffer<float> refinedVocals (stems[vocals]);
        check (leakSoft < leakBefore, "Forfining myk øker ikke blødning (bass i «Resten»)",
               fmt (20 * std::log10 ((leakSoft + 1e-12) / leakBefore)));
        ok = runRefiner ({ 2, false, 0.5f }, stems, an);
        const double leakStrong = bassIn (stems[other]);
        check (ok && leakStrong < leakBefore * 0.1, "Forfining sterk demper blødning mer",
               fmt (20 * std::log10 ((leakStrong + 1e-12) / leakBefore)));

        // Overlapping stems: guitar and a louder vocal share a bin (2 Hz apart, so they beat). Soft keeps
        // the network's own guitar; masking the mix would give it the vocal's phase ("under water").
        {
            const auto keepV = raw[mVocals], keepG = raw[mGuitar], keepMix = mix;
            for (int i = 0; i < n; ++i)
                for (int c = 0; c < 2; ++c)
                {
                    const float v = 0.3f * (float) std::sin (2 * MathConstants<double>::pi * 440.0 * i / sr);
                    const float g = 0.15f * (float) std::sin (2 * MathConstants<double>::pi * 442.0 * i / sr);
                    mix.addSample (c, i, v + g - raw[mVocals].getSample (c, i) - raw[mGuitar].getSample (c, i));
                    raw[mVocals].setSample (c, i, v);
                    raw[mGuitar].setSample (c, i, g);
                }
            const bool ok1 = runRefiner ({ 1, false, 0.5f }, stems, an);
            const double soft = snrDb (raw[mGuitar].getReadPointer (0), stems[guitar].getReadPointer (0), n);
            runRefiner ({ 2, false, 0.5f }, stems, an);
            const double strong = snrDb (raw[mGuitar].getReadPointer (0), stems[guitar].getReadPointer (0), n);
            check (ok1 && soft > 30.0 && soft > strong + 10.0, "Forfining myk: gitar under vokal beholder fasen (ikke «under vann»)",
                   fmt (soft) + ", sterk " + fmt (strong));
            raw[mVocals] = keepV; raw[mGuitar] = keepG; mix = keepMix;
        }

        // vocal split: vocal stem is centred -> mostly lead
        ok = runRefiner ({ 1, true, 0.5f }, stems, an);
        const double lead = stems[vocals].getRMSLevel (0, 0, n), back = stems[backing].getRMSLevel (0, 0, n);
        check (ok && lead > 10.0 * back, "Lead/kor: sentrert vokal havner i lead", fmt (Decibels::gainToDecibels (lead / (back + 1e-9))));
        AudioBuffer<float> vsum (stems[vocals]);
        vsum.addFrom (0, 0, stems[backing], 0, 0, n);
        const double vs = snrDb (refinedVocals.getReadPointer (0), vsum.getReadPointer (0), n);
        check (vs > 40.0, "Lead + kor = vokal", fmt (vs));

        check (an.present[vocals] && an.present[bass] && an.present[drums], "analyse: stemmer med lyd er merket", "");
        // chosen instruments: vocals, bass, guitar only (like a song with no drums/keys)
        const int chosen = (1 << vocals) | (1 << bass) | (1 << guitar);
        for (int refineMode : { 0, 1, 2 })
        {
            ok = runRefiner ({ refineMode, false, 0.5f, chosen }, stems, an);
            AudioBuffer<float> tot (2, n);
            tot.clear();
            for (auto& st : stems) { tot.addFrom (0, 0, st, 0, 0, n); tot.addFrom (1, 0, st, 1, 0, n); }
            // raw mode keeps the network's own estimates (here with a deliberate leak), so compare with their sum
            AudioBuffer<float> want (mix);
            if (refineMode == 0)
            {
                want.clear();
                for (int m = 0; m < numModelSources; ++m)
                    want.addFrom (0, 0, m == mOther ? leaky : raw[(size_t) m], 0, 0, n);
            }
            const double sumSnr = snrDb (want.getReadPointer (0), tot.getReadPointer (0), n);
            const float unchosen = jmax (stems[drums].getMagnitude (0, n), stems[piano].getMagnitude (0, n), stems[other].getMagnitude (0, n));
            check (ok && sumSnr > 50.0 && unchosen == 0.0f,
                   (String (CharPointer_UTF8 ("bare valgte instrumenter, alt fordelt på dem (forfining ")) + String (refineMode) + ")").toRawUTF8(),
                   fmt (sumSnr) + ", uvalgte " + String (unchosen));
        }
        // the drum hits (not chosen) end up in the chosen stems, not lost
        ok = runRefiner ({ 1, false, 0.5f, chosen }, stems, an);
        {
            double hit = 0, rest = 0;
            for (int i = 0; i < n; ++i)
            {
                const float d = raw[mDrums].getSample (0, i);
                if (std::abs (d) > 0.01f) { hit += d * d; rest += std::pow (stems[vocals].getSample (0, i) + stems[bass].getSample (0, i) + stems[guitar].getSample (0, i)
                                                                         - (raw[mVocals].getSample (0, i) + raw[mBass].getSample (0, i) + raw[mGuitar].getSample (0, i)), 2.0); }
            }
            check (rest > 0.5 * hit, "lyd fra uvalgt instrument havner i de valgte", fmt (10 * std::log10 ((rest + 1e-12) / (hit + 1e-12))));
        }

        check (an.peakMax[bass].size() == (size_t) Analysis::numBuckets && an.spectro[bass].size() == (size_t) Analysis::numBuckets * Analysis::numBands,
               "analyse: bølge og spektrum laget", "");
    }

    void testTempoKey()
    {
        if (! section ("tempo og toneart")) return;
        for (double bpm : { 92.0, 128.0, 140.0 })
        {
            const double fps = 48000.0 / hop;
            std::vector<float> flux ((size_t) (fps * 30));
            Random rng (1);
            for (size_t i = 0; i < flux.size(); ++i)
            {
                const double beat = std::fmod (i / fps, 60.0 / bpm);
                flux[i] = (beat < 1.0 / fps ? 10.0f : 0.0f) + rng.nextFloat() * 0.5f;
            }
            const float est = estimateTempo (flux, fps);
            check (std::abs (est - bpm) < 1.5, ("tempo " + String (roundToInt (bpm)) + " BPM").toRawUTF8(), String (est, 1));
        }

        auto chromaOf = [] (std::initializer_list<int> notes)
        {
            std::array<double, 12> c {};
            for (int n : notes) c[(size_t) (n % 12)] += 1.0;
            return c;
        };
        float conf = 0;
        // C major: C E G + F A C + G B D
        auto cmaj = chromaOf ({ 0, 4, 7, 0, 4, 7, 5, 9, 0, 7, 11, 2, 0, 0, 7 });
        check (estimateKey (cmaj, conf) == 0, "toneart C-dur", Analysis::keyName (estimateKey (cmaj, conf)));
        // A minor: A C E + D F A + E G# B
        auto amin = chromaOf ({ 9, 0, 4, 9, 0, 4, 2, 5, 9, 4, 8, 11, 9, 9, 4 });
        check (estimateKey (amin, conf) == 12 + 9, "toneart A-moll", Analysis::keyName (estimateKey (amin, conf)));
    }

    //==========================================================================
    void testCoreML()
    {
        if (! section ("coreml")) return;
        const auto ref = File (DELTA_MODEL_DIR).getChildFile ("reference.npz");
        String err;
        auto t0 = Time::getMillisecondCounterHiRes();
        auto net = loadCoreMLNetwork (findBundledModel(), err);
        check (net != nullptr, "modellen lastes", net != nullptr ? fmt ((Time::getMillisecondCounterHiRes() - t0) / 1000.0, " s") : err);
        if (net == nullptr || ! ref.existsAsFile()) return;

        auto npz = loadNpz (ref);
        auto& mix = npz["mix"];
        auto& outRef = npz["out"];   // [6][2][L] from PyTorch
        const int L = net->getSegmentLength();
        AudioBuffer<float> in (2, L);
        in.copyFrom (0, 0, mix.data.data(), L);
        in.copyFrom (1, 0, mix.data.data() + L, L);

        // demucs' separate.py normalises before apply_model; the reference was made without,
        // so run the network core directly on one segment.
        DemucsStft stft (L);
        std::vector<float> spec ((size_t) 4 * nbins * stft.getNumFrames());
        const float* x[2] = { mix.data.data(), mix.data.data() + L };
        stft.forward (x, spec.data());
        std::vector<float> freq ((size_t) numModelSources * 4 * nbins * stft.getNumFrames()), time ((size_t) numModelSources * 2 * L);
        bool ok = net->run (mix.data.data(), spec.data(), freq.data(), time.data(), err);   // first run warms up the GPU
        t0 = Time::getMillisecondCounterHiRes();
        ok = ok && net->run (mix.data.data(), spec.data(), freq.data(), time.data(), err);
        const double dt = (Time::getMillisecondCounterHiRes() - t0) / 1000.0;
        check (ok, "Core ML kjører", ok ? fmt (dt, " s per 7,8 s") : err);
        if (! ok) return;

        double mixEnergy = 1e-20;
        for (int i = 0; i < L; ++i) mixEnergy += (double) mix.data[(size_t) i] * mix.data[(size_t) i];
        std::vector<float> l ((size_t) L), r ((size_t) L);
        for (int s = 0; s < numModelSources; ++s)
        {
            float* o[2] = { l.data(), r.data() };
            stft.inverse (freq.data() + (size_t) s * 4 * nbins * stft.getNumFrames(), o);
            for (int i = 0; i < L; ++i) l[(size_t) i] += time[(size_t) (s * 2) * L + i];
            const float* refL = outRef.data.data() + (size_t) (s * 2) * L;
            double e = 0;
            for (int i = 0; i < L; ++i) e += (double) refL[i] * refL[i];
            if (e / L < 1.0e-6) continue;   // silent source in the synthetic reference
            // A quiet source's SDR is dominated by fp16 noise, which varies with the GPU (GitHub's
            // virtual GPU is ~15-30 dB worse than Apple silicon); then the error is judged against the mix.
            const double sdr = snrDb (refL, l.data(), L);
            const double vsMix = sdr + 10.0 * std::log10 (mixEnergy / e);
            check (sdr > 30.0 || vsMix > 30.0, (String ("Core ML = PyTorch: ") + modelSourceKey (s)).toRawUTF8(),
                   fmt (sdr) + ", " + fmt (vsMix) + " under miksen");
        }
    }

    //==========================================================================
    /** Fake RoFormer: the whole mix goes to one stem ('target', network order) or 1/6 to each (-1). */
    struct StubMaskNet : MaskNetwork
    {
        StubMaskNet (int chunk, int t) : C (chunk), target (t) {}
        int getChunkLength() const override { return C; }
        bool run (const float*, float* mask, String&) override
        {
            const size_t per = (size_t) roformer::rows * getNumFrames() * 2;
            std::fill (mask, mask + per * roformer::numStems, 0.0f);
            for (int s = 0; s < roformer::numStems; ++s)
                if (target < 0 || s == target)
                    for (size_t k = 0; k < per; k += 2)
                        mask[(size_t) s * per + k] = target < 0 ? 1.0f / roformer::numStems : 1.0f;
            ++calls;
            return true;
        }
        int C, target, calls = 0;
    };

    /** 44.1 kHz test signal without DC/sub content (the model zeroes the DC bin). */
    AudioBuffer<float> highMusic (double seconds) { return testMusic (44100.0, seconds, 5); }

    void testRoformer()
    {
        if (! section ("roformer")) return;

        // chunking: masks of 1/6 -> stems sum to the mix; one target -> lands in the right source
        auto mix = highMusic (20.0);
        const int n = mix.getNumSamples();
        for (int overlaps : { 2, 4 })
        {
            StubMaskNet net (44100 * 4, -1);
            std::array<AudioBuffer<float>, numModelSources> out;
            String err;
            const bool ok = separateMasked (net, mix, out, overlaps, nullptr, err);
            AudioBuffer<float> sum (2, n);
            sum.clear();
            for (auto& b : out) for (int c = 0; c < 2; ++c) sum.addFrom (c, 0, b, c, 0, n);
            const double e = ok ? jmin (snrDb (mix.getReadPointer (0), sum.getReadPointer (0), n),
                                        snrDb (mix.getReadPointer (1), sum.getReadPointer (1), n)) : 0.0;
            check (ok && e > 50.0, (String ("RoFormer-segmentering summerer til miksen (overlapp ") + String (overlaps) + ")").toRawUTF8(),
                   fmt (e) + ", " + String (net.calls) + " segmenter");
        }
        {
            StubMaskNet net (44100 * 4, 4);   // network stem 4 = guitar
            std::array<AudioBuffer<float>, numModelSources> out;
            String err;
            separateMasked (net, mix, out, 2, nullptr, err);
            const double g = snrDb (mix.getReadPointer (0), out[mGuitar].getReadPointer (0), n);
            check (g > 50.0 && out[mBass].getMagnitude (0, n) < 1e-6f && out[mOther].getMagnitude (0, n) < 1e-6f,
                   "RoFormer-stemmene havner i riktig kilde (gitar)", fmt (g));
        }
        {
            // shorter than one chunk
            StubMaskNet net (44100 * 4, -1);
            std::array<AudioBuffer<float>, numModelSources> out;
            AudioBuffer<float> shortMix (2, 30000);
            for (int c = 0; c < 2; ++c) shortMix.copyFrom (c, 0, mix, c, 1000, 30000);
            String err;
            const bool ok = separateMasked (net, shortMix, out, 2, nullptr, err);
            AudioBuffer<float> sum (2, 30000);
            sum.clear();
            for (auto& b : out) sum.addFrom (0, 0, b, 0, 0, 30000);
            const double e = snrDb (shortMix.getReadPointer (0), sum.getReadPointer (0), 30000);
            check (ok && e > 40.0, "RoFormer: kortere enn ett segment", fmt (e));
        }

        // separating while recording: chunks done on a growing recording give exactly the same result
        {
            auto rec = testMusic (48000.0, 26.0, 61);              // as recorded at 48 kHz
            auto full = resample (rec, 48000.0, 44100.0);
            const int n44 = full.getNumSamples();
            // the 44.1 kHz version built piece by piece while "recording" = resampling it all afterwards
            Resampler rs (48000.0, 44100.0);
            AudioBuffer<float> pieces (2, n44);
            pieces.clear();
            int64 made = 0;
            for (int64 have = 7000; ; have = jmin<int64> (have + 37001, rec.getNumSamples()))
            {
                const int64 k1 = rs.safeOutputs (have);
                if (k1 > made)
                {
                    const int64 from = jmax<int64> (0, rs.firstInput (made));
                    const float* x[2] = { rec.getReadPointer (0) + from, rec.getReadPointer (1) + from };
                    float* y[2] = { pieces.getWritePointer (0) + made, pieces.getWritePointer (1) + made };
                    rs.process (x, 2, from, have, made, (int) (k1 - made), y);
                    made = k1;
                }
                if (have == rec.getNumSamples()) break;
            }
            bool same = true;
            for (int c = 0; c < 2; ++c)
                for (int i = 0; i < (int) made && same; ++i)
                    same = pieces.getSample (c, i) == full.getSample (c, i);
            check (same && made > n44 - 100, "resampling i biter under opptak = hele etterpå (bit for bit)",
                   String (made) + " av " + String (n44));

            auto runPrefix = [&] (StubMaskNet& net, const AudioBuffer<float>& mixSoFar, MaskedPrefix& p)
            {
                String e;
                for (int64 avail = 30000; ; avail = jmin<int64> (avail + 50000, mixSoFar.getNumSamples()))
                {
                    extendMaskedPrefix (net, p, 2, avail, [&] (int64 st, int nn, float* l, float* r)
                    {
                        std::copy (mixSoFar.getReadPointer (0) + st, mixSoFar.getReadPointer (0) + st + nn, l);
                        std::copy (mixSoFar.getReadPointer (1) + st, mixSoFar.getReadPointer (1) + st + nn, r);
                    }, nullptr, e);
                    if (avail == mixSoFar.getNumSamples()) break;
                }
            };
            auto identical = [] (const std::array<AudioBuffer<float>, numModelSources>& a, const std::array<AudioBuffer<float>, numModelSources>& b)
            {
                for (int m = 0; m < numModelSources; ++m)
                {
                    if (a[(size_t) m].getNumSamples() != b[(size_t) m].getNumSamples()) return false;
                    for (int c = 0; c < 2; ++c)
                        if (std::memcmp (a[(size_t) m].getReadPointer (c), b[(size_t) m].getReadPointer (c),
                                         sizeof (float) * (size_t) a[(size_t) m].getNumSamples()) != 0) return false;
                }
                return true;
            };

            StubMaskNet ref (44100 * 4, -1), early (44100 * 4, -1);
            std::array<AudioBuffer<float>, numModelSources> a, b;
            String e1, e2;
            separateMasked (ref, full, a, 2, nullptr, e1);
            MaskedPrefix p;
            runPrefix (early, full, p);
            const int before = early.calls, pdone = p.done;
            int reused = 0;
            separateMasked (early, full, b, 2, nullptr, e2, &p, &reused);
            check (reused > 0 && reused == pdone && identical (a, b) && early.calls == ref.calls,
                   "skilt under opptak + resten etterpå = alt etterpå (bit for bit)",
                   String (reused) + " av " + String (ref.calls) + " segmenter underveis, " + String (early.calls - before) + " etterpå");

            // the recording changed under an early chunk (played again with other audio): everything is redone
            MaskedPrefix p2;
            StubMaskNet early2 (44100 * 4, -1);
            runPrefix (early2, full, p2);
            auto changed = full;
            changed.setSample (0, 50000, changed.getSample (0, 50000) + 0.01f);
            std::array<AudioBuffer<float>, numModelSources> c1, c2;
            StubMaskNet ref2 (44100 * 4, -1);
            separateMasked (ref2, changed, c1, 2, nullptr, e1);
            int reused2 = -1;
            separateMasked (early2, changed, c2, 2, nullptr, e2, &p2, &reused2);
            check (reused2 == 0 && identical (c1, c2), "endret opptak: segmentene fra opptaket brukes ikke", String (reused2));
        }

        // exact against PyTorch (tools/convert_roformer.py writes the reference)
        const auto refFile = File (DELTA_MODEL_DIR).getChildFile ("roformer_reference.npz");
        if (! refFile.existsAsFile())
        {
            check (false, "RoFormer-referansen finnes", refFile.getFullPathName());
            return;
        }
        auto npz = loadNpz (refFile);
        auto& rmix = npz["mix"];
        auto& rspec = npz["spec"];
        auto& rmask = npz["mask"];
        auto& rout = npz["out"];
        const int C = rmix.shape[1];
        RoformerStft stft (C);
        const int T = stft.getNumFrames();
        std::vector<float> spec ((size_t) roformer::rows * T * 2);
        const float* x[2] = { rmix.data.data(), rmix.data.data() + C };
        stft.forward (x, spec.data());
        check (spec.size() == rspec.data.size(), "RoFormer-STFT har riktig form", String (T) + " rammer");
        if (spec.size() != rspec.data.size()) return;
        check (snrDb (rspec.data.data(), spec.data(), (int) spec.size()) > 100.0, "RoFormer-STFT = torch.stft",
               fmt (snrDb (rspec.data.data(), spec.data(), (int) spec.size())));

        std::vector<float> l ((size_t) C), r ((size_t) C);
        double worst = 1000.0;
        for (int s = 0; s < roformer::numStems; ++s)
        {
            float* o[2] = { l.data(), r.data() };
            stft.inverseMasked (spec.data(), rmask.data.data() + (size_t) s * roformer::rows * T * 2, o);
            const float* ref = rout.data.data() + (size_t) (s * 2) * C;
            double e = 0;
            for (int i = 0; i < C; ++i) e += (double) ref[i] * ref[i];
            if (e / C < 1.0e-8) continue;
            worst = jmin (worst, snrDb (ref, l.data(), C));
        }
        check (worst > 80.0, "RoFormer-iSTFT med maske = PyTorch-modellen", fmt (worst));

        String err;
        auto t0 = Time::getMillisecondCounterHiRes();
        auto net = loadCoreMLMaskNetwork (findBundledMaskModel(), err);
        check (net != nullptr, "RoFormer-modellen lastes", net != nullptr ? fmt ((Time::getMillisecondCounterHiRes() - t0) / 1000.0, " s") : err);
        if (net == nullptr) return;
        std::vector<float> mask ((size_t) roformer::numStems * roformer::rows * T * 2);
        bool ok = net->run (spec.data(), mask.data(), err);   // warm-up
        t0 = Time::getMillisecondCounterHiRes();
        ok = ok && net->run (spec.data(), mask.data(), err);
        const double dt = (Time::getMillisecondCounterHiRes() - t0) / 1000.0;
        check (ok, "RoFormer Core ML kjører", ok ? fmt (dt, " s per 13,4 s") : err);
        if (! ok) return;
        for (int s = 0; s < roformer::numStems; ++s)
        {
            float* o[2] = { l.data(), r.data() };
            stft.inverseMasked (spec.data(), mask.data() + (size_t) s * roformer::rows * T * 2, o);
            const float* ref = rout.data.data() + (size_t) (s * 2) * C;
            double e = 0;
            for (int i = 0; i < C; ++i) e += (double) ref[i] * ref[i];
            if (e / C < 1.0e-6) continue;   // (near) silent stem in the synthetic reference
            static const char* names[] = { "bass", "drums", "other", "vocals", "guitar", "piano" };
            const double sdr = snrDb (ref, l.data(), C);
            check (sdr > 30.0, (String ("RoFormer Core ML = PyTorch: ") + names[s]).toRawUTF8(), fmt (sdr));
        }
    }

    /** The processor uses the RoFormer when it is there and records it in the session. */
    void testProcessorRoformer()
    {
        if (! section ("prosessor roformer")) return;
        auto tmp = File::getSpecialLocation (File::tempDirectory).getChildFile ("DeltaRoformerTest.wav");
        auto music = testMusic (48000.0, 5.0, 21);
        {
            tmp.deleteFile();
            WavAudioFormat wav;
            auto* os = tmp.createOutputStream().release();
            std::unique_ptr<AudioFormatWriter> w (os != nullptr ? wav.createWriterFor (os, 48000.0, 2, 32, {}, 0) : nullptr);
            if (w != nullptr) w->writeFromAudioSampleBuffer (music, 0, music.getNumSamples());
            else delete os;
        }
        std::unique_ptr<AudioProcessor> base (createPluginFilter());
        auto& proc = *dynamic_cast<DeltaProcessor*> (base.get());
        auto net = std::make_shared<StubMaskNet> (44100 * 4, 0);   // everything -> bass
        proc.setMaskNetworkForTesting (net);
        proc.prepareToPlay (48000.0, 512);
        proc.loadFile (tmp);
        proc.waitForIdle (30000);
        proc.separate();
        proc.waitForIdle (120000);
        auto s = proc.getSession();
        check (s != nullptr && s->model == "roformer" && net->calls > 0 && s->readers[bass] != nullptr,
               "prosessoren bruker RoFormer-modellen", s != nullptr ? s->model + ", " + String (net->calls) + " segmenter" : proc.getJobStatus().error);
        if (s != nullptr)
        {
            auto xml = parseXML (s->dir.getChildFile ("session.xml"));
            check (xml != nullptr && xml->getStringAttribute ("model") == "roformer", "modellen lagres i økten", "");

            // SKILL PÅ NYTT without a pending source: the session's own recording is separated again
            const int callsBefore = net->calls;
            proc.separate();
            proc.waitForIdle (120000);
            auto again = proc.getSession();
            bool same = again != nullptr && again->id != s->id && again->length == s->length && net->calls > callsBefore;
            if (same && again->readers[bass] != nullptr && s->readers[bass] != nullptr)
            {
                AudioBuffer<float> a (2, 4096), b (2, 4096);
                again->readers[bass]->read (&a, 0, 4096, 48000, true, true);
                s->readers[bass]->read (&b, 0, 4096, 48000, true, true);
                same = snrDb (b.getReadPointer (0), a.getReadPointer (0), 4096) > 60.0;
            }
            check (same, "SKILL PÅ NYTT skiller det lagrede opptaket igjen", again != nullptr ? again->id : proc.getJobStatus().error);

            auto rs = proc.getRenderSettings();
            rs.refine = rs.refine == 2 ? 1 : 2;
            proc.setRenderSettings (rs);
            proc.waitForIdle (60000);
            auto re = proc.getSession();
            check (re != nullptr && again != nullptr && re->id == again->id && re->version > again->version && re->model == "roformer",
                   "ny etterbehandling husker modellen", re != nullptr ? re->model : String());

            proc.clearSession();
            proc.waitForIdle (10000);
            for (auto& made : { s, again })   // only the sessions this test made
                if (made != nullptr && made->dir.getParentDirectory() == Session::rootDirectory() && made->dir.getFileName() == made->id)
                    made->dir.deleteRecursively();
        }
        tmp.deleteFile();
    }

    //==========================================================================
    struct MockPlayHead : AudioPlayHead
    {
        bool playing = false;
        int64 pos = 0;
        Optional<PositionInfo> getPosition() const override
        {
            PositionInfo p;
            p.setIsPlaying (playing);
            p.setTimeInSamples (pos);
            p.setTimeInSeconds ((double) pos / 48000.0);
            return p;
        }
    };

    //==========================================================================
    /** Writes 'b' as a float WAV in the temp folder. */
    File writeTempWav (const String& name, const AudioBuffer<float>& b, double sr)
    {
        auto f = File::getSpecialLocation (File::tempDirectory).getChildFile (name);
        f.deleteFile();
        WavAudioFormat wav;
        auto* os = f.createOutputStream().release();
        std::unique_ptr<AudioFormatWriter> w (os != nullptr ? wav.createWriterFor (os, sr, (unsigned int) b.getNumChannels(), 32, {}, 0) : nullptr);
        if (w != nullptr) w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
        else delete os;
        return f;
    }

    struct SlowMaskNet : StubMaskNet
    {
        using StubMaskNet::StubMaskNet;
        bool run (const float* spec, float* mask, String& e) override { Thread::sleep (150); return StubMaskNet::run (spec, mask, e); }
    };

    void deleteTestSession (std::shared_ptr<const Session> s)
    {
        if (s != nullptr && s->dir.getParentDirectory() == Session::rootDirectory() && s->dir.getFileName() == s->id)
            s->dir.deleteRecursively();
    }

    void testRobustness()
    {
        if (! section ("robusthet")) return;

        // 96 kHz project, 44.1 kHz file: resampled in and out of the model's 44.1 kHz
        {
            auto music = testMusic (44100.0, 6.0, 31);
            auto f = writeTempWav ("DeltaRate.wav", music, 44100.0);
            std::unique_ptr<AudioProcessor> base (createPluginFilter());
            auto& proc = *dynamic_cast<DeltaProcessor*> (base.get());
            proc.setMaskNetworkForTesting (std::make_shared<StubMaskNet> (44100 * 4, 4));   // all -> guitar
            proc.setRateAndBufferSizeDetails (96000.0, 256);
            proc.prepareToPlay (96000.0, 256);
            proc.loadFile (f);
            proc.waitForIdle (30000);
            proc.separate();
            proc.waitForIdle (120000);
            auto s = proc.getSession();
            bool ok = s != nullptr && std::abs (s->sampleRate - 96000.0) < 1.0 && s->readers[guitar] != nullptr;
            double e = 0.0;
            if (ok)
            {
                // compare against the source as stored (the file resampled to 96 kHz)
                auto src = openReader (s->sourceFile());
                AudioBuffer<float> a (2, 8192), b (2, 8192);
                src->read (&a, 0, 8192, 96000, true, true);
                a.applyGain (4.0f);
                s->readers[guitar]->read (&b, 0, 8192, 96000, true, true);
                e = snrDb (a.getReadPointer (0), b.getReadPointer (0), 8192);
                ok = e > 40.0;
            }
            check (ok, "96 kHz i Logic: inn og ut av modellens 44,1 kHz", fmt (e));
            proc.clearSession();
            proc.waitForIdle (10000);
            deleteTestSession (s);
            f.deleteFile();
        }

        // mono track: capture and playback on one channel
        {
            std::unique_ptr<AudioProcessor> base (createPluginFilter());
            auto& proc = *dynamic_cast<DeltaProcessor*> (base.get());
            proc.setMaskNetworkForTesting (std::make_shared<StubMaskNet> (44100 * 4, 0));
            AudioProcessor::BusesLayout mono;
            mono.inputBuses.add (AudioChannelSet::mono());
            mono.outputBuses.add (AudioChannelSet::mono());
            const bool layoutOk = proc.setBusesLayout (mono);
            MockPlayHead ph;
            proc.setPlayHead (&ph);
            proc.setRateAndBufferSizeDetails (48000.0, 512);
            proc.prepareToPlay (48000.0, 512);
            auto music = testMusic (48000.0, 4.0, 41);
            MidiBuffer midi;
            proc.startCapture();
            ph.playing = true;
            for (int i = 0; i + 512 <= music.getNumSamples(); i += 512)
            {
                AudioBuffer<float> b (1, 512);
                b.copyFrom (0, 0, music, 0, i, 512);
                ph.pos = i;
                proc.processBlock (b, midi);
                if (i % (512 * 50) == 0) Thread::sleep (10);
            }
            ph.playing = false;
            AudioBuffer<float> stop (1, 512);
            proc.processBlock (stop, midi);
            Thread::sleep (50);
            proc.stopCapture (true);
            proc.waitForIdle (120000);
            auto s = proc.getSession();
            float peak = 0.0f;
            if (s != nullptr)
            {
                AudioBuffer<float> b (1, 512);
                b.clear();
                ph.playing = true;
                for (int k = 0; k < 20; ++k) { ph.pos = 48000 + k * 512; b.clear(); proc.processBlock (b, midi); }
                peak = b.getMagnitude (0, 512);
            }
            check (layoutOk && s != nullptr && peak > 0.05f, "mono-spor: opptak og avspilling", String (peak));
            proc.clearSession();
            proc.waitForIdle (10000);
            deleteTestSession (s);
        }

        // separating while Logic plays: most chunks are done before it stops
        {
            std::unique_ptr<AudioProcessor> base (createPluginFilter());
            auto& proc = *dynamic_cast<DeltaProcessor*> (base.get());
            auto net = std::make_shared<StubMaskNet> (44100 * 4, -1);
            proc.setMaskNetworkForTesting (net);
            MockPlayHead ph;
            proc.setPlayHead (&ph);
            proc.setRateAndBufferSizeDetails (48000.0, 512);
            proc.prepareToPlay (48000.0, 512);
            auto music = testMusic (48000.0, 30.0, 71);
            MidiBuffer midi;
            proc.startCapture();
            ph.playing = true;
            double during = 0.0;
            for (int i = 0; i + 512 <= music.getNumSamples(); i += 512)
            {
                AudioBuffer<float> b (2, 512);
                for (int c = 0; c < 2; ++c) b.copyFrom (c, 0, music, c, i, 512);
                ph.pos = 96000 + i;
                proc.processBlock (b, midi);
                if (i % (512 * 40) == 0) Thread::sleep (8);   // ~2.5x real time
            }
            // the test plays faster than real time: give the separation time to catch up (a busy
            // machine, e.g. during the build, may be slower than the feed)
            for (int k = 0; k < 300 && proc.getPreSeparatedSeconds() < 23.0; ++k)
                Thread::sleep (100);
            Thread::sleep (300);
            during = proc.getPreSeparatedSeconds();
            const int callsBefore = net->calls;
            ph.playing = false;
            AudioBuffer<float> stop (2, 512);
            proc.processBlock (stop, midi);
            proc.stopCapture (true);
            proc.waitForIdle (120000);
            const int callsAfter = net->calls - callsBefore;
            auto s = proc.getSession();
            double e = 0.0;
            if (s != nullptr)
            {
                // stems sum to the recording (1/6 masks), so nothing went missing or doubled
                AudioBuffer<float> sum (2, 48000), stem (2, 48000);
                sum.clear();
                for (int st : { vocals, drums, bass, guitar, piano, other })
                    if (s->readers[(size_t) st] != nullptr)
                    {
                        s->readers[(size_t) st]->read (&stem, 0, 48000, 10 * 48000, true, true);
                        for (int c = 0; c < 2; ++c) sum.addFrom (c, 0, stem, c, 0, 48000);
                    }
                e = snrDb (music.getReadPointer (0) + 10 * 48000, sum.getReadPointer (0), 48000);
            }
            check (s != nullptr && during > 10.0 && callsAfter <= 4 && e > 40.0,
                   "opptak: skilles mens Logic spiller, bare de siste segmentene etterpå",
                   fmt (during, " s underveis, ") + String (callsAfter) + " segmenter etterpå, " + fmt (e)
                   + (s == nullptr ? " – ingen økt: " + proc.getJobStatus().text + proc.getJobStatus().error : String()));
            proc.clearSession();
            proc.waitForIdle (10000);
            deleteTestSession (s);
        }

        // offline bounce: the host sends a whole song as fast as it can; nothing may be lost
        {
            std::unique_ptr<AudioProcessor> base (createPluginFilter());
            auto& proc = *dynamic_cast<DeltaProcessor*> (base.get());
            proc.setMaskNetworkForTesting (std::make_shared<StubMaskNet> (44100 * 4, -1));
            MockPlayHead ph;
            proc.setPlayHead (&ph);
            proc.setRateAndBufferSizeDetails (48000.0, 1024);
            proc.prepareToPlay (48000.0, 1024);
            proc.setNonRealtime (true);
            auto music = testMusic (48000.0, 60.0, 81);   // 2.9 M samples: more than the capture ring holds
            MidiBuffer midi;
            proc.startCapture();
            ph.playing = true;
            const auto t0 = Time::getMillisecondCounterHiRes();
            for (int i = 0; i + 1024 <= music.getNumSamples(); i += 1024)
            {
                AudioBuffer<float> b (2, 1024);
                for (int c = 0; c < 2; ++c) b.copyFrom (c, 0, music, c, i, 1024);
                ph.pos = i;
                proc.processBlock (b, midi);
            }
            const double feed = (Time::getMillisecondCounterHiRes() - t0) / 1000.0;
            ph.playing = false;
            AudioBuffer<float> stop (2, 1024);
            proc.processBlock (stop, midi);
            proc.stopCapture (true);
            proc.waitForIdle (120000);
            auto s = proc.getSession();
            double e = 0.0;
            if (s != nullptr)
            {
                auto src = openReader (s->sourceFile());
                AudioBuffer<float> a (2, (int) src->lengthInSamples);
                src->read (&a, 0, a.getNumSamples(), 0, true, true);
                a.applyGain (4.0f);
                const int n = jmin (a.getNumSamples(), (music.getNumSamples() / 1024) * 1024);
                e = a.getNumSamples() == (music.getNumSamples() / 1024) * 1024 ? snrDb (music.getReadPointer (0), a.getReadPointer (0), n) : 0.0;
            }
            check (s != nullptr && e > 100.0 && proc.getJobStatus().text.contains ("mistet") == false,
                   "offline bounce: hele opptaket kommer med, ingen blokker mistet",
                   fmt (feed, " s for 60 s, ") + fmt (e));
            proc.clearSession();
            proc.waitForIdle (10000);
            deleteTestSession (s);
        }

        // cancel in the middle of a separation: nothing is left behind
        {
            auto music = testMusic (44100.0, 30.0, 51);
            auto f = writeTempWav ("DeltaCancel.wav", music, 44100.0);
            std::unique_ptr<AudioProcessor> base (createPluginFilter());
            auto& proc = *dynamic_cast<DeltaProcessor*> (base.get());
            proc.setMaskNetworkForTesting (std::make_shared<SlowMaskNet> (44100 * 4, -1));
            proc.prepareToPlay (44100.0, 512);
            proc.loadFile (f);
            proc.waitForIdle (30000);
            const auto before = Session::rootDirectory().findChildFiles (File::findDirectories, false).size();
            proc.separate();
            Thread::sleep (600);
            proc.cancelJob();
            const bool idle = proc.waitForIdle (20000);
            const auto after = Session::rootDirectory().findChildFiles (File::findDirectories, false).size();
            check (idle && proc.getSession() == nullptr && after == before && proc.hasPendingSource(),
                   "avbryt midt i skillingen: ingen rester, kilden kan skilles igjen",
                   proc.getJobStatus().text + " (" + String (before) + " -> " + String (after) + ")");
            f.deleteFile();
        }
    }


    void testProcessor()
    {
        if (! section ("prosessor")) return;
        std::unique_ptr<AudioProcessor> base (createPluginFilter());
        auto& proc = *dynamic_cast<DeltaProcessor*> (base.get());
        auto net = std::make_shared<IdentityNet> (16384 * 4);
        proc.setNetworkForTesting (net);
        MockPlayHead ph;
        proc.setPlayHead (&ph);
        proc.setRateAndBufferSizeDetails (48000.0, 512);
        proc.prepareToPlay (48000.0, 512);

        auto music = testMusic (48000.0, 6.0, 11);
        const int64 start = 96000 + 123;   // capture starts 2 s (+123 samples) into the project
        MidiBuffer midi;
        AudioBuffer<float> block (2, 512);

        proc.startCapture();
        ph.playing = true;
        for (int i = 0; i < music.getNumSamples(); i += 512)
        {
            const int n = jmin (512, music.getNumSamples() - i);
            AudioBuffer<float> b (2, n);
            b.copyFrom (0, 0, music, 0, i, n);
            b.copyFrom (1, 0, music, 1, i, n);
            ph.pos = start + i;
            proc.processBlock (b, midi);
            if (i % (512 * 50) == 0) Thread::sleep (15); // let the capture thread drain
        }
        ph.playing = false;
        proc.processBlock (block, midi);
        Thread::sleep (50);
        proc.stopCapture (true);
        const bool done = proc.waitForIdle (120000);
        auto s = proc.getSession();
        check (done && s != nullptr, "opptak -> skilling -> økt", s != nullptr ? s->dir.getFileName() : proc.getJobStatus().error);
        if (s == nullptr) return;
        check (s->timelineStart == start && s->length == music.getNumSamples(), "opptaket ligger riktig i tidslinjen",
               String (s->timelineStart) + " / " + String (s->length));

        // play back from the timeline: output must equal what was recorded, sample-aligned
        auto playFrom = [&] (int64 hostPos, int n, float inputValue)
        {
            AudioBuffer<float> b (2, n);
            for (int c = 0; c < 2; ++c) FloatVectorOperations::fill (b.getWritePointer (c), inputValue, n);
            ph.playing = true;
            ph.pos = hostPos;
            for (int warm = 0; warm < 40; ++warm) { AudioBuffer<float> w (2, 64); w.clear(); ph.pos = hostPos - 64 * (40 - warm); proc.processBlock (w, midi); }
            ph.pos = hostPos;
            proc.processBlock (b, midi);
            return b;
        };
        const int64 at = start + 48000;
        auto out = playFrom (at, 512, 0.5f);
        const double al = snrDb (music.getReadPointer (0) + 48000, out.getReadPointer (0), 512);
        check (al > 50.0, "avspilling i takt med tidslinjen", fmt (al));

        auto before = playFrom (1000, 256, 0.25f);
        check (std::abs (before.getSample (0, 100) - 0.25f) < 1e-6f, "utenfor opptaket slippes sporet gjennom", String (before.getSample (0, 100)));

        auto* muteOther = proc.apvts.getParameter (ParamIDs::mute (other));
        muteOther->setValueNotifyingHost (1.0f);
        for (int k = 0; k < 10; ++k) playFrom (at, 512, 0.0f); // let the fade settle
        out = playFrom (at + 5120, 512, 0.0f);
        check (out.getMagnitude (0, 512) < 1e-4f, "mute fjerner stemmen", String (out.getMagnitude (0, 512)));
        muteOther->setValueNotifyingHost (0.0f);

        // A/B original
        proc.apvts.getParameter (ParamIDs::listen)->setValueNotifyingHost (1.0f);
        out = playFrom (at, 256, 0.3f);
        check (std::abs (out.getSample (0, 10) - 0.3f) < 1e-6f, "ORIGINAL lytter til sporet", String (out.getSample (0, 10)));
        proc.apvts.getParameter (ParamIDs::listen)->setValueNotifyingHost (0.0f);

        // preview transport with the host stopped
        ph.playing = false;
        proc.setPreviewPlaying (true);
        AudioBuffer<float> pv (2, 512);
        for (int k = 0; k < 8; ++k) { pv.clear(); proc.processBlock (pv, midi); }   // gains settle
        proc.seek (1.0);
        pv.clear();
        proc.processBlock (pv, midi);
        const double pvs = snrDb (music.getReadPointer (0) + 48000, pv.getReadPointer (0), 512);
        check (pvs > 50.0, "forhåndslytting når Logic står stille", fmt (pvs));
        proc.setPreviewPlaying (false);

        // re-render with lead/backing split
        auto rs = proc.getRenderSettings();
        rs.splitVocals = true;
        rs.refine = 2;
        proc.setRenderSettings (rs);
        proc.waitForIdle (60000);
        auto s2 = proc.getSession();
        check (s2 != nullptr && s2->version == 2 && s2->readers[backing] != nullptr, "ny etterbehandling uten ny skilling",
               s2 != nullptr ? "v" + String (s2->version) : String ("ingen"));
        check (! s->versionDir (1).exists(), "gammel versjon ryddet bort", "");
        if (s2 != nullptr)
        {
            // files handed to Logic (tracks or a dragged stem) survive later re-renders
            const auto logicFile = s2->versionDir (2).getChildFile ("Logic/x.wav");
            logicFile.create();
            rs.refine = 1;
            proc.setRenderSettings (rs);
            proc.waitForIdle (60000);
            auto s3 = proc.getSession();
            const bool keptLogic = logicFile.existsAsFile() && s3->version == 3;
            s3->markVersionInUse();
            rs.refine = 2;
            proc.setRenderSettings (rs);
            proc.waitForIdle (60000);
            check (keptLogic && s->versionDir (3).exists() && proc.getSession()->version == 4,
                   "filer som er dratt til Logic slettes ikke ved ny etterbehandling", "v" + String (proc.getSession()->version));
        }

        rs.instruments = (1 << vocals) | (1 << bass) | (1 << guitar);
        proc.setRenderSettings (rs);
        proc.waitForIdle (60000);
        auto s4 = proc.getSession();
        check (s4 != nullptr && s4->readers[drums] == nullptr && s4->readers[piano] == nullptr && s4->readers[other] == nullptr
                   && s4->readers[guitar] != nullptr && s4->readers[bass] != nullptr,
               "instrumentvalg: bare valgte spor lages, uten ny skilling", s4 != nullptr ? "v" + String (s4->version) : String ("ingen"));
        rs.instruments = allInstruments;
        rs.splitVocals = true;
        proc.setRenderSettings (rs);
        proc.waitForIdle (60000);
        s2 = proc.getSession();

        // stems on their own tracks in Logic: files start at bar 1 (silence up to the recording)
        {
            proc.prepareLogicTracks();
            proc.waitForIdle (60000);
            auto files = proc.getLogicTrackFiles();
            auto cur = proc.getSession();
            // the test network puts everything in "other": only stems with audio get a track
            bool ok = cur != nullptr && files.size() == 1 && files[0].contains ("Resten");
            String detail = String (files.size()) + " filer";
            if (ok)
            {
                std::unique_ptr<AudioFormatReader> rd (openReader (File (files[0])));
                ok = rd != nullptr && rd->lengthInSamples == cur->timelineStart + cur->length && rd->usesFloatingPointData
                     && rd->metadataValues[WavAudioFormat::bwavTimeReference].getLargeIntValue() == (int64) (3600.0 * cur->sampleRate);
                if (ok)
                {
                    AudioBuffer<float> head (2, 1024), a (2, 512), b (2, 512);
                    rd->read (&head, 0, 1024, 1000, true, true);
                    rd->read (&a, 0, 512, cur->timelineStart + 48000, true, true);
                    cur->readers[other]->read (&b, 0, 512, 48000, true, true);
                    const double e = snrDb (b.getReadPointer (0), a.getReadPointer (0), 512);
                    ok = head.getMagnitude (0, 1024) == 0.0f && (b.getMagnitude (0, 512) < 1e-9f || e > 100.0);
                    detail << ", starter ved takt 1, " << fmt (e);
                }
            }
            check (ok, "spor for Logic: én fil per stemme, på riktig sted fra takt 1", detail);

            // DEMP SPORET: Delta's own track goes silent (with a short fade), and is saved with the project
            proc.setTrackMuted (true);
            AudioBuffer<float> mb (2, 512);
            ph.playing = true;
            for (int k = 0; k < 8; ++k)
            {
                for (int c = 0; c < 2; ++c) FloatVectorOperations::fill (mb.getWritePointer (c), 0.5f, 512);
                ph.pos = 1000 + k * 512;   // outside the recording: the input would pass through
                proc.processBlock (mb, midi);
            }
            ph.playing = false;
            MemoryBlock ms;
            proc.getStateInformation (ms);
            std::unique_ptr<AudioProcessor> pm (createPluginFilter());
            pm->setStateInformation (ms.getData(), (int) ms.getSize());
            const bool restored = dynamic_cast<DeltaProcessor*> (pm.get())->isTrackMuted();
            check (mb.getMagnitude (0, 512) == 0.0f && restored, "DEMP SPORET gjør sporet stille og lagres i prosjektet",
                   String (mb.getMagnitude (0, 512)));
            proc.setTrackMuted (false);
        }

        // state: a new instance loads the same session from disk
        MemoryBlock state;
        proc.getStateInformation (state);
        std::unique_ptr<AudioProcessor> base2 (createPluginFilter());
        auto& p2 = *dynamic_cast<DeltaProcessor*> (base2.get());
        p2.setNetworkForTesting (net);
        p2.prepareToPlay (48000.0, 512);
        p2.setStateInformation (state.getData(), (int) state.getSize());
        p2.waitForIdle (30000);
        auto s3 = p2.getSession();
        check (s3 != nullptr && s3->id == s->id && s2 != nullptr && s3->version == s2->version && s3->analysis != nullptr, "prosjektet åpnes igjen med stemmene",
               s3 != nullptr ? s3->id : p2.getJobStatus().error);

        // editor smoke test
        {
            std::unique_ptr<AudioProcessorEditor> ed (proc.createEditor());
            ed->setSize (DeltaEditor::designW, DeltaEditor::designH);
            Image img (Image::ARGB, ed->getWidth(), ed->getHeight(), true);
            Graphics g (img);
            ed->paintEntireComponent (g, true);
            check (true, "editoren tegnes", "");
            if (auto* dir = getenv ("DELTA_SCREENSHOT"))
            {
                const File shot { String (CharPointer_UTF8 (dir)) };
                FileOutputStream os (shot);
                os.setPosition (0);
                os.truncate();
                PNGImageFormat().writeImageToStream (img, os);
            }
        }

        // cleanup the test session
        const auto dir = s->dir;
        base2.reset();
        p2.waitForIdle (1000);
        proc.clearSession();
        proc.waitForIdle (5000);
        s.reset(); s2.reset(); s3.reset();
        base.reset();
        dir.deleteRecursively();
    }

    /** Real separation through the processor, then a picture of the editor (docs/screenshot.png). */
    int screenshot (const File& audio, const File& png, bool spectrum)
    {
        auto proc = std::make_unique<DeltaProcessor>();
        proc->prepareToPlay (48000.0, 512);
        proc->setRateAndBufferSizeDetails (48000.0, 512);
        auto rs = proc->getRenderSettings();
        rs.quality = 0;
        if (auto* only = getenv ("DELTA_INSTRUMENTS")) rs.instruments = String (only).getIntValue();
        proc->setRenderSettings (rs);
        proc->loadFile (audio);
        proc->waitForIdle (60000);
        proc->separate();
        proc->waitForIdle (600000);
        auto s = proc->getSession();
        if (s == nullptr) { printf ("feil: %s\n", proc->getJobStatus().error.toRawUTF8()); return 1; }
        proc->apvts.getParameter (ParamIDs::mute (vocals))->setValueNotifyingHost (1.0f);
        proc->apvts.getParameter (ParamIDs::level (piano))->setValueNotifyingHost (proc->apvts.getParameter (ParamIDs::level (piano))->convertTo0to1 (-4.0f));
        proc->apvts.getParameter (ParamIDs::pan (guitar))->setValueNotifyingHost (0.35f);
        proc->setLoop (8.0, 14.0, true);
        proc->seek (10.6);
        {
            std::unique_ptr<AudioProcessorEditor> ed (proc->createEditor());
            ed->setSize (DeltaEditor::designW, DeltaEditor::designH);
            AudioBuffer<float> b (2, 512);
            MidiBuffer m;
            proc->processBlock (b, m);
            MessageManager::getInstance()->runDispatchLoopUntil (300);
            if (spectrum)
                for (auto* child : ed->getChildren())
                    if (auto* btn = dynamic_cast<Button*> (child->findChildWithID ("viewSpec"))) btn->triggerClick();
            MessageManager::getInstance()->runDispatchLoopUntil (300);
            Image img (Image::ARGB, ed->getWidth() * 2, ed->getHeight() * 2, true);
            Graphics g (img);
            g.addTransform (AffineTransform::scale (2.0f));
            ed->paintEntireComponent (g, true);
            png.deleteFile();
            FileOutputStream os (png);
            PNGImageFormat().writeImageToStream (img, os);
            printf ("BPM %.1f, toneart %s, %s\n", s->analysis->bpm, Analysis::keyName (s->analysis->key).toRawUTF8(), png.getFullPathName().toRawUTF8());
        }
        const auto dir = s->dir;
        s.reset();
        proc.reset();
        dir.deleteRecursively();
        return 0;
    }

    void testAutoCapture()
    {
        if (! section ("autoopptak")) return;
        auto pump = [] (int ms) { MessageManager::getInstance()->runDispatchLoopUntil (ms); };
        MidiBuffer midi;

        {
            DeltaProcessor proc;
            proc.setNetworkForTesting (std::make_shared<IdentityNet> (16384 * 4));
            MockPlayHead ph;
            proc.setPlayHead (&ph);
            proc.prepareToPlay (48000.0, 512);
            check (! proc.isCapturing(), "venter litt på lagret prosjekt før opptak", "");
            pump (1900);
            check (proc.isCapturing() && proc.isAutoCapture(), "satt inn uten stemmer: opptak klart av seg selv", "");

            // an accidental short play/stop keeps recording
            auto music = testMusic (48000.0, 4.0, 2);
            auto play = [&] (int64 from, int n)
            {
                ph.playing = true;
                for (int i = 0; i < n; i += 512)
                {
                    AudioBuffer<float> b (2, 512);
                    for (int c = 0; c < 2; ++c) b.copyFrom (c, 0, music, c, (int) ((from + i) % (music.getNumSamples() - 512)), 512);
                    ph.pos = from + i;
                    proc.processBlock (b, midi);
                    if ((i / 512) % 40 == 0) Thread::sleep (10);
                }
                ph.playing = false;
                AudioBuffer<float> b (2, 512);
                b.clear();
                proc.processBlock (b, midi);
                Thread::sleep (40);
                pump (200);
            };
            play (0, 48000);
            check (proc.isCapturing() && ! proc.hasPendingSource(), "kort play/stopp (1 s): fortsetter opptaket", String (proc.getCapturedSeconds(), 1) + " s");
            play (48000, 48000 * 2);
            const bool started = proc.hasPendingSource() || ! proc.waitForIdle (1) || proc.getSession() != nullptr;
            check (! proc.isCapturing() && started, "stopp etter 3 s: skilling starter", String (proc.getCapturedSeconds(), 1) + " s");
            proc.waitForIdle (60000);
            auto s = proc.getSession();
            check (s != nullptr && s->length == 48000 + (48000 * 2 + 511) / 512 * 512 /* whole blocks */, "hele opptaket (begge pass) ble skilt", s != nullptr ? String (s->length) : String ("ingen"));
            if (s != nullptr)
            {
                const auto dir = s->dir;
                s.reset();
                proc.clearSession();
                proc.waitForIdle (5000);
                dir.deleteRecursively();
            }
        }

        {
            // Logic stops calling the plug-in when the track's regions end: no "stopped" block comes
            DeltaProcessor proc;
            proc.setNetworkForTesting (std::make_shared<IdentityNet> (16384 * 4));
            MockPlayHead ph;
            proc.setPlayHead (&ph);
            proc.prepareToPlay (48000.0, 512);
            proc.startCapture();
            auto music = testMusic (48000.0, 3.0, 4);
            ph.playing = true;
            for (int i = 0; i + 512 <= music.getNumSamples(); i += 512)
            {
                AudioBuffer<float> b (2, 512);
                for (int c = 0; c < 2; ++c) b.copyFrom (c, 0, music, c, i, 512);
                ph.pos = 192000 + i;
                proc.processBlock (b, midi);
                if ((i / 512) % 40 == 0) Thread::sleep (10);
            }
            const bool stillRecording = proc.isCapturing();
            pump (2200);   // no more blocks
            const bool started = ! proc.isCapturing() && (proc.hasPendingSource() || ! proc.waitForIdle (1) || proc.getSession() != nullptr);
            proc.waitForIdle (60000);
            auto s = proc.getSession();
            check (stillRecording && started && s != nullptr && s->timelineStart == 192000,
                   "Logic slutter å kalle pluginen etter regionen: skilles likevel", s != nullptr ? String (s->length) : String ("ingen"));
            if (s != nullptr)
            {
                const auto dir = s->dir;
                s.reset();
                proc.clearSession();
                proc.waitForIdle (5000);
                dir.deleteRecursively();
            }
        }

        {
            // a saved project with stems: no automatic recording
            DeltaProcessor proc;
            proc.setNetworkForTesting (std::make_shared<IdentityNet> (16384 * 4));
            proc.prepareToPlay (48000.0, 512);
            ValueTree st ("Delta");
            st.setProperty ("session", "finnes-ikke", nullptr);
            MemoryBlock mb;
            if (auto xml = st.createXml()) AudioProcessor::copyXmlToBinary (*xml, mb);
            proc.setStateInformation (mb.getData(), (int) mb.getSize());
            pump (1900);
            check (! proc.isCapturing(), "lagret prosjekt med stemmer: ikke opptak", "");
            proc.waitForIdle (5000);
        }

        {
            // a dropped file replaces the not-yet-started recording
            DeltaProcessor proc;
            proc.prepareToPlay (48000.0, 512);
            pump (1900);
            const auto f = File::createTempFile (".wav");
            {
                auto w = createWriter (f, 48000.0, false);
                auto m = testMusic (48000.0, 1.0);
                w->writeFromAudioSampleBuffer (m, 0, m.getNumSamples());
            }
            proc.loadFile (f);
            proc.waitForIdle (10000);
            check (! proc.isCapturing() && proc.hasPendingSource(), "fil i stedet for opptak", proc.getPendingSourceName());
            f.deleteFile();
        }
    }

    //==========================================================================
    int separateFile (const File& f)
    {
        // DELTA_MODEL=demucs forces the old model, otherwise BS-RoFormer when available
        String err;
        const bool useDemucs = SystemStats::getEnvironmentVariable ("DELTA_MODEL", {}) == "demucs";
        std::unique_ptr<MaskNetwork> mnet = useDemucs ? nullptr : loadCoreMLMaskNetwork (findBundledMaskModel(), err);
        std::unique_ptr<StemNetwork> net = mnet != nullptr ? nullptr : loadCoreMLNetwork (findBundledModel(), err);
        if (mnet == nullptr && net == nullptr) { printf ("%s\n", err.toRawUTF8()); return 1; }
        printf ("  modell: %s\n", mnet != nullptr ? "BS-RoFormer SW" : "Demucs htdemucs_6s");
        const int overlaps = SystemStats::getEnvironmentVariable ("DELTA_OVERLAPS", "2").getIntValue();
        auto reader = openReader (f);
        if (reader == nullptr) { printf ("kan ikke lese %s\n", f.getFullPathName().toRawUTF8()); return 1; }
        AudioBuffer<float> a (2, (int) reader->lengthInSamples);
        reader->read (&a, 0, a.getNumSamples(), 0, true, true);
        auto mix = resample (a, reader->sampleRate, modelSampleRate);
        std::array<AudioBuffer<float>, numModelSources> out;
        const auto t0 = Time::getMillisecondCounterHiRes();
        auto progress = [] (float p) { printf ("\r  %3d %%", (int) (p * 100)); fflush (stdout); return true; };
        if (! (mnet != nullptr ? separateMasked (*mnet, mix, out, overlaps, progress, err)
                               : separate (*net, mix, out, { 0.25f, 0 }, progress, err)))
        { printf ("%s\n", err.toRawUTF8()); return 1; }
        printf ("\n  %.1f s for %.1f s lyd\n", (Time::getMillisecondCounterHiRes() - t0) / 1000.0, mix.getNumSamples() / 44100.0);
        for (int s = 0; s < numModelSources; ++s)
        {
            auto dst = f.getSiblingFile (f.getFileNameWithoutExtension() + " - " + modelSourceKey (s) + ".wav");
            auto w = createWriter (dst, modelSampleRate, false);
            w->writeFromAudioSampleBuffer (out[(size_t) s], 0, out[(size_t) s].getNumSamples());
            printf ("  %s\n", dst.getFullPathName().toRawUTF8());
        }
        return 0;
    }
}

namespace
{
    /** DeltaTests ytelse <file>: the real pipeline in a processor (real models), with the time
        each stage takes (from the status line) – for profiling, not run by build.sh. */
    int profile (const File& f)
    {
        std::unique_ptr<AudioProcessor> base (createPluginFilter());
        auto& proc = *dynamic_cast<DeltaProcessor*> (base.get());
        proc.prepareToPlay (48000.0, 512);
        auto rs = proc.getRenderSettings();
        rs.quality = SystemStats::getEnvironmentVariable ("DELTA_QUALITY", "0").getIntValue();
        proc.setRenderSettings (rs);
        const auto t0 = Time::getMillisecondCounterHiRes();
        String last;
        double lastT = t0;
        auto poll = [&]
        {
            for (;;)
            {
                MessageManager::getInstance()->runDispatchLoopUntil (20);
                const auto st = proc.getJobStatus();
                const String text = st.error.isNotEmpty() ? "FEIL: " + st.error
                                  : st.text.upToFirstOccurrenceOf (String (CharPointer_UTF8 (" \xe2\x80\x93 ca.")), false, false);
                if (text != last)
                {
                    const auto now = Time::getMillisecondCounterHiRes();
                    if (last.isNotEmpty()) printf ("  %6.1f s  %s\n", (now - lastT) / 1000.0, last.toRawUTF8());
                    last = text;
                    lastT = now;
                }
                if (! st.busy) break;
            }
        };
        if (SystemStats::getEnvironmentVariable ("DELTA_CAPTURE", {}).isNotEmpty())
        {
            // as in Logic: the file is played through Delta in real time, then the transport stops
            auto rd = openReader (f);
            AudioBuffer<float> a (2, (int) rd->lengthInSamples);
            rd->read (&a, 0, a.getNumSamples(), 0, true, true);
            a.applyGain (4.0f);   // a Delta source file is stored at 1/4 (rawScale)
            MockPlayHead ph;
            proc.setPlayHead (&ph);
            proc.setRateAndBufferSizeDetails (rd->sampleRate, 512);
            proc.prepareToPlay (rd->sampleRate, 512);
            MidiBuffer midi;
            proc.startCapture();
            ph.playing = true;
            const auto start = Time::getMillisecondCounterHiRes();
            for (int i = 0; i + 512 <= a.getNumSamples(); i += 512)
            {
                AudioBuffer<float> b (2, 512);
                for (int c = 0; c < 2; ++c) b.copyFrom (c, 0, a, c, i, 512);
                ph.pos = i;
                proc.processBlock (b, midi);
                const double due = start + 1000.0 * (i + 512) / rd->sampleRate;
                while (Time::getMillisecondCounterHiRes() < due) Thread::sleep (1);
            }
            printf ("  avspilling %.1f s, skilt underveis %.1f s\n", (Time::getMillisecondCounterHiRes() - start) / 1000.0,
                    proc.getPreSeparatedSeconds());
            ph.playing = false;
            AudioBuffer<float> stop (2, 512);
            proc.processBlock (stop, midi);
            const auto t1 = Time::getMillisecondCounterHiRes();
            proc.stopCapture (true);
            poll();
            printf ("  fra stopp til ferdig: %.1f s\n", (Time::getMillisecondCounterHiRes() - t1) / 1000.0);
        }
        else
        {
            proc.loadFile (f);
            poll();
            proc.separate();
            poll();
        }
        printf ("  totalt %.1f s\n", (Time::getMillisecondCounterHiRes() - t0) / 1000.0);
        if (auto s = proc.getSession())
        {
            printf ("  økt %s, modell %s\n", s->id.toRawUTF8(), s->model.toRawUTF8());
            const auto dir = s->dir;
            proc.clearSession();
            proc.waitForIdle (10000);
            if (SystemStats::getEnvironmentVariable ("DELTA_KEEP", {}).isEmpty() && dir.getParentDirectory() == Session::rootDirectory())
                dir.deleteRecursively();
        }
        return 0;
    }
}

int main (int argc, char** argv)
{
    ScopedJuceInitialiser_GUI init;
    if (argc > 2 && String (argv[1]) == "ytelse")
        return profile (File (String (CharPointer_UTF8 (argv[2]))));
    if (argc > 2 && String (argv[1]) == "fil")
        return separateFile (File (String (CharPointer_UTF8 (argv[2]))));
    if (argc > 3 && String (argv[1]) == "skjermbilde")
        return screenshot (File (String (CharPointer_UTF8 (argv[2]))), File (String (CharPointer_UTF8 (argv[3]))), argc > 4);
    if (argc > 1) filter = argv[1];
    const IsolatedSessions isolated;   // the tests get their own session folder
    const auto t0 = Time::getMillisecondCounterHiRes();
    testStft();
    testResample();
    testChunking();
    testRefiner();
    testTempoKey();
    testCoreML();
    testRoformer();
    testProcessor();
    testProcessorRoformer();
    testRobustness();
    testAutoCapture();
    printf ("\n%d av %d kontroller OK (%.1f s)%s\n", checks - failures, checks, (Time::getMillisecondCounterHiRes() - t0) / 1000.0,
            failures ? "  –  FEIL!" : "");
    return failures == 0 ? 0 : 1;
}
