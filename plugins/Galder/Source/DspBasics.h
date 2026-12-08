#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <complex>
#include <cstdint>
#include <cstring>
#include <vector>

// Small allocation-free building blocks shared by all Galder modules.
namespace galder
{
    constexpr float pi = 3.14159265358979f;
    constexpr int subBlock = 32;   // coefficient update interval for modulated filters

    inline float dbToGain (float db) noexcept   { return std::pow (10.0f, db * 0.05f); }
    inline float gainToDb (float g) noexcept    { return 20.0f * std::log10 (std::max (g, 1.0e-9f)); }
    inline float powToDb (float p) noexcept     { return 10.0f * std::log10 (std::max (p, 1.0e-18f)); }
    inline float msToCoeff (float ms, double sr) noexcept
    {
        return ms <= 0.0f ? 1.0f : (float) (1.0 - std::exp (-1.0 / (std::max (1.0e-3, (double) ms) * 0.001 * sr)));
    }
    inline float clamp01 (float x) noexcept { return std::clamp (x, 0.0f, 1.0f); }
    inline float smoothstep (float a, float b, float x) noexcept
    {
        const float t = clamp01 ((x - a) / (b - a));
        return t * t * (3.0f - 2.0f * t);
    }

    //==========================================================================
    /** RBJ biquad, transposed direct form II. Coefficients computed in double. */
    struct Biquad
    {
        enum Type { Bell, LowShelf, HighShelf, LowPass, HighPass, Notch, BandPass, AllPass };

        float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;

        void reset() noexcept { z1 = z2 = 0; }
        void setIdentity() noexcept { b0 = 1; b1 = b2 = a1 = a2 = 0; }

        inline float process (float x) noexcept
        {
            const float y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            return y;
        }

        void set (Type t, double sr, double f, double q, double gainDb = 0.0)
        {
            f = std::clamp (f, 10.0, sr * 0.49);
            q = std::max (0.05, q);
            const double w0 = 2.0 * juce::MathConstants<double>::pi * f / sr;
            const double cw = std::cos (w0), sw = std::sin (w0);
            const double alpha = sw / (2.0 * q);
            const double A = std::pow (10.0, gainDb / 40.0);
            double B0 = 1, B1 = 0, B2 = 0, A0 = 1, A1 = 0, A2 = 0;
            switch (t)
            {
                case Bell:
                    B0 = 1 + alpha * A; B1 = -2 * cw; B2 = 1 - alpha * A;
                    A0 = 1 + alpha / A; A1 = -2 * cw; A2 = 1 - alpha / A; break;
                case LowShelf:
                case HighShelf:
                {
                    const double sA = 2.0 * std::sqrt (A) * alpha;
                    if (t == HighShelf)
                    {
                        B0 = A * ((A + 1) + (A - 1) * cw + sA); B1 = -2 * A * ((A - 1) + (A + 1) * cw);
                        B2 = A * ((A + 1) + (A - 1) * cw - sA); A0 = (A + 1) - (A - 1) * cw + sA;
                        A1 = 2 * ((A - 1) - (A + 1) * cw);      A2 = (A + 1) - (A - 1) * cw - sA;
                    }
                    else
                    {
                        B0 = A * ((A + 1) - (A - 1) * cw + sA); B1 = 2 * A * ((A - 1) - (A + 1) * cw);
                        B2 = A * ((A + 1) - (A - 1) * cw - sA); A0 = (A + 1) + (A - 1) * cw + sA;
                        A1 = -2 * ((A - 1) + (A + 1) * cw);     A2 = (A + 1) + (A - 1) * cw - sA;
                    }
                    break;
                }
                case LowPass:
                    B0 = (1 - cw) / 2; B1 = 1 - cw; B2 = (1 - cw) / 2; A0 = 1 + alpha; A1 = -2 * cw; A2 = 1 - alpha; break;
                case HighPass:
                    B0 = (1 + cw) / 2; B1 = -(1 + cw); B2 = (1 + cw) / 2; A0 = 1 + alpha; A1 = -2 * cw; A2 = 1 - alpha; break;
                case Notch:
                    B0 = 1; B1 = -2 * cw; B2 = 1; A0 = 1 + alpha; A1 = -2 * cw; A2 = 1 - alpha; break;
                case BandPass: // constant 0 dB peak gain
                    B0 = alpha; B1 = 0; B2 = -alpha; A0 = 1 + alpha; A1 = -2 * cw; A2 = 1 - alpha; break;
                case AllPass:
                    B0 = 1 - alpha; B1 = -2 * cw; B2 = 1 + alpha; A0 = 1 + alpha; A1 = -2 * cw; A2 = 1 - alpha; break;
            }
            b0 = (float) (B0 / A0); b1 = (float) (B1 / A0); b2 = (float) (B2 / A0);
            a1 = (float) (A1 / A0); a2 = (float) (A2 / A0);
        }

        /** Magnitude response in dB (for displays). */
        double magnitudeDb (double f, double sr) const
        {
            const double w = 2.0 * juce::MathConstants<double>::pi * f / sr;
            const std::complex<double> z1c = std::polar (1.0, -w), z2c = std::polar (1.0, -2.0 * w);
            const auto num = (double) b0 + (double) b1 * z1c + (double) b2 * z2c;
            const auto den = 1.0 + (double) a1 * z1c + (double) a2 * z2c;
            return 20.0 * std::log10 (std::max (1.0e-12, std::abs (num) / std::max (1.0e-12, std::abs (den))));
        }
    };

    /** One-pole lowpass (used for smoothing and simple splits). */
    struct OnePole
    {
        float a = 1.0f, y = 0.0f;
        void setCutoff (double sr, double f) { a = (float) (1.0 - std::exp (-2.0 * juce::MathConstants<double>::pi * f / sr)); }
        void setTime (double sr, float ms) { a = msToCoeff (ms, sr); }
        inline float process (float x) noexcept { y += a * (x - y); return y; }
        void reset (float v = 0.0f) { y = v; }
    };

    /** Peak/RMS-ish envelope follower with separate attack and release. Works on power or |x|. */
    struct Envelope
    {
        float att = 1.0f, rel = 1.0f, y = 0.0f;
        void set (double sr, float attackMs, float releaseMs) { att = msToCoeff (attackMs, sr); rel = msToCoeff (releaseMs, sr); }
        inline float process (float x) noexcept { y += (x > y ? att : rel) * (x - y); return y; }
        void reset (float v = 0.0f) { y = v; }
    };

    /** Power-of-two circular delay line with fractional (Hermite) reads. */
    class DelayLine
    {
    public:
        void setMaxSamples (int n)
        {
            int sz = 1;
            while (sz < n + 4) sz <<= 1;
            buf.assign ((size_t) sz, 0.0f);
            mask = sz - 1;
            pos = 0;
        }
        void clear() { std::fill (buf.begin(), buf.end(), 0.0f); }
        inline void push (float x) noexcept { pos = (pos + 1) & mask; buf[(size_t) pos] = x; }
        inline float at (int d) const noexcept { return buf[(size_t) ((pos - d) & mask)]; }
        inline float read (float d) const noexcept
        {
            d = std::max (1.0f, d);
            const int i = (int) d;
            const float f = d - (float) i;
            const float xm1 = at (i - 1), x0 = at (i), x1 = at (i + 1), x2 = at (i + 2);
            const float c1 = 0.5f * (x1 - xm1);
            const float c2 = xm1 - 2.5f * x0 + 2.0f * x1 - 0.5f * x2;
            const float c3 = 0.5f * (x2 - xm1) + 1.5f * (x0 - x1);
            return ((c3 * f + c2) * f + c1) * f + x0;
        }
        int size() const { return mask + 1; }

    private:
        std::vector<float> buf { 1, 0.0f };
        int mask = 0, pos = 0;
    };

    /** Fixed integer delay (latency compensation). */
    class FixedDelay
    {
    public:
        void prepare (int samples) { d = std::max (0, samples); buf.assign ((size_t) d + 1, 0.0f); w = 0; }
        void clear() { std::fill (buf.begin(), buf.end(), 0.0f); }
        inline float process (float x) noexcept
        {
            if (d == 0) return x;
            buf[(size_t) w] = x;
            w = (w + 1) % (d + 1);
            return buf[(size_t) w];
        }
        int getDelay() const { return d; }

    private:
        std::vector<float> buf { 1, 0.0f };
        int d = 0, w = 0;
    };

    /** Linear ramp for clickless on/off of a module (bypass crossfade). */
    struct Fader
    {
        float v = 0.0f, step = 0.01f;
        void prepare (double sr, float ms = 15.0f) { step = 1.0f / std::max (1.0f, (float) sr * ms * 0.001f); }
        inline float next (bool on) noexcept
        {
            if (on) { v = std::min (1.0f, v + step); } else { v = std::max (0.0f, v - step); }
            return v;
        }
        bool silent (bool on) const noexcept { return ! on && v <= 0.0f; }
        bool full (bool on) const noexcept { return on && v >= 1.0f; }
    };

    /** Small deterministic random generator (audio thread safe). */
    struct Rng
    {
        uint32_t s = 0x9e3779b9u;
        inline float next() noexcept { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return (float) (s & 0xffffff) / 16777216.0f; }
        inline float bipolar() noexcept { return next() * 2.0f - 1.0f; }
    };

    /** Smooth random walk in [-1, 1] at roughly 'rate' Hz (modulation without periodic swell). */
    struct RandomWalk
    {
        Rng rng; float cur = 0, target = 0, phase = 1, inc = 0.001f;
        void prepare (double sr, float rateHz, uint32_t seed) { rng.s = seed * 2654435761u + 1u; inc = rateHz / (float) sr; }
        void setRate (double sr, float rateHz) { inc = rateHz / (float) sr; }
        inline float next() noexcept
        {
            phase += inc;
            if (phase >= 1.0f) { phase -= 1.0f; cur = target; target = rng.bipolar(); }
            const float p = phase * phase * (3.0f - 2.0f * phase);
            return cur + (target - cur) * p;
        }
    };

    /** Butterworth Q values for cascaded 2nd-order sections (order = 2 * sections). */
    inline double butterQ (int sections, int k)
    {
        return 1.0 / (2.0 * std::cos (juce::MathConstants<double>::pi * (2.0 * k + 1.0) / (4.0 * sections)));
    }
}
