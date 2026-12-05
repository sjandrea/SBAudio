// Renske tests: DSP quality (each module on synthetic material with known answers) and processor
// robustness (layouts, sample rates, block sizes, presets, state, low latency, solo, editor).
// Built and run by scripts/build.sh; any failed check fails the build.
//
//   RenskeTests            all tests
//   RenskeTests crowd      only tests whose name contains "crowd"

#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "TestSignals.h"
#include <map>

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter();

using namespace renske;
using namespace renske_test;

namespace
{
    int failures = 0, checks = 0;
    juce::String filter;

    void check (bool ok, const juce::String& what, const juce::String& detail)
    {
        ++checks;
        if (! ok) ++failures;
        printf ("  [%s] %s  (%s)\n", ok ? " OK " : "FEIL", what.toRawUTF8(), detail.toRawUTF8());
    }
    // string literals here are UTF-8 (æøå): never build a juce::String from a plain char* literal
    void check (bool ok, const char* what, const juce::String& detail) { check (ok, juce::String (juce::CharPointer_UTF8 (what)), detail); }
    juce::String fmt (double v, const char* unit = " dB") { return juce::String (v, 1) + unit; }

    bool section (const char* name)
    {
        if (filter.isNotEmpty() && ! juce::String (name).containsIgnoreCase (filter)) return false;
        printf ("\n== %s\n", name);
        return true;
    }

    constexpr double sr = 48000.0;

    /** The DSP chain as the processor runs it (without mix/output). */
    struct Chain
    {
        ClickStage click; HumStage hum; PlosiveStage pl; SpectralStage sp; Shared sh;
        int lat = 0;
        explicit Chain (double rate = sr) { click.prepare (rate, 2); hum.prepare (rate, 2); pl.prepare (rate, 2); sp.prepare (rate, 2);
                                            lat = click.getLatency() + sp.getLatency();
                                            // tuning experiments (test only): RENSKE_TUNE="name=value,..."
                                            for (auto& kv : juce::StringArray::fromTokens (juce::String (getenv ("RENSKE_TUNE") ? getenv ("RENSKE_TUNE") : ""), ",", ""))
                                            {
                                                const auto k = kv.upToFirstOccurrenceOf ("=", false, false); const float v = kv.fromFirstOccurrenceOf ("=", false, false).getFloatValue();
                                                if (k == "maskFloor") sp.maskFloorBase = v; else if (k == "voicedFast") sp.voicedFast = v; else if (k == "rhoMin") sp.rhoMin = v;
                                                else if (k == "voiceOff") sp.voiceOffDb = v; else if (k == "leak") sp.leakScale = v; else if (k == "vmax") sp.valleyMaxHz = v;
                                                else if (k == "cap") sp.capExtraDb = v; else if (k == "gapVa") sp.gapVaMax = v; else if (k == "levelThr") sp.levelThrDb = v;
                                                else if (k == "hang") sp.hangScale = v;
                                                else if (k == "lsarRun") click.lsarMaxRun = (int) v; else if (k == "minBias") sp.minBias = v;
                                                else if (k == "floorRef") sp.floorRef = v; else if (k == "flux") sp.crowdFluxDb = v;
                                            } }
        void run (std::vector<float>& L, std::vector<float>& R, const Settings& s)
        {
            const int bs = 512;
            juce::AudioBuffer<float> b (2, bs);
            for (size_t i = 0; i < L.size(); i += bs)
            {
                const int n = (int) std::min ((size_t) bs, L.size() - i);
                b.setSize (2, n, false, false, true);
                for (int k = 0; k < n; ++k) { b.setSample (0, k, L[i + (size_t) k]); b.setSample (1, k, R[i + (size_t) k]); }
                click.process (b, s, sh);
                if (s.declipOn) b.applyGain (dbToGain (s.declipGainDb));
                hum.process (b, s, sh); pl.process (b, s, sh); sp.process (b, nullptr, 0, s, sh);
                for (int k = 0; k < n; ++k) { L[i + (size_t) k] = b.getSample (0, k); R[i + (size_t) k] = b.getSample (1, k); }
            }
        }
        std::vector<float> runMono (const std::vector<float>& x, const Settings& s) { auto L = x, R = x; run (L, R, s); return L; }
    };

    /** Applies recorded per-frame spectral gains to a signal (same STFT as the spectral stage), to split
        the effect on the voice from the effect on the crowd. */
    std::vector<float> applyGains (const std::vector<float>& x, const std::map<int, std::vector<float>>& G, int N)
    {
        const int hop = N / 4, ord = (int) std::lround (std::log2 (N));
        juce::dsp::FFT fft (ord);
        std::vector<float> w ((size_t) N), fr ((size_t) (2 * N)), y (x.size() + (size_t) N, 0.0f);
        for (int n = 0; n < N; ++n) w[(size_t) n] = std::sqrt (0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) n / (float) N));
        for (auto& [j, g] : G)
        {
            const int start = (j + 1) * hop - N;
            if (start < 0 || start + N > (int) x.size()) continue;
            for (int n = 0; n < N; ++n) fr[(size_t) n] = x[(size_t) (start + n)] * w[(size_t) n];
            std::fill (fr.begin() + N, fr.end(), 0.0f);
            fft.performRealOnlyForwardTransform (fr.data(), true);
            for (int k = 0; k <= N / 2; ++k) { fr[(size_t) (2 * k)] *= g[(size_t) k]; fr[(size_t) (2 * k + 1)] *= g[(size_t) k]; }
            fft.performRealOnlyInverseTransform (fr.data());
            for (int n = 0; n < N; ++n) y[(size_t) (start + n)] += fr[(size_t) n] * w[(size_t) n] * 0.5f;
        }
        y.resize (x.size());
        return y;
    }

    std::vector<float> tones (int len)
    {
        std::vector<float> x ((size_t) len);
        juce::Random rnd (1);
        const double pi2 = juce::MathConstants<double>::twoPi;
        for (int i = 0; i < len; ++i)
        {
            const double t = i / sr;
            x[(size_t) i] = (float) (0.3 * std::sin (pi2 * 220 * t + 0.5 * std::sin (pi2 * 5 * t)) + 0.15 * std::sin (pi2 * 440 * t)
                                     + 0.08 * std::sin (pi2 * 1320 * t) + 0.002 * (rnd.nextFloat() * 2 - 1));
        }
        return x;
    }

    /** Runs only the click stage (no spectral latency); returns events per second. */
    double clickStageRun (std::vector<float>& x, const Settings& s, int module, int& latOut)
    {
        ClickStage ck; ck.prepare (sr, 2); Shared sh;
        latOut = ck.getLatency();
        const int bs = 512; juce::AudioBuffer<float> b (2, bs);
        double ev = 0;
        for (size_t i = 0; i + bs <= x.size(); i += bs)
        {
            for (int k = 0; k < bs; ++k) { b.setSample (0, k, x[i + (size_t) k]); b.setSample (1, k, x[i + (size_t) k]); }
            ck.process (b, s, sh);
            for (int k = 0; k < bs; ++k) x[i + (size_t) k] = b.getSample (0, k);
            ev += sh.activity[(size_t) module].exchange (0.0f);
        }
        return ev / (x.size() / sr);
    }
}

//==============================================================================
static void testDsp()
{
    const int len = (int) sr * 6, skip = (int) sr;
    const std::vector<Seg> all { { skip, len - 12000 } };
    const auto clean = tones (len);
    juce::Random rnd (1);

    if (section ("dsp: alt av"))
    {
        Chain c; auto y = c.runMono (clean, Settings());
        check (errDb (clean, y, c.lat, all) < -120.0, "alle moduler av gir uendret lyd", fmt (errDb (clean, y, c.lat, all)));
        check (c.lat == 5120, "forsinkelse 5120 samples ved 48 kHz", juce::String (c.lat));
    }

    if (section ("dsp: de-click"))
    {
        auto x = clean;
        for (int i = skip; i < len - 100; i += 4800) for (int k = 0; k < 8; ++k) x[(size_t) (i + k)] += (k % 2 ? -0.6f : 0.7f) * (1 - k / 8.f);
        Settings s; s.clickOn = true;
        Chain c; auto y = c.runMono (x, s);
        check (errDb (clean, y, c.lat, all) < -40.0, "klikk på toner reparert", fmt (errDb (clean, x, 0, all)) + " -> " + fmt (errDb (clean, y, c.lat, all)));
        Chain c0; auto y0 = c0.runMono (clean, s);
        check (errDb (clean, y0, c0.lat, all) < -100.0, "ren lyd urørt av De-click", fmt (errDb (clean, y0, c0.lat, all)));
    }

    if (section ("dsp: de-clip"))
    {
        std::vector<float> sine ((size_t) len), clip ((size_t) len);
        for (int i = 0; i < len; ++i) { sine[(size_t) i] = 0.9f * (float) std::sin (juce::MathConstants<double>::twoPi * 300 * i / sr); clip[(size_t) i] = juce::jlimit (-0.6f, 0.6f, sine[(size_t) i]); }
        Settings s; s.declipOn = true; s.declipGainDb = 0;
        Chain c; auto y = c.runMono (clip, s);
        const double before = errDb (sine, clip, 0, all), after = errDb (sine, y, c.lat, all);
        check (after < before - 8.0, "klippet sinus gjenskapt (minst 8 dB bedre)", fmt (before) + " -> " + fmt (after));
    }

    if (section ("dsp: de-hum"))
    {
        auto x = clean;
        for (int i = 0; i < len; ++i) for (int k = 1; k <= 5; ++k) x[(size_t) i] += 0.05f / k * (float) std::sin (juce::MathConstants<double>::twoPi * 50.3 * k * i / sr + k);
        Settings s; s.humOn = true;
        Chain c; auto y = c.runMono (x, s);
        const double humIn = toneDb (x, 50.3, sr, skip), humOut = toneDb (y, 50.3, sr, skip * 2);
        const double musIn = toneDb (x, 220, sr, skip), musOut = toneDb (y, 220, sr, skip * 2);
        check (humIn - humOut > 25.0, "brumm 50,3 Hz dempet minst 25 dB", fmt (humIn - humOut));
        check (std::abs (musIn - musOut) < 1.0, "220 Hz endret under 1 dB", fmt (musOut - musIn));
        check (std::abs (c.hum.getFreq() - 50.3f) < 0.2f, "grunntone funnet (50,3 Hz)", juce::String (c.hum.getFreq(), 2) + " Hz");
    }

    if (section ("dsp: de-noise"))
    {
        auto x = clean; std::vector<float> noise ((size_t) len);
        for (int i = 0; i < len; ++i) { noise[(size_t) i] = 0.03f * (rnd.nextFloat() * 2 - 1); x[(size_t) i] += noise[(size_t) i]; }
        Settings s; s.denoiseOn = true; s.denoiseRedDb = 20;
        Chain c; auto y = c.runMono (x, s);
        check (errDb (clean, y, c.lat, all) < errDb (clean, x, 0, all) - 5.0, "tone+støy: minst 5 dB bedre",
               fmt (errDb (clean, x, 0, all)) + " -> " + fmt (errDb (clean, y, c.lat, all)));
        Chain cn; auto n2 = cn.runMono (noise, s);
        const double red = db (energy (noise, skip * 2, len)) - db (energy (n2, skip * 2, len));
        check (red > 8.0, "bare støy dempet minst 8 dB", fmt (red));
        Chain ct; auto t2 = ct.runMono (clean, s);
        check (errDb (clean, t2, ct.lat, all) < -40.0, "ren tone nesten urørt", fmt (errDb (clean, t2, ct.lat, all)));
    }

    if (section ("dsp: de-reverb"))
    {
        std::vector<float> dryv ((size_t) len, 0.0f);
        for (int i = 0; i < len; ++i) { const double t = i / sr; dryv[(size_t) i] = std::fmod (t, 1.0) < 0.2 ? 0.3f * (float) std::sin (juce::MathConstants<double>::twoPi * 440 * t) : 0.0f; }
        std::vector<float> wet = dryv, ir ((size_t) sr);
        for (size_t k = 0; k < ir.size(); ++k) ir[k] = (rnd.nextFloat() * 2 - 1) * std::exp (-6.9f * k / (float) (sr * 0.8)) * 0.05f;
        for (int i = 0; i < len; ++i) if (dryv[(size_t) i] != 0) for (size_t k = 1; k < ir.size() && i + k < (size_t) len; ++k) wet[i + k] += dryv[(size_t) i] * ir[k];
        Settings s; s.reverbOn = true; s.reverbAmount = 70; s.reverbTail = 0.8f;
        Chain c; auto y = c.runMono (wet, s);
        auto tail = [&] (const std::vector<float>& v, int off) { double e = 0; for (int sec = 2; sec < 5; ++sec) e += energy (v, (int) (sec * sr + 0.3 * sr), (int) (sec * sr + 0.9 * sr), off); return db (e); };
        check (tail (wet, 0) - tail (y, c.lat) > 3.0, "etterklang dempet minst 3 dB", fmt (tail (wet, 0) - tail (y, c.lat)));
    }

    if (section ("dsp: rebalanse"))
    {
        Settings s; s.rebalOn = true;
        Chain c; auto y = c.runMono (clean, s);
        check (errDb (clean, y, c.lat, all) < -120.0, "alle på 0 dB gir uendret lyd", fmt (errDb (clean, y, c.lat, all)));
        std::vector<float> L ((size_t) len), R ((size_t) len);
        const double pi2 = juce::MathConstants<double>::twoPi;
        for (int i = 0; i < len; ++i) { const double t = i / sr; const float v = 0.3f * (float) std::sin (pi2 * 330 * t + 0.6 * std::sin (pi2 * 5.5 * t)), sd = 0.2f * (float) std::sin (pi2 * 523 * t);
                                        L[(size_t) i] = v + sd; R[(size_t) i] = v - 0.2f * sd; }
        auto L0 = L;
        Settings s2; s2.rebalOn = true; s2.rebalVox = -24; s2.rebalSep = 70;
        Chain c2; c2.run (L, R, s2);
        check (toneDb (L0, 330, sr, skip) - toneDb (L, 330, sr, skip * 2) > 15.0, "vokal i midten dempet minst 15 dB", fmt (toneDb (L0, 330, sr, skip) - toneDb (L, 330, sr, skip * 2)));
        check (std::abs (toneDb (L0, 523, sr, skip) - toneDb (L, 523, sr, skip * 2)) < 0.5, "sideinstrument uendret", fmt (toneDb (L, 523, sr, skip * 2) - toneDb (L0, 523, sr, skip)));
    }

    if (section ("dsp: alt på (stabilitet)"))
    {
        auto x = clean; for (auto& v : x) v += 0.01f * (rnd.nextFloat() * 2 - 1);
        Settings s; s.declipOn = s.clickOn = s.crackleOn = s.mouthOn = s.humOn = s.plosiveOn = s.denoiseOn = s.isolateOn = s.reverbOn
            = s.breathOn = s.essOn = s.rebalOn = s.crowdOn = true; s.rebalVox = -6;
        Chain c; auto y = c.runMono (x, s);
        bool finite = true; for (auto v : y) finite = finite && std::isfinite (v);
        check (finite, "alle moduler på: bare gyldige tall", finite ? "ok" : "NaN/inf");
    }
}

//==============================================================================
static void testClickFalsePositives()
{
    if (! section ("klikk: falske treff på ren sang")) return;
    const int len = (int) (sr * 10);
    juce::Random rnd (7);
    const auto v = makeVocal (len, sr, 1.0, rnd);
    const std::vector<Seg> all { { (int) sr, len - 4096 } };
    struct Case { const char* name; int module; double maxRate; };
    for (auto cs : { Case { "De-crackle", Shared::mCrackle, 30.0 }, Case { "Munnklikk", Shared::mMouth, 8.0 }, Case { "De-click", Shared::mClick, 6.0 } })
    {
        Settings s;
        if (cs.module == Shared::mCrackle) s.crackleOn = true; else if (cs.module == Shared::mMouth) s.mouthOn = true; else s.clickOn = true;
        auto x = v.x; int lat = 0;
        const double rate = clickStageRun (x, s, cs.module, lat);
        check (rate < cs.maxRate, juce::String (cs.name) + " på ren sang: under " + juce::String (cs.maxRate, 0) + " treff/s",
               juce::String (rate, 1) + "/s, endring " + fmt (errDb (v.x, x, lat, all)));
    }

    // real defects must still be repaired
    auto chord = makeChord (len, sr), dirty = chord;
    juce::Random r2 (11);
    for (int i = (int) sr; i < len - 10; ++i) if (r2.nextFloat() < 200.0 / sr) { const float a = (r2.nextFloat() * 2 - 1) * 0.08f; dirty[(size_t) i] += a; dirty[(size_t) i + 1] -= a * 0.5f; }
    Settings s; s.crackleOn = true; s.crackleAmount = 50;
    auto y = dirty; int lat = 0; clickStageRun (y, s, Shared::mCrackle, lat);
    check (errDb (chord, y, lat, all) < errDb (chord, dirty, 0, all) - 20.0, "knitring i musikk reparert (minst 20 dB bedre)",
           fmt (errDb (chord, dirty, 0, all)) + " -> " + fmt (errDb (chord, y, lat, all)));
}

//==============================================================================
static void testCrowd()
{
    if (! section ("crowd: publikumsstøy")) return;
    const int len = (int) (sr * 10);
    juce::Random rnd (7);
    const auto vF = makeVocal (len, sr, 1.0, rnd), vM = makeVocal (len, sr, 0.55, rnd);
    const std::vector<Seg> all { { (int) sr, len - 8192 } };
    Settings cr; cr.crowdOn = true;

    for (auto* v : { &vF, &vM })
    {
        const juce::String who = v == &vF ? "lys stemme" : "dyp stemme";
        // the voice alone must pass (practically) unchanged
        Chain c; auto y = c.runMono (v->x, cr);
        check (errDb (v->x, y, c.lat, all) < -30.0, who + ": stemmen alene endres ikke", fmt (errDb (v->x, y, c.lat, all)));

        // pitch tracking on the clean voice
        {
            SpectralStage sp; sp.prepare (sr, 2); Shared sh; const int bs = 512; juce::AudioBuffer<float> b (2, bs);
            int ok = 0, tot = 0;
            for (int i = 0; i + bs <= len; i += bs)
            {
                for (int k = 0; k < bs; ++k) { b.setSample (0, k, v->x[(size_t) (i + k)]); b.setSample (1, k, v->x[(size_t) (i + k)]); }
                sp.process (b, nullptr, 0, cr, sh);
                const int idx = i - sp.getLatency() + 256;
                if (idx < 0 || idx >= len || v->pitch[(size_t) idx] <= 0) continue;
                ++tot; const float f = sh.vocalPitch.load();
                if (f > 0 && std::abs (f / v->pitch[(size_t) idx] - 1.0f) < 0.03f) ++ok;
            }
            check (ok > tot * 0.8, who + ": tonehøyde riktig i minst 80 % av rammene", juce::String (ok) + "/" + juce::String (tot));
        }

        // with crowd (cheering + applause, as loud as the voice)
        auto crowd = makeCrowd (len, sr, rnd, 1);
        scaleTo (crowd, v->x, 0.0);
        std::vector<float> mix ((size_t) len);
        for (int i = 0; i < len; ++i) mix[(size_t) i] = v->x[(size_t) i] + crowd[(size_t) i];
        Chain c2; std::map<int, std::vector<float>> G;
        c2.sp.dbgGainTap = [&] (int j, const std::vector<float>& g) { G[j] = g; };
        auto out = c2.runMono (mix, cr);
        const auto vo = applyGains (v->x, G, c2.sp.getFftSize()), co = applyGains (crowd, G, c2.sp.getFftSize());
        double gi = 0, go = 0; for (auto& g : v->gaps) { gi += energy (mix, g.a, g.b); go += energy (out, g.a, g.b, c2.lat); }
        double ci = 0, cu = 0; for (auto& g : v->voiced) { ci += energy (crowd, g.a, g.b); cu += energy (co, g.a, g.b); }
        double sc = 0, so = 0; for (auto& g : v->sibs) { sc += energy (v->sib, g.a, g.b); so += energy (out, g.a, g.b, c2.lat); }
        check (db (gi) - db (go) > 10.0, who + ": publikum mellom frasene dempet minst 10 dB", fmt (db (gi) - db (go)));
        check (db (ci) - db (cu) > 3.0, who + ": publikum under sangen dempet minst 3 dB", fmt (db (ci) - db (cu)));
        check (errDb (v->x, vo, 0, v->voiced) < -10.0, who + ": stemmen med publikum endres under -10 dB", fmt (errDb (v->x, vo, 0, v->voiced)));
        check (db (so) - db (sc) > -4.0, who + ": S-lydene beholdes (over -4 dB)", fmt (db (so) - db (sc)));
    }
}

//==============================================================================
static void feed (juce::AudioProcessor& p, int nch, double rate, int total, int maxBlock, juce::Random& rnd, bool varBlocks,
                  bool& finite, std::vector<float>* in = nullptr, std::vector<float>* out = nullptr, const std::vector<float>* src = nullptr)
{
    juce::MidiBuffer m; double t = 0; int done = 0;
    while (done < total)
    {
        int n = varBlocks ? 1 + rnd.nextInt (maxBlock) : maxBlock;
        n = std::min (n, total - done);
        juce::AudioBuffer<float> b (std::max (nch, 2), n); b.clear();
        for (int i = 0; i < n; ++i, t += 1.0 / rate)
        {
            const float v = src ? (*src)[(size_t) (done + i)]
                                : 0.2f * (float) std::sin (juce::MathConstants<double>::twoPi * 220 * t) + 0.05f * (rnd.nextFloat() * 2 - 1);
            for (int c = 0; c < nch; ++c) b.setSample (c, i, v);
            if (in) in->push_back (v);
        }
        juce::AudioBuffer<float> view (b.getArrayOfWritePointers(), nch, n);
        p.processBlock (view, m);
        for (int i = 0; i < n; ++i)
        {
            for (int c = 0; c < nch; ++c) finite = finite && std::isfinite (view.getSample (c, i));
            if (out) out->push_back (view.getSample (0, i));
        }
        done += n;
    }
}

static void setParam (juce::AudioProcessor& p, const char* id, float plain)
{
    auto& rp = dynamic_cast<RenskeProcessor&> (p);
    if (auto* prm = rp.apvts.getParameter (id)) prm->setValueNotifyingHost (prm->convertTo0to1 (plain));
}

static void testProcessor()
{
    if (section ("prosessor: parameter-ID-er"))
    {
        // IDs must never change (Logic projects and automation). Adding new ones is fine.
        const char* ids[] = { "out", "mix", "delta", "dc_on", "dc_mode", "dc_thr", "dc_gain", "ck_on", "ck_sens", "ck_width", "cr_on", "cr_amt",
                              "mc_on", "mc_sens", "mc_width", "hm_on", "hm_base", "hm_harm", "hm_q", "hm_depth", "hm_slope", "hm_hpf",
                              "pl_on", "pl_sens", "pl_freq", "pl_max", "bl_on", "bl_amt", "bl_max", "dn_on", "dn_src", "dn_type", "dn_red",
                              "dn_thr", "dn_smooth", "is_on", "is_amt", "is_bg", "rv_on", "rv_amt", "rv_tail", "br_on", "br_sens", "br_gain",
                              "ds_on", "ds_mode", "ds_thr", "ds_freq", "ds_max", "rb_on", "rb_vox", "rb_bass", "rb_perc", "rb_other", "rb_sep",
                              "pb_on", "pb_amt", "pb_max", "pb_prot", "pb_rel", "lowlat" };
        std::unique_ptr<juce::AudioProcessor> p (createPluginFilter());
        auto& rp = dynamic_cast<RenskeProcessor&> (*p);
        int missing = 0; juce::String names;
        for (auto* id : ids) if (rp.apvts.getParameter (id) == nullptr) { ++missing; names << id << " "; }
        check (missing == 0, "alle parameter-ID-er finnes fortsatt", missing == 0 ? juce::String (juce::numElementsInArray (ids)) + " ID-er" : names);
        bool utf8ok = true;
        for (auto* prm : p->getParameters())
        {
            for (auto& v : prm->getAllValueStrings()) utf8ok = utf8ok && ! v.contains (juce::CharPointer_UTF8 ("\xc3\x83"));
            utf8ok = utf8ok && ! prm->getName (100).contains (juce::CharPointer_UTF8 ("\xc3\x83"));
        }
        check (utf8ok, "parameternavn og valg har riktige æøå", utf8ok ? "ok" : "feil tegnkoding");
    }

    if (section ("prosessor: oppsett, samplerater og blokker"))
    {
        std::unique_ptr<juce::AudioProcessor> p (createPluginFilter());
        auto& rp = dynamic_cast<RenskeProcessor&> (*p);
        for (auto& m : modules()) setParam (*p, m.onId, 1.0f);
        juce::Random rnd (5);
        struct Cfg { int nch; double rate; int block; bool var; };
        for (Cfg c : { Cfg { 2, 48000, 512, false }, Cfg { 1, 44100, 256, false }, Cfg { 2, 96000, 4096, true },
                       Cfg { 2, 44100, 1, false }, Cfg { 1, 192000, 333, true }, Cfg { 2, 48000, 13, true } })
        {
            juce::AudioProcessor::BusesLayout lay;
            const auto set = c.nch == 1 ? juce::AudioChannelSet::mono() : juce::AudioChannelSet::stereo();
            lay.inputBuses.add (set); lay.outputBuses.add (set); lay.inputBuses.add (juce::AudioChannelSet::disabled());
            const bool okLayout = p->setBusesLayout (lay);
            p->setRateAndBufferSizeDetails (c.rate, c.block);
            p->prepareToPlay (c.rate, c.block);
            bool finite = true;
            feed (*p, c.nch, c.rate, (int) (c.rate * 2), c.block, rnd, c.var, finite);
            check (okLayout && finite, juce::String (c.nch) + " kanal(er), " + juce::String (c.rate / 1000.0, 1) + " kHz, blokk " + juce::String (c.block) + (c.var ? " (varierende)" : ""),
                   "forsinkelse " + juce::String (rp.getTotalLatency()));
        }
    }

    if (section ("prosessor: presets og tilstand"))
    {
        std::unique_ptr<juce::AudioProcessor> p (createPluginFilter());
        p->prepareToPlay (48000, 512);
        juce::Random rnd (3); bool finite = true;
        for (int i = 0; i < p->getNumPrograms(); ++i) { p->setCurrentProgram (i); feed (*p, 2, 48000, 9600, 512, rnd, false, finite); }
        check (finite && p->getNumPrograms() >= 27, "alle fabrikk-presets lastes og spiller", juce::String (p->getNumPrograms()) + " presets");
        juce::MemoryBlock a; p->getStateInformation (a);
        std::unique_ptr<juce::AudioProcessor> q (createPluginFilter());
        q->setStateInformation (a.getData(), (int) a.getSize());
        juce::MemoryBlock b; q->getStateInformation (b);
        check (a == b, "tilstand lagres og lastes identisk", juce::String ((int) a.getSize()) + " bytes");
    }

    if (section ("prosessor: lav forsinkelse"))
    {
        std::unique_ptr<juce::AudioProcessor> p (createPluginFilter());
        auto& rp = dynamic_cast<RenskeProcessor&> (*p);
        p->prepareToPlay (48000, 512);
        check (rp.getTotalLatency() == 5120, "normal forsinkelse 5120 samples (107 ms)", juce::String (rp.getTotalLatency()));
        juce::Random rnd (9); bool finite = true;
        std::vector<float> src ((size_t) 48000 * 3);
        for (size_t i = 0; i < src.size(); ++i) src[i] = 0.2f * (float) std::sin (juce::MathConstants<double>::twoPi * 330 * (double) i / 48000.0);
        // switch while playing
        std::vector<float> in1, out1;
        feed (*p, 2, 48000, 24000, 512, rnd, false, finite, &in1, &out1, &src);
        setParam (*p, ParamIDs::lowLat, 1.0f);
        std::vector<float> in2, out2;
        std::vector<float> rest (src.begin() + 24000, src.end());
        feed (*p, 2, 48000, (int) rest.size(), 512, rnd, false, finite, &in2, &out2, &rest);
        check (rp.getTotalLatency() == 512, "lav forsinkelse: 512 samples (11 ms)", juce::String (rp.getTotalLatency()));
        // after the switch (and its fade) the output is the input delayed by 512 samples (all modules off)
        double e = 0, r = 0;
        for (size_t i = 12000; i + 512 < out2.size(); ++i) { const double d = out2[i + 512] - in2[i]; e += d * d; r += (double) in2[i] * in2[i]; }
        check (finite && db (e / r) < -100.0, "lav forsinkelse, alt av: uendret lyd", fmt (db (e / r)));
        // no jump bigger than the signal itself at the switch (it fades)
        float maxStep = 0.0f;
        for (size_t i = 1; i < out2.size() && i < 4800; ++i) maxStep = std::max (maxStep, std::abs (out2[i] - out2[i - 1]));
        check (maxStep < 0.05f, "bytte uten klikk", juce::String (juce::CharPointer_UTF8 ("største sprang ")) + juce::String (maxStep, 3));
        // time-domain module still works with low latency
        setParam (*p, ParamIDs::hmOn, 1.0f);
        std::vector<float> hum ((size_t) 48000 * 3);
        for (size_t i = 0; i < hum.size(); ++i) { const double t = (double) i / 48000.0; hum[i] = 0.2f * (float) std::sin (juce::MathConstants<double>::twoPi * 330 * t) + 0.05f * (float) std::sin (juce::MathConstants<double>::twoPi * 50 * t); }
        std::vector<float> o3;
        feed (*p, 2, 48000, (int) hum.size(), 512, rnd, false, finite, nullptr, &o3, &hum);
        const double red = toneDb (hum, 50, 48000, 48000) - toneDb (o3, 50, 48000, 96000);
        check (red > 20.0, "De-hum virker med lav forsinkelse", fmt (red));
    }

    if (section ("prosessor: lytt på én modul"))
    {
        std::unique_ptr<juce::AudioProcessor> p (createPluginFilter());
        auto& rp = dynamic_cast<RenskeProcessor&> (*p);
        p->prepareToPlay (48000, 512);
        juce::Random rnd (4); bool finite = true;
        const int n = 48000 * 4;
        std::vector<float> src ((size_t) n);
        // tone far from the hum harmonics: De-hum's filters also shift the phase close to the harmonics,
        // and that change is (correctly) part of what LYTT plays
        for (int i = 0; i < n; ++i) { const double t = i / 48000.0; src[(size_t) i] = 0.2f * (float) std::sin (juce::MathConstants<double>::twoPi * 1000 * t)
                                                                                     + 0.05f * (float) std::sin (juce::MathConstants<double>::twoPi * 50 * t); }
        setParam (*p, ParamIDs::hmOn, 1.0f);
        rp.soloModule = Shared::mHum;
        std::vector<float> out;
        feed (*p, 2, 48000, n, 512, rnd, false, finite, nullptr, &out, &src);
        const double hum = toneDb (out, 50, 48000, 96000), tone = toneDb (out, 1000, 48000, 96000);
        const double humToneIn = toneDb (src, 1000, 48000, 96000);
        check (finite && hum > -30.0 && tone < humToneIn - 20.0, "LYTT på De-hum gir brummen, ikke tonen",
               "brumm " + fmt (hum) + ", tonen " + fmt (humToneIn - tone) + " under originalen");

        // spectral module: De-noise on tone + noise gives mostly the noise
        rp.soloModule = Shared::mDenoise;
        setParam (*p, ParamIDs::hmOn, 0.0f);
        std::vector<float> src2 ((size_t) n);
        for (int i = 0; i < n; ++i) src2[(size_t) i] = 0.2f * (float) std::sin (juce::MathConstants<double>::twoPi * 330 * i / 48000.0) + 0.02f * (rnd.nextFloat() * 2 - 1);
        std::vector<float> out2;
        feed (*p, 2, 48000, n, 512, rnd, false, finite, nullptr, &out2, &src2);
        const double toneIn = toneDb (src2, 330, 48000, 96000), toneOut = toneDb (out2, 330, 48000, 96000);
        const double eOut = db (energy (out2, 96000, n)), eNoise = db (0.02 * 0.02 / 3.0 * (n - 96000));
        check (finite && toneIn - toneOut > 20.0 && std::abs (eOut - eNoise) < 6.0, "LYTT på De-noise gir støyen, ikke tonen",
               "tone " + fmt (toneIn - toneOut) + " lavere, støy " + fmt (eOut - eNoise) + " fra original");

        rp.soloModule = -1;
        std::vector<float> out3;
        feed (*p, 2, 48000, n, 512, rnd, false, finite, nullptr, &out3, &src2);
        const double t3 = toneDb (out3, 330, 48000, 96000);
        check (std::abs (t3 - toneIn) < 1.0, "LYTT av: vanlig lyd tilbake", fmt (t3 - toneIn));

        // the editor resets solo when it closes
        rp.soloModule = Shared::mHum;
        { std::unique_ptr<juce::AudioProcessorEditor> ed (p->createEditor()); }
        check (rp.soloModule.load() == -1, "LYTT slås av når vinduet lukkes", juce::String (rp.soloModule.load()));
    }

    if (section ("prosessor: lær bort markert område"))
    {
        // 3 s of only the unwanted sound (hiss around 2-6 kHz + a low 100 Hz drone), then the music
        // (330 Hz tone) with the same background, then the background alone again
        const double fs = 48000; const int n1 = (int) (3 * fs), n2 = (int) (3 * fs), n3 = (int) (2 * fs), n = n1 + n2 + n3;
        std::vector<float> hiss ((size_t) n), drone ((size_t) n), tone ((size_t) n), src ((size_t) n);
        juce::Random r5 (8); BandPass bp1 (3500, 0.7, fs), bp2 (3500, 0.7, fs);
        for (int i = 0; i < n; ++i)
        {
            hiss[(size_t) i] = 0.2f * bp2.process (bp1.process (r5.nextFloat() * 2 - 1));
            drone[(size_t) i] = 0.03f * (float) std::sin (juce::MathConstants<double>::twoPi * 100 * i / fs);
            tone[(size_t) i] = (i >= n1 && i < n1 + n2) ? 0.2f * (float) std::sin (juce::MathConstants<double>::twoPi * 330 * i / fs) : 0.0f;
            src[(size_t) i] = hiss[(size_t) i] + drone[(size_t) i] + tone[(size_t) i];
        }
        std::unique_ptr<juce::AudioProcessor> p (createPluginFilter());
        auto& rp = dynamic_cast<RenskeProcessor&> (*p);
        p->prepareToPlay (fs, 512);
        bool finite = true; juce::Random r6 (1);
        std::vector<float> out;
        std::vector<float> partA (src.begin(), src.begin() + n1);
        feed (*p, 2, fs, n1, 512, r6, false, finite, nullptr, &out, &partA);
        // the spectrogram columns are numbered frame by frame from 0 (one per 512 samples at 48 kHz):
        // mark 0.6-2.6 s of the background, but only 1-8 kHz (the hiss, not the drone)
        const double secs = rp.learnFromSelection (56, 243, 1000.0f, 8000.0f, false);
        check (secs > 1.8 && secs < 2.2 && rp.hasNoiseProfile(), "markert område lært (2 s, 1–8 kHz)", juce::String (secs, 2) + " s");
        check (rp.apvts.getRawParameterValue (ParamIDs::dnOn)->load() > 0.5f && rp.apvts.getRawParameterValue (ParamIDs::dnSrc)->load() > 0.5f,
               "De-noise slått på med lært profil", "ok");
        std::vector<float> rest (src.begin() + n1, src.end());
        feed (*p, 2, fs, n - n1, 512, r6, false, finite, nullptr, &out, &rest);
        const int lat = rp.getTotalLatency();
        // background alone at the end: the hiss is gone, the drone (outside the marked band) stays
        const int e0 = n1 + n2 + (int) (0.5 * fs), e1 = n - lat - 256;
        std::vector<float> outEnd (out.begin() + e0 + lat, out.begin() + e1 + lat), hissEnd (hiss.begin() + e0, hiss.begin() + e1),
                           droneEnd (drone.begin() + e0, drone.begin() + e1);
        const double droneIn = toneDb (droneEnd, 100, fs, 0), droneOut = toneDb (outEnd, 100, fs, 0);
        double eh = energy (hissEnd, 0, (int) hissEnd.size()), eo = 0;
        { std::vector<float> resid (outEnd.size()); for (size_t i = 0; i < outEnd.size(); ++i) resid[i] = outEnd[i] - droneEnd[i]; eo = energy (resid, 0, (int) resid.size()); }
        check (finite && db (eh) - db (eo) > 8.0, "susen i det markerte båndet fjernet i resten av sporet (over 8 dB)", fmt (db (eh) - db (eo)));
        check (std::abs (droneOut - droneIn) < 1.0, "lyd utenfor det markerte båndet urørt (100 Hz)", fmt (droneOut - droneIn));
        const double toneIn = toneDb (tone, 330, fs, n1 + (int) fs, n1 + n2), toneOut = toneDb (out, 330, fs, n1 + (int) fs + lat, n1 + n2 + lat);
        check (std::abs (toneOut - toneIn) < 1.0, "musikken (330 Hz) urørt", fmt (toneOut - toneIn));
        // LEGG TIL: learn the drone too (100 Hz band, from the newest background) – now both go
        const std::int64_t last = (std::int64_t) ((n - 2 * 3072) / 512);
        const double secs2 = rp.learnFromSelection (last - 100, last - 10, 70.0f, 140.0f, true);
        std::vector<float> more (src.begin() + n1 + n2, src.end()), out2;
        feed (*p, 2, fs, (int) more.size(), 512, r6, false, finite, nullptr, &out2, &more);
        const double drone2 = toneDb (out2, 100, fs, (int) fs, (int) out2.size() - 256);
        check (secs2 > 0.5 && drone2 < droneIn - 6.0, "LEGG TIL: den andre lyden fjernes også", "100 Hz " + fmt (drone2 - droneIn));
        // too old: the history holds ~11 s; after more playback the first frames are gone
        std::vector<float> out3;
        feed (*p, 2, fs, (int) more.size(), 512, r6, false, finite, nullptr, &out3, &more);
        check (rp.learnFromSelection (0, 40, 1000.0f, 8000.0f, false) == 0.0, "for gammel markering avvises", "ok");
    }

    if (section ("prosessor: assistenten"))
    {
        const int len = (int) (48000 * 11);
        juce::Random rnd (7);
        const auto v = makeVocal (len, 48000, 1.0, rnd);
        auto crowd = makeCrowd (len, 48000, rnd, 1); scaleTo (crowd, v.x, 3.0);
        std::vector<float> mix ((size_t) len); for (int i = 0; i < len; ++i) mix[(size_t) i] = v.x[(size_t) i] + crowd[(size_t) i];
        auto suggests = [&] (const std::vector<float>& src, const char* what)
        {
            std::unique_ptr<juce::AudioProcessor> p (createPluginFilter());
            auto& rp = dynamic_cast<RenskeProcessor&> (*p);
            p->prepareToPlay (48000, 512);
            rp.startAnalysis();
            bool finite = true; juce::Random r2 (1);
            feed (*p, 2, 48000, len, 512, r2, false, finite, nullptr, nullptr, &src);
            if (getenv ("RENSKE_DIAG_FLUX")) printf ("   diag prosessor: frames %d voiced %d crowd %d\n", rp.shared.anFrames.load(), rp.shared.anVoiced.load(), rp.shared.anCrowd.load());
            for (auto& sg : rp.makeSuggestions()) if (sg.text.contains (juce::CharPointer_UTF8 (what))) return true;
            return false;
        };
        if (getenv ("RENSKE_DIAG_FLUX"))
            for (int which = 0; which < 3; ++which)
            {
                std::vector<float> src = which == 0 ? mix : which == 1 ? v.x : std::vector<float> ((size_t) len);
                if (which == 2) { juce::Random r3 (3); for (int i = 0; i < len; ++i) src[(size_t) i] = v.x[(size_t) i] + 0.01f * (r3.nextFloat() * 2 - 1); }
                for (float fx : { 0.3f, 0.6f, 1.0f, 1.5f })
                {
                    Chain c; c.sp.crowdFluxDb = fx; c.sh.resetAnalysis(); c.sh.analyse = 1; Settings s0; c.runMono (src, s0);
                    printf ("   diag flux %.1f %s: crowd-rammer %d av %d\n", fx, which == 0 ? "publikum" : which == 1 ? "ren sang" : "sang+sus", c.sh.anCrowd.load(), c.sh.anFrames.load());
                }
            }
        check (suggests (mix, "Publikum"), "sang med publikum: assistenten foreslår Publikum", "ok");
        check (! suggests (v.x, "Publikum"), "ren sang: assistenten foreslår ikke Publikum", "ok");
    }

    if (section ("prosessor: editor"))
    {
        std::unique_ptr<juce::AudioProcessor> p (createPluginFilter());
        p->prepareToPlay (48000, 512);
        juce::Random rnd (2); bool finite = true;
        for (int k = 0; k < 3; ++k)
        {
            std::unique_ptr<juce::AudioProcessorEditor> ed (p->createEditor());
            ed->setSize (RenskeEditor::designW, RenskeEditor::designH);
            feed (*p, 2, 48000, 9600, 512, rnd, false, finite);
            for (int j = 0; j < 5; ++j) juce::MessageManager::getInstance()->runDispatchLoopUntil (5);
        }
        check (finite, "vinduet åpnes og lukkes under avspilling", "ok");
    }
}

//==============================================================================
//==============================================================================
// Real recordings (not part of the automatic run – the files are not in the repository):
//   RenskeTests ekte <vokal.wav> [andre spor.wav ...]
// The vocal is used as it is; defects that are not in the recording (crowd, noise, hum, clicks,
// clipping) are added, so the right answer is known. With the other stems of the same song, the
// mix is rebuilt for Rebalanse.
namespace
{
    std::vector<std::vector<float>> readFile (const juce::File& f, double& rate)
    {
        juce::AudioFormatManager fm; fm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (f));
        if (r == nullptr) return {};
        rate = r->sampleRate;
        juce::AudioBuffer<float> b ((int) r->numChannels, (int) r->lengthInSamples);
        r->read (&b, 0, (int) r->lengthInSamples, 0, true, true);
        std::vector<std::vector<float>> out ((size_t) b.getNumChannels());
        for (int c = 0; c < b.getNumChannels(); ++c) out[(size_t) c].assign (b.getReadPointer (c), b.getReadPointer (c) + b.getNumSamples());
        return out;
    }

    std::vector<float> slice (const std::vector<float>& x, int start, int len)
    {
        return std::vector<float> (x.begin() + start, x.begin() + std::min ((int) x.size(), start + len));
    }

    /** Voice activity of a clean vocal from its 50 ms envelope: sung parts and pauses (>= 300 ms). */
    void voiceSegments (const std::vector<float>& v, double rate, std::vector<Seg>& sung, std::vector<Seg>& pauses)
    {
        const int w = (int) (rate * 0.05), n = (int) v.size() / w;
        std::vector<double> e ((size_t) n);
        double peak = 0;
        for (int i = 0; i < n; ++i) { e[(size_t) i] = energy (v, i * w, (i + 1) * w) / w; peak = std::max (peak, e[(size_t) i]); }
        auto isOn = [&] (int i) { return e[(size_t) i] > peak * 1.0e-4; };   // -40 dB from the loudest 50 ms
        int i = 0;
        while (i < n)
        {
            const bool on = isOn (i);
            int j = i; while (j < n && isOn (j) == on) ++j;
            if (on && j - i >= 4) sung.push_back ({ (i + 1) * w, (j - 1) * w });
            if (! on && j - i >= 6) pauses.push_back ({ (i + 1) * w, (j - 1) * w });
            i = j;
        }
    }
}

static int runRealAudio (const juce::StringArray& args)
{
    double rate = 48000;
    const juce::File vf (args[0]);
    auto vocCh = readFile (vf, rate);
    if (vocCh.empty()) { printf ("Fant ikke / kunne ikke lese %s\n", args[0].toRawUTF8()); return 1; }
    // 40 s with the most singing
    const int L = (int) (rate * 40), total = (int) vocCh[0].size();
    std::vector<float> mono ((size_t) total);
    for (int i = 0; i < total; ++i) { float a = 0; for (auto& c : vocCh) a += c[(size_t) i]; mono[(size_t) i] = a / (float) vocCh.size(); }
    int best = 0; double bestE = -1;
    for (int st = 0; st + L <= total; st += (int) rate * 5) { const double e = energy (mono, st, st + L); if (e > bestE) { bestE = e; best = st; } }
    auto v = slice (mono, best, L);
    std::vector<Seg> sung, pauses; voiceSegments (v, rate, sung, pauses);
    std::vector<Seg> all { { (int) rate, L - 8192 } };
    double sungDur = 0; for (auto& sg : sung) sungDur += (sg.b - sg.a) / rate;
    printf ("\nEkte vokal: %s, utdrag %.0f–%.0f s, %d sungne partier (%.1f s), %d pauser\n", vf.getFileName().toRawUTF8(), best / rate, (best + L) / rate,
            (int) sung.size(), sungDur, (int) pauses.size());
    juce::Random rnd (21);

    if (section ("ekte: publikum"))
    {
        Settings cr; cr.crowdOn = true;
        Chain c (rate); auto y = c.runMono (v, cr);
        printf ("  ekte vokal alene gjennom Publikum: sang %6.1f dB (spektralt %6.1f), pauser %6.1f dB\n", errDb (v, y, c.lat, sung),
                specChangeDb (v, y, c.lat, sung), errDb (v, y, c.lat, pauses));
        check (errDb (v, y, c.lat, sung) < -20.0, "ekte vokal alene: Publikum endrer sangen under -20 dB", fmt (errDb (v, y, c.lat, sung)));
        // pitch tracking: how much of the singing gets a pitch, and how often it jumps an octave
        {
            SpectralStage sp; sp.prepare (rate, 2); Shared sh; const int bs = 512; juce::AudioBuffer<float> b (2, bs);
            int voicedFrames = 0, sungFrames = 0, jumps = 0; float last = 0;
            for (int i = 0; i + bs <= L; i += bs)
            {
                for (int k = 0; k < bs; ++k) { b.setSample (0, k, v[(size_t) (i + k)]); b.setSample (1, k, v[(size_t) (i + k)]); }
                sp.process (b, nullptr, 0, cr, sh);
                const int idx = i - sp.getLatency() + 256;
                bool inSung = false; for (auto& sg : sung) inSung = inSung || (idx >= sg.a && idx < sg.b);
                if (! inSung) { last = 0; continue; }
                ++sungFrames;
                const float f = sh.vocalPitch.load();
                if (f > 0) { ++voicedFrames; if (last > 0 && std::abs (std::log2 (f / last)) > 0.6f) ++jumps; last = f; }
                else last = 0;
            }
            printf ("  tonehøyde funnet i %.0f %% av de sungne rammene, %d oktavhopp\n", 100.0 * voicedFrames / std::max (1, sungFrames), jumps);
            check (voicedFrames > sungFrames / 2, "ekte vokal: tonehøyde funnet i over halvparten av sangen",
                   juce::String (100.0 * voicedFrames / std::max (1, sungFrames), 0) + " %");
        }
        for (int kind : { 0, 1 })
            for (double ratio : { 6.0, 0.0 })
            {
                auto crowd = makeCrowd (L, rate, rnd, kind); scaleTo (crowd, v, ratio);
                std::vector<float> mix ((size_t) L); for (int i = 0; i < L; ++i) mix[(size_t) i] = v[(size_t) i] + crowd[(size_t) i];
                for (int mode = 0; mode < 2; ++mode)
                {
                    Settings s; if (mode == 0) s.crowdOn = true; else { s.isolateOn = true; s.isolateAmount = 70; s.isolateBgDb = -24; }
                    Chain c2 (rate); std::map<int, std::vector<float>> G;
                    c2.sp.dbgGainTap = [&] (int j, const std::vector<float>& g) { G[j] = g; };
                    auto out = c2.runMono (mix, s);
                    const auto vo = applyGains (v, G, c2.sp.getFftSize()), co = applyGains (crowd, G, c2.sp.getFftSize());
                    double gi = 0, go = 0; for (auto& g : pauses) { gi += energy (crowd, g.a, g.b); go += energy (co, g.a, g.b); }
                    double ci = 0, cu = 0; for (auto& g : sung) { ci += energy (crowd, g.a, g.b); cu += energy (co, g.a, g.b); }
                    printf ("  %-16s %s, vokal %+.0f dB: publikum i pausene %6.1f dB, under sang %5.1f dB | vokal endret %6.1f dB | samlet feil %6.1f -> %6.1f dB\n",
                            mode == 0 ? "Publikum" : "Dialog-isolering", kind == 0 ? "jubel        " : "jubel+applaus", ratio,
                            db (go) - db (gi), db (cu) - db (ci), errDb (v, vo, 0, sung), errDb (v, mix, 0, sung), errDb (v, out, c2.lat, sung));
                    if (mode == 0 && ratio == 0.0)
                    {
                        if (! pauses.empty())
                        check (db (gi) - db (go) > 15.0, juce::String ("ekte vokal + ") + (kind ? "applaus" : "jubel") + ": publikum i pausene dempet over 15 dB", fmt (db (gi) - db (go)));
                        check (errDb (v, out, c2.lat, sung) < errDb (v, mix, 0, sung) - 4.0, juce::String ("ekte vokal + ") + (kind ? "applaus" : "jubel") + ": samlet minst 4 dB bedre",
                               fmt (errDb (v, mix, 0, sung)) + " -> " + fmt (errDb (v, out, c2.lat, sung)));
                    }
                }
            }
    }

    if (section ("ekte: falske treff"))
    {
        struct Case { const char* name; int module; };
        for (auto cs : { Case { "De-click", Shared::mClick }, Case { "Munnklikk", Shared::mMouth }, Case { "De-crackle", Shared::mCrackle } })
        {
            Settings s; if (cs.module == Shared::mClick) s.clickOn = true; else if (cs.module == Shared::mMouth) s.mouthOn = true; else s.crackleOn = true;
            auto x = v; int lat = 0; const double r = clickStageRun (x, s, cs.module, lat);
            printf ("  %-11s på ekte vokal: %5.1f reparasjoner/s, vokal endret %6.1f dB\n", cs.name, r, errDb (v, x, lat, all));
        }
        printf ("  (en ekte vokal kan ha ekte munnlyder og klikk; tallet er derfor en øvre grense for falske treff)\n");
    }

    if (section ("ekte: reparasjon av lagte feil"))
    {
        auto run = [&] (const char* what, const std::vector<float>& dirty, const Settings& s, double minGain)
        {
            Chain c (rate); auto y = c.runMono (dirty, s);
            const double before = errDb (v, dirty, 0, all), after = errDb (v, y, c.lat, all);
            check (after < before - minGain, juce::String (juce::CharPointer_UTF8 (what)) + " (minst " + juce::String (minGain, 0) + " dB bedre)", fmt (before) + " -> " + fmt (after));
        };
        { auto d = v; for (int i = (int) rate; i < L - 100; i += (int) (rate * 0.53)) for (int k = 0; k < 6; ++k) d[(size_t) (i + k)] += (k % 2 ? -0.3f : 0.35f) * (1 - k / 6.0f);
          Settings s; s.clickOn = true; run ("klikk i ekte vokal", d, s, 6.0); }
        { float pk = 0; for (auto x : v) pk = std::max (pk, std::abs (x));
          auto d = v; const float lvl = pk * 0.5f; for (auto& x : d) x = juce::jlimit (-lvl, lvl, x);
          Settings s; s.declipOn = true; s.declipGainDb = 0;
          Chain c (rate); auto y = c.runMono (d, s);
          printf ("  klippet ekte vokal (-6 dB): bølgeform %6.1f -> %6.1f dB, spektralt %6.1f -> %6.1f dB (kjent svakhet)\n",
                  errDb (v, d, 0, all), errDb (v, y, c.lat, all), specChangeDb (v, d, 0, all), specChangeDb (v, y, c.lat, all)); }
        { auto d = v; const double rms = std::sqrt (energy (v, 0, L) / L);
          for (auto& x : d) x += (float) (rms * 0.03 * (rnd.nextFloat() * 2 - 1) * 1.7);
          Settings s; s.denoiseOn = true; s.denoiseType = 1; s.denoiseRedDb = 8;
          Chain c (rate); auto y = c.runMono (d, s);
          check (errDb (v, y, c.lat, all) <= errDb (v, d, 0, all), "sus i ekte vokal (-30 dB), adaptiv: ikke verre", fmt (errDb (v, d, 0, all)) + " -> " + fmt (errDb (v, y, c.lat, all))); }
        { auto d = v; const double rms = std::sqrt (energy (v, 0, L) / L);
          for (int i = 0; i < L; ++i) for (int k = 1; k <= 4; ++k) d[(size_t) i] += (float) (rms * 0.1 / k * std::sin (juce::MathConstants<double>::twoPi * 50 * k * i / rate + k));
          Settings s; s.humOn = true;
          Chain c (rate); auto y = c.runMono (d, s); Chain c0 (rate); auto y0 = c0.runMono (v, s);
          const double humRed = toneDb (d, 50, rate, (int) rate) - toneDb (y, 50, rate, (int) rate + c.lat);
          check (std::abs (c.hum.getFreq() - 50.0f) < 0.3f, "brumm i ekte vokal: grunntonen funnet (50 Hz)", juce::String (c.hum.getFreq(), 2) + " Hz");
          check (humRed > 20.0, "brumm i ekte vokal: 50 Hz dempet over 20 dB", fmt (humRed));
          check (specChangeDb (v, y0, c0.lat, sung) < -20.0, "De-hum på ren ekte vokal: klangen endres under -20 dB (spektralt)",
                 "spektralt " + fmt (specChangeDb (v, y0, c0.lat, sung)) + ", bølgeform " + fmt (errDb (v, y0, c0.lat, sung)) + " (fase)"); }
        if (getenv ("RENSKE_DIAG_CROWD"))
        {
            auto crowd = makeCrowd (L, rate, rnd, 1); scaleTo (crowd, v, 0.0);
            std::vector<float> mix ((size_t) L); for (int i = 0; i < L; ++i) mix[(size_t) i] = v[(size_t) i] + crowd[(size_t) i];
            for (float prot : { 60.0f, 85.0f, 100.0f })
            {
                Settings s; s.crowdOn = true; s.crowdProtect = prot;
                Chain c0 (rate); std::map<int, std::vector<float>> G0; c0.sp.dbgGainTap = [&] (int j, const std::vector<float>& g) { G0[j] = g; };
                auto y0 = c0.runMono (v, s);
                // where does the clean voice change: gain spectrum averaged over the sung frames, per band
                Chain c (rate); std::map<int, std::vector<float>> G; c.sp.dbgGainTap = [&] (int j, const std::vector<float>& g) { G[j] = g; };
                c.runMono (mix, s);
                const auto vo = applyGains (v, G, c.sp.getFftSize()), co = applyGains (crowd, G, c.sp.getFftSize());
                double ci = 0, cu = 0; for (auto& g : sung) { ci += energy (crowd, g.a, g.b); cu += energy (co, g.a, g.b); }
                printf ("   diag vokalvern %.0f: alene sang %6.1f dB | med publikum: vokal %6.1f dB, publikum under sang %5.1f dB\n", prot,
                        errDb (v, y0, c0.lat, sung), errDb (v, vo, 0, sung), db (cu) - db (ci));
                if (prot == 60.0f)
                {
                    const int N = c0.sp.getFftSize(), hop = N / 4; const double binHz = rate / N;
                    const double edges[] = { 0, 200, 500, 1000, 2000, 4000, 8000, 24000 };
                    for (int bnd = 0; bnd < 7; ++bnd)
                    {
                        double gs = 0, nn = 0;
                        for (auto& [j, g] : G0)
                        {
                            const int centre = (j + 1) * hop - N / 2; bool in = false;
                            for (auto& sg : sung) in = in || (centre >= sg.a && centre < sg.b);
                            if (! in) continue;
                            for (int k = (int) (edges[bnd] / binHz); k < std::min ((int) g.size(), (int) (edges[bnd + 1] / binHz)); ++k) { gs += g[(size_t) k] * g[(size_t) k]; nn += 1; }
                        }
                        printf ("     alene, band %5.0f-%5.0f Hz: snitt-forsterkning %6.2f dB\n", edges[bnd], edges[bnd + 1], db (gs / std::max (1.0, nn)));
                    }
                }
            }
        }
        if (getenv ("RENSKE_DIAG"))
        {
            auto d = v; const double rms = std::sqrt (energy (v, 0, L) / L);
            for (int i = 0; i < L; ++i) for (int k = 1; k <= 4; ++k) d[(size_t) i] += (float) (rms * 0.1 / k * std::sin (juce::MathConstants<double>::twoPi * 50 * k * i / rate + k));
            for (int base : { 0, 1 }) for (int harm : { 1, 4, 6 })
            {
                Settings s; s.humOn = true; s.humBase = base; s.humHarmonics = harm;
                Chain c (rate); auto y = c.runMono (d, s); Chain c0 (rate); auto y0 = c0.runMono (v, s);
                printf ("   diag hum base %d harm %d: med brumm %6.1f -> %6.1f dB, ren vokal endret %6.1f dB, funnet %.2f Hz, 50 Hz %.1f -> %.1f dB\n", base, harm,
                        errDb (v, d, 0, all), errDb (v, y, c.lat, all), errDb (v, y0, c0.lat, all), c.hum.getFreq(), toneDb (d, 50, rate, (int) rate), toneDb (y, 50, rate, (int) rate + c.lat));
            }
            {   // De-noise on vocal + hiss: adaptive vs learned profile (learned on 2 s of the hiss alone)
                const double rms = std::sqrt (energy (v, 0, L) / L);
                std::vector<float> hiss ((size_t) L); juce::Random r4 (5); for (auto& x : hiss) x = (float) (rms * 0.03 * (r4.nextFloat() * 2 - 1) * 1.7);
                std::vector<float> d ((size_t) L); for (int i = 0; i < L; ++i) d[(size_t) i] = v[(size_t) i] + hiss[(size_t) i];
                for (int src : { 0, 1 }) for (float red : { 8.0f, 15.0f })
                {
                    Settings s; s.denoiseOn = true; s.denoiseType = 1; s.denoiseRedDb = red; s.denoiseSource = src;
                    Chain c (rate);
                    if (src == 1) { std::vector<float> h2 (hiss.begin(), hiss.begin() + (int) (2 * rate)); auto h3 = h2; c.sh.learnCommand = 1; c.run (h2, h3, s); c.sh.learnCommand = 2; }
                    auto y = c.runMono (d, s);
                    const int lat = c.lat;
                    printf ("   diag denoise %s red %.0f: %6.1f -> %6.1f dB\n", src ? "laert " : "adapt", red, errDb (v, d, 0, all), errDb (v, y, lat, all));
                }
            }
            for (float red : { 6.0f, 15.0f }) for (int type : { 0, 1 })
            {
                Settings s; s.denoiseOn = true; s.denoiseType = type; s.denoiseRedDb = red;
                Chain c0 (rate); auto y0 = c0.runMono (v, s);
                printf ("   diag denoise type %d red %.0f: ren vokal endret %6.1f dB (sang %6.1f, pauser %6.1f)\n", type, red, errDb (v, y0, c0.lat, all), errDb (v, y0, c0.lat, sung), errDb (v, y0, c0.lat, pauses));
            }
        }
    }

    if (args.size() > 1 && section ("ekte: rebalanse av hele miksen"))
    {
        // rebuild the mix from the stems, measure what Rebalanse does to the vocal and to the rest
        std::vector<float> vocL = slice (vocCh[0], best, L), vocR = slice (vocCh.size() > 1 ? vocCh[1] : vocCh[0], best, L);
        std::vector<float> restL ((size_t) L, 0.0f), restR ((size_t) L, 0.0f);
        int used = 0;
        for (int a = 1; a < args.size(); ++a)
        {
            double r2 = 0; auto ch = readFile (juce::File (args[a]), r2);
            if (ch.empty() || std::abs (r2 - rate) > 1) continue;
            ++used;
            const auto l = slice (ch[0], best, L), r = slice (ch.size() > 1 ? ch[1] : ch[0], best, L);
            for (int i = 0; i < L && i < (int) l.size(); ++i) { restL[(size_t) i] += l[(size_t) i]; restR[(size_t) i] += r[(size_t) i]; }
        }
        std::vector<float> mL ((size_t) L), mR ((size_t) L);
        for (int i = 0; i < L; ++i) { mL[(size_t) i] = vocL[(size_t) i] + restL[(size_t) i]; mR[(size_t) i] = vocR[(size_t) i] + restR[(size_t) i]; }
        for (float sep : { 60.0f, 100.0f })
        for (float vox : { -12.0f, -24.0f, 4.0f })
        {
            Settings s; s.rebalOn = true; s.rebalVox = vox; s.rebalSep = sep;
            Chain c (rate); std::map<int, std::vector<float>> G;
            c.sp.dbgGainTap = [&] (int j, const std::vector<float>& g) { G[j] = g; };
            auto oL = mL, oR = mR; c.run (oL, oR, s);
            const int N = c.sp.getFftSize();
            const auto vl = applyGains (vocL, G, N), vr = applyGains (vocR, G, N), rl = applyGains (restL, G, N), rr = applyGains (restR, G, N);
            const double vIn = energy (vocL, all[0].a, all[0].b) + energy (vocR, all[0].a, all[0].b), vOut = energy (vl, all[0].a, all[0].b) + energy (vr, all[0].a, all[0].b);
            const double rIn = energy (restL, all[0].a, all[0].b) + energy (restR, all[0].a, all[0].b), rOut = energy (rl, all[0].a, all[0].b) + energy (rr, all[0].a, all[0].b);
            printf ("  Separasjon %3.0f %%, vokal %+3.0f dB (%d andre spor): vokalen endret %6.1f dB, resten endret %6.1f dB\n", sep, vox, used, db (vOut) - db (vIn), db (rOut) - db (rIn));
        }
    }

    if (section ("ekte: assistenten"))
    {
        std::unique_ptr<juce::AudioProcessor> p (createPluginFilter());
        auto& rp = dynamic_cast<RenskeProcessor&> (*p);
        p->prepareToPlay (rate, 512);
        rp.startAnalysis();
        bool finite = true; juce::Random r3 (1);
        feed (*p, 2, rate, (int) (rate * 11), 512, r3, false, finite, nullptr, nullptr, &v);
        printf ("  Forslag for den rene, ekte vokalen:\n");
        for (auto& sg : rp.makeSuggestions()) printf ("   - %s\n", sg.text.toRawUTF8());
    }
    return 0;
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI init;
    if (argc > 2 && juce::String (argv[1]) == "ekte")
    {
        juce::StringArray files; for (int i = 2; i < argc; ++i) files.add (juce::String (juce::CharPointer_UTF8 (argv[i])));
        const int r = runRealAudio (files);
        printf ("\n%d av %d kontroller OK\n", checks - failures, checks);
        return r != 0 ? r : (failures == 0 ? 0 : 1);
    }
    if (argc > 1) filter = argv[1];
    const auto t0 = juce::Time::getMillisecondCounterHiRes();
    testDsp();
    testClickFalsePositives();
    testCrowd();
    testProcessor();
    printf ("\n%d av %d kontroller OK (%.1f s)%s\n", checks - failures, checks, (juce::Time::getMillisecondCounterHiRes() - t0) / 1000.0,
            failures ? "  –  FEIL!" : "");
    return failures == 0 ? 0 : 1;
}
