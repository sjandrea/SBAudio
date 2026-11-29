#pragma once

// Synthetic test material for the Renske tests: a sung vocal with vibrato, formants, breath and
// sibilants, crowd noise (cheering, applause, sing-along), tones, clicks and crackle.
// Everything is generated from fixed seeds, so every run gives exactly the same numbers.

#include <juce_core/juce_core.h>
#include <juce_dsp/juce_dsp.h>
#include <cmath>
#include <vector>

namespace renske_test
{
    struct Seg { int a, b; };

    inline double db (double v) { return 10.0 * std::log10 (v + 1.0e-30); }

    inline double energy (const std::vector<float>& x, int a, int b, int off = 0)
    {
        double e = 0;
        for (int i = a; i < b; ++i)
            if (i + off >= 0 && i + off < (int) x.size()) e += (double) x[(size_t) (i + off)] * x[(size_t) (i + off)];
        return e;
    }

    /** Error of out (delayed by lat) against ref over the segments, relative to ref, in dB. */
    inline double errDb (const std::vector<float>& ref, const std::vector<float>& out, int lat, const std::vector<Seg>& segs)
    {
        double e = 0, r = 0;
        for (auto& s : segs)
            for (int i = s.a; i < s.b; ++i)
            {
                if (i + lat >= (int) out.size()) break;
                const double d = out[(size_t) (i + lat)] - ref[(size_t) i];
                e += d * d; r += (double) ref[(size_t) i] * ref[(size_t) i];
            }
        return db (e / (r + 1.0e-30));
    }

    /** Change of the magnitude spectrum (phase ignored) of out (delayed by lat) against ref over the
        segments, relative to ref, in dB. Filters that only shift the phase (narrow notches) change the
        waveform a lot but the sound very little; this measures the sound. */
    inline double specChangeDb (const std::vector<float>& ref, const std::vector<float>& out, int lat, const std::vector<Seg>& segs)
    {
        constexpr int ord = 12, N = 1 << ord, hop = N / 4;
        juce::dsp::FFT fft (ord);
        std::vector<float> a ((size_t) (2 * N)), b ((size_t) (2 * N)), w ((size_t) N);
        for (int n = 0; n < N; ++n) w[(size_t) n] = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) n / (float) N);
        double e = 0, r = 0;
        for (auto& sg : segs)
            for (int st = sg.a; st + N <= sg.b && st + N + lat <= (int) out.size(); st += hop)
            {
                std::fill (a.begin(), a.end(), 0.0f); std::fill (b.begin(), b.end(), 0.0f);
                for (int n = 0; n < N; ++n) { a[(size_t) n] = ref[(size_t) (st + n)] * w[(size_t) n]; b[(size_t) n] = out[(size_t) (st + n + lat)] * w[(size_t) n]; }
                fft.performFrequencyOnlyForwardTransform (a.data()); fft.performFrequencyOnlyForwardTransform (b.data());
                for (int k = 0; k <= N / 2; ++k) { const double d = b[(size_t) k] - a[(size_t) k]; e += d * d; r += (double) a[(size_t) k] * a[(size_t) k]; }
            }
        return db (e / (r + 1.0e-30));
    }

    /** Level of one frequency (single-bin DFT) in dB, from 'start'. */
    inline double toneDb (const std::vector<float>& x, double f, double sr, int start, int end = -1)
    {
        if (end < 0) end = (int) x.size();
        double re = 0, im = 0;
        for (int i = start; i < end; ++i)
        {
            const double w = 2.0 * juce::MathConstants<double>::pi * f * i / sr;
            re += x[(size_t) i] * std::cos (w); im += x[(size_t) i] * std::sin (w);
        }
        return 20.0 * std::log10 (2.0 * std::sqrt (re * re + im * im) / (end - start) + 1.0e-12);
    }

    struct BandPass
    {
        double b0, b2, a1, a2, x1 = 0, x2 = 0, y1 = 0, y2 = 0;
        BandPass (double f, double q, double sr)
        {
            const double w = 2.0 * juce::MathConstants<double>::pi * f / sr, al = std::sin (w) / (2.0 * q), a0 = 1.0 + al;
            b0 = al / a0; b2 = -al / a0; a1 = -2.0 * std::cos (w) / a0; a2 = (1.0 - al) / a0;
        }
        float process (float x)
        {
            const double y = b0 * x + b2 * x2 - a1 * y1 - a2 * y2;
            x2 = x1; x1 = x; y2 = y1; y1 = y;
            return (float) y;
        }
    };

    struct Vocal
    {
        std::vector<float> x, sib, pitch;     // signal, the sibilants alone, true pitch per sample (0 = none)
        std::vector<Seg> voiced, gaps, sibs;
    };

    /** Phrases of 1.6 s with 0.7 s pauses; an 'S' (110 ms) before every phrase. scale 1 = high voice
        (196..330 Hz), 0.55 = low voice (108..182 Hz). */
    inline Vocal makeVocal (int len, double sr, double scale, juce::Random& rnd)
    {
        Vocal v;
        v.x.assign ((size_t) len, 0.0f); v.sib.assign ((size_t) len, 0.0f); v.pitch.assign ((size_t) len, 0.0f);
        const double notes[] = { 196, 220, 247, 262, 294, 330, 262, 220 };
        const double phrase = 1.6, gap = 0.7, pi2 = 2.0 * juce::MathConstants<double>::pi;
        std::vector<double> ph (80, 0.0);
        BandPass s1 (6500, 1.2, sr), s2 (6500, 1.2, sr);
        auto formant = [] (double f, double fc, double bw) { const double d = (f - fc) / (bw * 0.5); return 1.0 / std::sqrt (1 + d * d); };
        for (double t0 = 0.5; t0 + phrase < len / sr; t0 += phrase + gap)
        {
            const int a = (int) (t0 * sr), b = (int) ((t0 + phrase) * sr);
            v.voiced.push_back ({ a + (int) (0.05 * sr), b - (int) (0.05 * sr) });
            v.gaps.push_back ({ b + (int) (0.25 * sr), b + (int) ((gap - 0.14) * sr) });
            const int sa = a - (int) (0.11 * sr);
            v.sibs.push_back ({ sa, a });
            for (int i = sa; i < a; ++i)
            {
                const double e = std::sin (juce::MathConstants<double>::pi * (i - sa) / (a - sa));
                v.sib[(size_t) i] = (float) (0.25 * e * s2.process (s1.process (rnd.nextFloat() * 2 - 1)));
            }
            const int first = rnd.nextInt (8);
            for (int i = a; i < b; ++i)
            {
                const double t = (i - a) / sr;
                const int note = (first + (int) (t / 0.4)) % 8;
                const double tn = std::fmod (t, 0.4);
                const double f0 = notes[note] * scale * (1 + (tn > 0.15 ? 0.02 * std::sin (pi2 * 5.5 * t) : 0.0));
                const double env = std::min (1.0, t / 0.03) * std::min (1.0, (phrase - t) / 0.08);
                double s = 0;
                for (int h = 1; h < 80 && h * f0 < 9000; ++h)
                {
                    ph[(size_t) h] += pi2 * h * f0 / sr;
                    const double f = h * f0;
                    s += (1.0 / h) * (formant (f, 700, 130) + 0.7 * formant (f, 1200, 150) + 0.35 * formant (f, 2600, 220) + 0.05)
                         * std::sin (ph[(size_t) h]);
                }
                s += 0.004 * (rnd.nextFloat() * 2 - 1);   // breathiness
                v.x[(size_t) i] = (float) (0.12 * env * s);
                v.pitch[(size_t) i] = (float) f0;
            }
        }
        for (int i = 0; i < len; ++i) v.x[(size_t) i] += v.sib[(size_t) i];
        return v;
    }

    /** kind 0 = cheering, 1 = + applause, 2 = + four voices singing along. */
    inline std::vector<float> makeCrowd (int len, double sr, juce::Random& rnd, int kind)
    {
        std::vector<float> c ((size_t) len, 0.0f);
        double lp = 0, hp = 0, prev = 0, mod = 1, modT = 1;
        BandPass vb (1800, 0.6, sr);
        for (int i = 0; i < len; ++i)
        {
            if (i % 4800 == 0) modT = 0.5 + rnd.nextFloat();
            mod += 0.0005 * (modT - mod);
            const double n = rnd.nextFloat() * 2 - 1;
            lp += 0.25 * (n - lp); const double h = lp - prev; prev = lp; hp = 0.97 * hp + h;
            c[(size_t) i] = (float) (vb.process ((float) hp) * 0.6 * mod + 0.15 * lp * mod);
        }
        if (kind >= 1)
        {
            BandPass cb (2000, 0.9, sr);
            std::vector<float> imp ((size_t) len, 0.0f);
            for (int i = 0; i < len; ++i)
                if (rnd.nextFloat() < 50.0 / sr)
                {
                    const float g = 0.5f + rnd.nextFloat();
                    for (int k = 0; k < 240 && i + k < len; ++k) imp[(size_t) (i + k)] += g * (rnd.nextFloat() * 2 - 1) * std::exp (-k / 40.0f);
                }
            for (int i = 0; i < len; ++i) c[(size_t) i] += 0.8f * cb.process (imp[(size_t) i]);
        }
        if (kind >= 2)
        {
            double phs[4] {}, f[4] = { 180, 233, 270, 310 };
            for (int i = 0; i < len; ++i)
            {
                if (i % 24000 == 0) for (auto& ff : f) ff = 150 + rnd.nextFloat() * 250;
                double s = 0;
                for (int v = 0; v < 4; ++v)
                {
                    phs[v] += 2.0 * juce::MathConstants<double>::pi * f[v] / sr;
                    for (int h = 1; h <= 8; ++h) s += std::sin (h * phs[v]) / h;
                }
                c[(size_t) i] += (float) (0.03 * s);
            }
        }
        return c;
    }

    /** Scales c so that ref is ratioDb louder than c. */
    inline void scaleTo (std::vector<float>& c, const std::vector<float>& ref, double ratioDb)
    {
        const double ec = energy (c, 0, (int) c.size()), er = energy (ref, 0, (int) ref.size());
        const double g = std::sqrt (er / ec) * std::pow (10.0, -ratioDb / 20.0);
        for (auto& v : c) v = (float) (v * g);
    }

    /** A steady chord (music-like, not impulsive). */
    inline std::vector<float> makeChord (int len, double sr)
    {
        std::vector<float> x ((size_t) len);
        const double pi2 = 2.0 * juce::MathConstants<double>::pi;
        for (int i = 0; i < len; ++i)
        {
            const double t = i / sr;
            x[(size_t) i] = (float) (0.15 * std::sin (pi2 * 196 * t) + 0.1 * std::sin (pi2 * 247 * t + 1)
                                     + 0.08 * std::sin (pi2 * 294 * t + 2) + 0.05 * std::sin (pi2 * 392 * t));
        }
        return x;
    }
}
