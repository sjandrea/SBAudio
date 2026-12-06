// Aura tests: measures the reverb engine (shared with Nordlys) against an ideal reference
// (exponentially decaying Gaussian noise) and checks robustness.
// Built and run by scripts/build.sh; any failed check fails the build.
//
//   AuraTests            all tests
//   AuraTests farge      only sections whose name contains "farge"

#include <juce_audio_basics/juce_audio_basics.h>
#include "dsp/sbaudio_ReverbEngine.h"
#include <chrono>
#include <complex>
#include <cstdio>
#include <numeric>
#include <string>

namespace
{
    int failures = 0, checks = 0;
    std::string filter;
    constexpr double FS = 48000.0;

    void check (bool ok, const std::string& what, const std::string& detail)
    {
        ++checks;
        if (! ok) ++failures;
        std::printf ("  [%s] %s  (%s)\n", ok ? " OK " : "FEIL", what.c_str(), detail.c_str());
    }

    bool section (const char* name)
    {
        if (! filter.empty() && std::string (name).find (filter) == std::string::npos) return false;
        std::printf ("\n== %s\n", name);
        return true;
    }

    std::string f2 (double v) { char b[32]; std::snprintf (b, sizeof b, "%.2f", v); return b; }
    std::string algoName (int a) { return aura::algoNames[a].toStdString(); }

    //==========================================================================
    struct IR { std::vector<float> l, r; };

    aura::Settings settingsFor (int algo, float decay, float size = 0.5f, float mod = 0.3f)
    {
        aura::Settings s;
        s.algo = algo; s.preDelayMs = 0.0f; s.decayS = decay; s.size = size; s.tone = 0.0f; s.lowCutHz = 20.0f; s.mod = mod;
        return s;
    }

    IR render (const aura::Settings& s, double seconds, double fs = FS)
    {
        aura::Engine e;
        e.prepare (fs);
        std::vector<float> a (4096), b (4096);
        for (int k = 0; k < 40; ++k) // let the parameter smoothing settle
        {
            std::fill (a.begin(), a.end(), 0.0f); std::fill (b.begin(), b.end(), 0.0f);
            float* ch[2] = { a.data(), b.data() };
            e.process (ch, 2, 2, 4096, s);
        }
        const int n = (int) (seconds * fs);
        IR ir; ir.l.assign ((size_t) n, 0.0f); ir.r.assign ((size_t) n, 0.0f);
        ir.l[0] = 1.0f;
        for (int i = 0; i < n; i += 512)
        {
            float* ch[2] = { ir.l.data() + i, ir.r.data() + i };
            e.process (ch, 2, 2, std::min (512, n - i), s);
        }
        return ir;
    }

    std::vector<float> monoOf (const IR& ir)
    {
        std::vector<float> m (ir.l.size());
        for (size_t i = 0; i < m.size(); ++i) m[i] = ir.l[i] + ir.r[i];
        return m;
    }

    IR noiseIR (double t60, double seconds)
    {
        IR ir; const int n = (int) (seconds * FS); ir.l.resize ((size_t) n); ir.r.resize ((size_t) n);
        juce::Random rng (12345);
        for (int i = 0; i < n; ++i)
        {
            const double g = std::pow (10.0, -3.0 * i / FS / t60) * 0.05;
            double s1 = 0, s2 = 0;
            for (int k = 0; k < 12; ++k) { s1 += rng.nextDouble(); s2 += rng.nextDouble(); }
            ir.l[(size_t) i] = (float) ((s1 - 6.0) * g);
            ir.r[(size_t) i] = (float) ((s2 - 6.0) * g);
        }
        return ir;
    }

    // 4th-order bandpass (two RBJ bandpasses, Q 1.41 ~ one octave)
    std::vector<double> band (const std::vector<float>& x, double fc, double fs = FS)
    {
        const double w = 2 * juce::MathConstants<double>::pi * fc / fs, q = 1.41, al = std::sin (w) / (2 * q), c = std::cos (w);
        const double b0 = al, b2 = -al, a0 = 1 + al, a1 = -2 * c, a2 = 1 - al;
        std::vector<double> y (x.begin(), x.end());
        for (int pass = 0; pass < 2; ++pass)
        {
            double x1 = 0, x2 = 0, y1 = 0, y2 = 0;
            for (auto& v : y)
            {
                const double in = v, out = (b0 * in + b2 * x2 - a1 * y1 - a2 * y2) / a0;
                x2 = x1; x1 = in; y2 = y1; y1 = out; v = out;
            }
        }
        return y;
    }

    /** T30-based RT60 (Schroeder backward integration). */
    double rt60 (const std::vector<double>& x, double fs = FS)
    {
        std::vector<double> sch (x.size());
        double acc = 0;
        for (size_t i = x.size(); i-- > 0;) { acc += x[i] * x[i]; sch[i] = acc; }
        if (sch[0] <= 0) return -1;
        double t5 = -1, t35 = -1;
        for (size_t i = 0; i < sch.size(); ++i)
        {
            const double db = 10 * std::log10 (sch[i] / sch[0] + 1e-30);
            if (t5 < 0 && db <= -5) t5 = (double) i / fs;
            if (db <= -35) { t35 = (double) i / fs; break; }
        }
        return (t5 < 0 || t35 < 0) ? -1 : (t35 - t5) * 2.0;
    }

    void fft (std::vector<std::complex<double>>& a)
    {
        const size_t n = a.size();
        for (size_t i = 1, j = 0; i < n; ++i)
        {
            size_t bit = n >> 1;
            for (; j & bit; bit >>= 1) j ^= bit;
            j ^= bit;
            if (i < j) std::swap (a[i], a[j]);
        }
        for (size_t len = 2; len <= n; len <<= 1)
        {
            const double ang = -2.0 * juce::MathConstants<double>::pi / (double) len;
            const std::complex<double> wl (std::cos (ang), std::sin (ang));
            for (size_t i = 0; i < n; i += len)
            {
                std::complex<double> w (1.0);
                for (size_t j = 0; j < len / 2; ++j)
                {
                    const auto u = a[i + j], v = a[i + j + len / 2] * w;
                    a[i + j] = u + v; a[i + j + len / 2] = u - v; w *= wl;
                }
            }
        }
    }

    /** Colouration: std (dB) of the tail's spectral fine structure, 300 Hz – 6 kHz, after removing a
        1/3-octave trend. Ideal diffuse tail (Gaussian noise) ~5.5 dB; sparse, ringing modes give more. */
    double colouration (const std::vector<float>& x, double fromS)
    {
        constexpr int N = 8192;
        std::vector<std::complex<double>> a ((size_t) N);
        const int s0 = (int) (fromS * FS);
        for (int i = 0; i < N; ++i)
            a[(size_t) i] = (double) x[(size_t) (s0 + i)] * (0.5 - 0.5 * std::cos (2 * juce::MathConstants<double>::pi * i / (N - 1)));
        fft (a);
        std::vector<double> db ((size_t) N / 2);
        for (int k = 1; k < N / 2; ++k) db[(size_t) k] = 10 * std::log10 (std::norm (a[(size_t) k]) + 1e-30);
        const int k0 = (int) (300.0 * N / FS), k1 = (int) (6000.0 * N / FS);
        double s = 0, s2 = 0; int cnt = 0;
        for (int k = k0; k < k1; ++k)
        {
            const int hw = std::max (3, (int) (k * 0.115));
            double m = 0;
            for (int j = k - hw; j <= k + hw; ++j) m += db[(size_t) j];
            const double d = db[(size_t) k] - m / (2 * hw + 1);
            s += d; s2 += d * d; ++cnt;
        }
        const double mean = s / cnt;
        return std::sqrt (s2 / cnt - mean * mean);
    }

    /** Envelope fluctuation in one octave band: std (dB) of the 10 ms RMS around a straight (dB) line. */
    double bandRipple (const std::vector<float>& m, double fc)
    {
        const auto b = band (m, fc);
        const int hop = (int) (0.01 * FS);
        std::vector<double> t, d;
        double ref = -1e9;
        for (int i = (int) (0.1 * FS); i + hop < (int) b.size(); i += hop)
        {
            double s = 0;
            for (int j = i; j < i + hop; ++j) s += b[(size_t) j] * b[(size_t) j];
            const double v = 10 * std::log10 (s / hop + 1e-30);
            if (ref < -1e8) ref = v;
            if (v < ref - 40) break;
            t.push_back ((double) i / FS); d.push_back (v);
        }
        const size_t n = t.size();
        if (n < 5) return 99;
        const double mt = std::accumulate (t.begin(), t.end(), 0.0) / n, md = std::accumulate (d.begin(), d.end(), 0.0) / n;
        double num = 0, den = 0;
        for (size_t i = 0; i < n; ++i) { num += (t[i] - mt) * (d[i] - md); den += (t[i] - mt) * (t[i] - mt); }
        const double slope = num / den;
        double e2 = 0;
        for (size_t i = 0; i < n; ++i) { const double e = d[i] - (md + slope * (t[i] - mt)); e2 += e * e; }
        return std::sqrt (e2 / n);
    }

    double energyDb (const IR& ir)
    {
        double e = 0;
        for (size_t i = 0; i < ir.l.size(); ++i) e += (double) ir.l[i] * ir.l[i] + (double) ir.r[i] * ir.r[i];
        return 10 * std::log10 (e + 1e-30);
    }

    double onsetMs (const IR& ir)
    {
        float pk = 0;
        for (size_t i = 0; i < ir.l.size(); ++i) pk = std::max (pk, std::max (std::abs (ir.l[i]), std::abs (ir.r[i])));
        for (size_t i = 0; i < ir.l.size(); ++i)
            if (std::max (std::abs (ir.l[i]), std::abs (ir.r[i])) > pk * 0.01f) return (double) i / FS * 1000.0;
        return -1;
    }
}

int main (int argc, char** argv)
{
    if (argc > 1) filter = argv[1];
    std::printf ("Aura – reverb-kvalitet og robusthet\n");

    if (section ("farge (metallisk ringing i halen)"))
    {
        const double ideal = colouration (monoOf (noiseIR (2.0, 1.0)), 0.15);
        std::printf ("  ideell hale (støy): %.2f dB\n", ideal);
        for (int a = 0; a < aura::numAlgos; ++a)
        {
            const float d = a == aura::Ambience ? 0.6f : (a == aura::Room ? 1.0f : 2.0f);
            const double c = colouration (monoOf (render (settingsFor (a, d), 0.6)), 0.15);
            check (c <= 6.0, algoName (a) + ", Size 50 %: farging <= 6,0 dB", f2 (c) + " dB");
        }
        for (int a : { (int) aura::Ambience, (int) aura::Room, (int) aura::Chamber, (int) aura::Plate })
            for (float sz : { 0.0f, 1.0f })
            {
                const double c = colouration (monoOf (render (settingsFor (a, 1.0f, sz), 0.6)), 0.15);
                check (c <= 6.4, algoName (a) + ", Size " + std::to_string ((int) (sz * 100)) + " %, 1 s: farging <= 6,4 dB", f2 (c) + " dB");
            }
    }

    if (section ("jevnhet (halen per oktavbånd mot ideell støy)"))
    {
        const auto ref = monoOf (noiseIR (2.0, 3.7));
        for (int a = 0; a < aura::numAlgos; ++a)
        {
            const auto m = monoOf (render (settingsFor (a, 2.0f), 3.7));
            double worst = -99; std::string at;
            for (double f : { 500.0, 1000.0, 2000.0 })
            {
                const double diff = bandRipple (m, f) - bandRipple (ref, f);
                if (diff > worst) { worst = diff; at = std::to_string ((int) f) + " Hz"; }
            }
            check (worst <= 0.4, algoName (a) + ": ujevnhet maks 0,4 dB over ideell", "+" + f2 (worst) + " dB ved " + at);
        }
    }

    if (section ("decay (målt RT60 for halen ved 1 kHz mot innstilling)"))
    {
        for (int a = 0; a < aura::numAlgos; ++a)
            for (float sz : { 0.0f, 0.5f, 1.0f })
                for (float d : { 0.5f, 2.0f, 8.0f })
                {
                    // Decay sets the RT60 of the tail: measure from 40 ms, after the early reflections
                    auto m = monoOf (render (settingsFor (a, d, sz), d * 1.4 + 0.4));
                    m.erase (m.begin(), m.begin() + (int) (0.04 * FS));
                    const double t = rt60 (band (m, 1000.0));
                    const double err = (t - d) / d;
                    check (std::abs (err) <= 0.12, algoName (a) + ", Size " + std::to_string ((int) (sz * 100)) + " %, " + f2 (d) + " s: innen ±12 %",
                           f2 (t) + " s (" + (err >= 0 ? "+" : "") + std::to_string ((int) std::lround (err * 100)) + " %)");
                }
        for (double fs : { 44100.0, 96000.0 })
        {
            const double t = rt60 (band (monoOf (render (settingsFor (aura::Hall, 2.0f), 3.2, fs)), 1000.0, fs), fs);
            check (std::abs (t - 2.0) / 2.0 <= 0.12, "Hall 2 s ved " + std::to_string ((int) fs) + " Hz: innen ±12 %", f2 (t) + " s");
        }
    }

    if (section ("start og nivå"))
    {
        const double plate = onsetMs (render (settingsFor (aura::Plate, 2.0f), 0.3));
        check (plate <= 2.0, "Plate svarer umiddelbart (pre-delay 0)", f2 (plate) + " ms");
        for (int a : { (int) aura::Ambience, (int) aura::Room, (int) aura::Chamber, (int) aura::Vintage })
        {
            const double o = onsetMs (render (settingsFor (a, 1.0f), 0.3));
            check (o <= 8.0, algoName (a) + ": første refleksjon innen 8 ms", f2 (o) + " ms");
        }
        double lo = 1e9, hi = -1e9;
        for (int a = 0; a < aura::numAlgos; ++a)
        {
            const double e = energyDb (render (settingsFor (a, 2.0f), 3.7));
            lo = std::min (lo, e); hi = std::max (hi, e);
            check (e > -8.0 && e < -2.0, algoName (a) + ": nivå (2 s) mellom -8 og -2 dB", f2 (e) + " dB");
        }
        check (hi - lo <= 4.0, "typene ligger innen 4 dB av hverandre", f2 (hi - lo) + " dB");
    }

    if (section ("robusthet"))
    {
        // worst case: longest decay, biggest size, full modulation, loud noise, then automation of everything
        aura::Engine e;
        e.prepare (FS);
        juce::Random rng (7);
        std::vector<float> L (480), R (480);
        float peak = 0.0f; bool finite = true;
        aura::Settings s = settingsFor (aura::Hall, 20.0f, 1.0f, 1.0f);
        for (int blk = 0; blk < 3000; ++blk) // 30 s
        {
            for (int i = 0; i < 480; ++i) { L[(size_t) i] = blk < 1000 ? rng.nextFloat() * 2 - 1 : 0.0f; R[(size_t) i] = blk < 1000 ? rng.nextFloat() * 2 - 1 : 0.0f; }
            if (blk >= 1000 && blk < 2000) // random automation, including algorithm changes
            {
                s.algo = rng.nextInt (aura::numAlgos); s.preDelayMs = rng.nextFloat() * 250; s.decayS = 0.2f + rng.nextFloat() * 19.8f;
                s.size = rng.nextFloat(); s.tone = rng.nextFloat() * 2 - 1; s.lowCutHz = 20 + rng.nextFloat() * 580; s.mod = rng.nextFloat();
            }
            float* ch[2] = { L.data(), R.data() };
            e.process (ch, 2, 2, 480, s);
            for (int i = 0; i < 480; ++i)
            {
                finite = finite && std::isfinite (L[(size_t) i]) && std::isfinite (R[(size_t) i]);
                peak = std::max (peak, std::max (std::abs (L[(size_t) i]), std::abs (R[(size_t) i])));
            }
        }
        check (finite, "ingen NaN/inf ved 20 s decay, full modulasjon og vill automasjon", finite ? "ok" : "NaN");
        check (peak < 8.0f, "ingen oppbygging (topp < +18 dBFS på full støy)", f2 (20 * std::log10 (peak)) + " dBFS");

        float tailPeak = 0.0f; // the last automation set a finite decay: the tail must die out
        s.decayS = 1.0f;
        for (int blk = 0; blk < 1500; ++blk)
        {
            std::fill (L.begin(), L.end(), 0.0f); std::fill (R.begin(), R.end(), 0.0f);
            float* ch[2] = { L.data(), R.data() };
            e.process (ch, 2, 2, 480, s);
            if (blk > 1400) for (int i = 0; i < 480; ++i) tailPeak = std::max (tailPeak, std::abs (L[(size_t) i]));
        }
        check (tailPeak < 1.0e-4f, "halen dør ut etter stillhet (decay 1 s)", f2 (20 * std::log10 (tailPeak + 1e-12f)) + " dBFS");

        // mono in -> mono out
        aura::Engine m;
        m.prepare (FS);
        std::vector<float> x (48000, 0.0f);
        x[0] = 1.0f;
        float* mch[1] = { x.data() };
        m.process (mch, 1, 1, 48000, settingsFor (aura::Room, 1.0f));
        double e2 = 0; for (auto v : x) e2 += (double) v * v;
        check (e2 > 1.0e-3, "mono inn / mono ut gir reverb", f2 (10 * std::log10 (e2)) + " dB");
    }

    if (section ("cpu"))
    {
        aura::Engine e;
        e.prepare (FS);
        juce::Random rng (3);
        std::vector<float> L (512), R (512);
        const int blocks = (int) (20.0 * FS / 512);
        const auto t0 = std::chrono::steady_clock::now();
        for (int b = 0; b < blocks; ++b)
        {
            for (int i = 0; i < 512; ++i) { L[(size_t) i] = rng.nextFloat() - 0.5f; R[(size_t) i] = rng.nextFloat() - 0.5f; }
            float* ch[2] = { L.data(), R.data() };
            e.process (ch, 2, 2, 512, settingsFor (aura::Hall, 2.0f));
        }
        const double secs = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
        const double pct = secs / 20.0 * 100.0;
        check (pct < 8.0, "CPU under 8 % av én kjerne (stereo, 48 kHz)", f2 (pct) + " %");
    }

    std::printf ("\n%d av %d kontroller OK\n", checks - failures, checks);
    return failures == 0 ? 0 : 1;
}
