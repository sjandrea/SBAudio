namespace sbaudio
{
using namespace juce;

namespace
{
    struct KnobGeo
    {
        Point<float> c;
        float r, size, angle, start, end, pos, zeroPos;
        bool bipolar;
        Colour fill;
    };

    /** Soft, layered contact shadow under a round body (cheap stand-in for a blur). */
    void bodyShadow (Graphics& g, Rectangle<float> body, float alpha, float drop)
    {
        for (int i = 4; i >= 1; --i)
        {
            const float e = (float) i * body.getWidth() * 0.035f;
            g.setColour (Colours::black.withAlpha (alpha / 4.0f));
            g.fillEllipse (body.expanded (e).translated (0.0f, drop * (0.6f + 0.15f * (float) i)));
        }
    }

    void valueArc (Graphics& g, const KnobGeo& k, float radius, float width, Colour track, bool glow)
    {
        Path tr;
        tr.addCentredArc (k.c.x, k.c.y, radius, radius, 0.0f, k.start, k.end, true);
        g.setColour (track);
        g.strokePath (tr, PathStrokeType (width + 2.0f, PathStrokeType::curved, PathStrokeType::rounded));
        const float a0 = k.start + k.zeroPos * (k.end - k.start);
        if (std::abs (k.pos - k.zeroPos) < 0.001f)
            return;
        Path v;
        v.addCentredArc (k.c.x, k.c.y, radius, radius, 0.0f, jmin (a0, k.angle), jmax (a0, k.angle), true);
        if (glow)
        {
            g.setColour (k.fill.withAlpha (0.12f));
            g.strokePath (v, PathStrokeType (width + 9.0f, PathStrokeType::curved, PathStrokeType::rounded));
            g.setColour (k.fill.withAlpha (0.25f));
            g.strokePath (v, PathStrokeType (width + 4.0f, PathStrokeType::curved, PathStrokeType::rounded));
        }
        g.setColour (k.fill);
        g.strokePath (v, PathStrokeType (width, PathStrokeType::curved, PathStrokeType::rounded));
    }

    //==========================================================================
    // Aura: dark glass sphere with a halo that grows with the value
    void drawHaloKnob (Graphics& g, const KnobGeo& k, bool enabled)
    {
        const auto& t = theme();
        const float arcW = jmax (2.0f, k.size * 0.032f);
        valueArc (g, k, k.r - arcW, arcW, Colours::black.withAlpha (0.45f), true);

        const float br = k.r - arcW * 2.0f - 6.0f;
        if (br < 3.0f) return;
        auto body = Rectangle<float> (br * 2.0f, br * 2.0f).withCentre (k.c);

        g.setGradientFill (ColourGradient (k.fill.withAlpha (0.10f + 0.30f * k.pos), k.c.x, k.c.y,
                                           k.fill.withAlpha (0.0f), k.c.x + br * 1.45f, k.c.y, true));
        g.fillEllipse (body.expanded (br * 0.45f));
        bodyShadow (g, body, 0.55f, br * 0.10f);

        ColourGradient sphere (t.panel.brighter (0.9f).interpolatedWith (k.fill, 0.25f), k.c.x - br * 0.35f, k.c.y - br * 0.45f,
                               t.bg.darker (0.6f), k.c.x + br * 0.7f, k.c.y + br * 0.9f, true);
        sphere.addColour (0.45, t.panel.brighter (0.25f));
        g.setGradientFill (sphere);
        g.fillEllipse (body);

        // rim light from above, dark edge below
        g.setGradientFill (ColourGradient (Colours::white.withAlpha (0.45f), 0.0f, body.getY(),
                                           Colours::white.withAlpha (0.0f), 0.0f, body.getCentreY() + br * 0.2f, false));
        g.drawEllipse (body.reduced (0.6f), 1.2f);
        g.setColour (Colours::black.withAlpha (0.5f));
        g.drawEllipse (body.expanded (0.5f), 1.0f);

        // specular highlight
        auto spec = Rectangle<float> (br * 0.9f, br * 0.5f).withCentre ({ k.c.x - br * 0.18f, k.c.y - br * 0.52f });
        g.setGradientFill (ColourGradient (Colours::white.withAlpha (0.30f), spec.getCentreX(), spec.getY(),
                                           Colours::white.withAlpha (0.0f), spec.getCentreX(), spec.getBottom(), false));
        g.fillEllipse (spec);

        // glowing pointer dot
        const auto p = k.c.getPointOnCircumference (br * 0.70f, k.angle);
        const float d = jmax (3.0f, br * 0.16f);
        g.setColour (k.fill.withAlpha (enabled ? 0.35f : 0.1f));
        g.fillEllipse (Rectangle<float> (d * 2.6f, d * 2.6f).withCentre (p));
        g.setColour (enabled ? t.accent2 : t.textDim);
        g.fillEllipse (Rectangle<float> (d, d).withCentre (p));
    }

    //==========================================================================
    // OptoTube: glossy bakelite skirt with a chicken-head pointer and a cream scale
    void drawBakeliteKnob (Graphics& g, const KnobGeo& k, bool enabled)
    {
        const auto& t = theme();
        const float tick = jmax (3.0f, k.size * 0.05f);
        for (int i = 0; i <= 10; ++i)
        {
            const float a = k.start + (float) i / 10.0f * (k.end - k.start);
            const auto p1 = k.c.getPointOnCircumference (k.r - 1.0f, a), p2 = k.c.getPointOnCircumference (k.r - 1.0f - tick * (i % 5 == 0 ? 1.6f : 1.0f), a);
            g.setColour (t.accent2.withAlpha (i % 5 == 0 ? 0.75f : 0.45f));
            g.drawLine ({ p1, p2 }, i % 5 == 0 ? 1.6f : 1.1f);
        }
        const float arcR = k.r - tick * 1.6f - 5.0f, arcW = jmax (2.0f, k.size * 0.028f);
        valueArc (g, k, arcR, arcW, Colours::black.withAlpha (0.4f), true);

        const float br = arcR - arcW - 5.0f;
        if (br < 3.0f) return;
        auto body = Rectangle<float> (br * 2.0f, br * 2.0f).withCentre (k.c);
        bodyShadow (g, body, 0.75f, br * 0.14f);

        // skirt
        g.setGradientFill (ColourGradient (Colour (0xff4a3527), k.c.x, body.getY(), Colour (0xff0e0907), k.c.x, body.getBottom(), false));
        g.fillEllipse (body);
        g.setColour (Colours::black.withAlpha (0.7f));
        g.drawEllipse (body, 1.0f);
        // fluting on the skirt edge
        for (int i = 0; i < 36; ++i)
        {
            const float a = (float) i * MathConstants<float>::twoPi / 36.0f;
            g.setColour (Colours::black.withAlpha (0.25f));
            g.drawLine ({ k.c.getPointOnCircumference (br * 0.86f, a), k.c.getPointOnCircumference (br * 0.98f, a) }, 1.0f);
        }
        // cap
        auto cap = body.reduced (br * 0.16f);
        g.setGradientFill (ColourGradient (Colour (0xff5e4432), k.c.x - br * 0.3f, k.c.y - br * 0.4f,
                                           Colour (0xff140d09), k.c.x + br * 0.6f, k.c.y + br * 0.7f, true));
        g.fillEllipse (cap);
        g.setGradientFill (ColourGradient (Colours::white.withAlpha (0.28f), 0.0f, cap.getY(),
                                           Colours::white.withAlpha (0.0f), 0.0f, cap.getCentreY(), false));
        g.drawEllipse (cap.reduced (0.5f), 1.0f);

        // chicken-head pointer
        Path ptr;
        ptr.startNewSubPath (0.0f, -br * 1.02f);
        ptr.quadraticTo (br * 0.20f, -br * 0.35f, br * 0.27f, br * 0.22f);
        ptr.quadraticTo (0.0f, br * 0.50f, -br * 0.27f, br * 0.22f);
        ptr.quadraticTo (-br * 0.20f, -br * 0.35f, 0.0f, -br * 1.02f);
        ptr.closeSubPath();
        const auto rot = AffineTransform::rotation (k.angle).translated (k.c);
        g.setColour (Colours::black.withAlpha (0.55f));
        g.fillPath (ptr, rot.translated (0.0f, br * 0.08f));
        g.setGradientFill (ColourGradient (Colour (0xff3d2c21), k.c.x - br * 0.3f, k.c.y - br * 0.5f,
                                           Colour (0xff080504), k.c.x + br * 0.5f, k.c.y + br * 0.6f, true));
        g.fillPath (ptr, rot);
        g.setColour (Colours::white.withAlpha (0.15f));
        g.strokePath (ptr, PathStrokeType (1.0f), rot);
        // cream inlay line
        g.setColour (enabled ? t.accent2 : t.textDim);
        g.drawLine ({ k.c.getPointOnCircumference (br * 0.15f, k.angle), k.c.getPointOnCircumference (br * 0.92f, k.angle) },
                    jmax (1.8f, br * 0.07f));
        // gloss
        auto spec = Rectangle<float> (br * 0.8f, br * 0.36f).withCentre ({ k.c.x - br * 0.22f, k.c.y - br * 0.55f });
        g.setGradientFill (ColourGradient (Colours::white.withAlpha (0.22f), spec.getCentreX(), spec.getY(),
                                           Colours::white.withAlpha (0.0f), spec.getCentreX(), spec.getBottom(), false));
        g.fillEllipse (spec);
    }

    //==========================================================================
    // Nordlys: machined body with a ring of LEDs
    void drawLedKnob (Graphics& g, const KnobGeo& k, bool enabled)
    {
        const auto& t = theme();
        const int n = 21;
        const float dot = jmax (2.2f, k.size * 0.042f), ringR = k.r - dot;
        for (int i = 0; i < n; ++i)
        {
            const float u = (float) i / (float) (n - 1);
            const float a = k.start + u * (k.end - k.start);
            const auto p = k.c.getPointOnCircumference (ringR, a);
            const bool lit = enabled && (k.bipolar ? (u >= jmin (k.zeroPos, k.pos) - 0.02f && u <= jmax (k.zeroPos, k.pos) + 0.02f)
                                                   : (u <= k.pos + 0.02f && k.pos > 0.001f));
            if (lit)
            {
                g.setColour (k.fill.withAlpha (0.22f));
                g.fillEllipse (Rectangle<float> (dot * 3.2f, dot * 3.2f).withCentre (p));
                g.setColour (k.fill);
                g.fillEllipse (Rectangle<float> (dot, dot).withCentre (p));
                g.setColour (Colours::white.withAlpha (0.7f));
                g.fillEllipse (Rectangle<float> (dot * 0.4f, dot * 0.4f).withCentre (p.translated (-dot * 0.12f, -dot * 0.12f)));
            }
            else
            {
                g.setColour (Colours::black.withAlpha (0.6f));
                g.fillEllipse (Rectangle<float> (dot, dot).withCentre (p));
                g.setColour (Colours::white.withAlpha (0.08f));
                g.drawEllipse (Rectangle<float> (dot, dot).withCentre (p), 0.7f);
            }
        }

        const float br = ringR - dot * 1.8f - 2.0f;
        if (br < 3.0f) return;
        auto body = Rectangle<float> (br * 2.0f, br * 2.0f).withCentre (k.c);
        bodyShadow (g, body, 0.65f, br * 0.12f);

        g.setGradientFill (ColourGradient (t.panel.brighter (0.6f), k.c.x, body.getY(), t.bg.darker (0.5f), k.c.x, body.getBottom(), false));
        g.fillEllipse (body);
        g.setColour (Colours::black.withAlpha (0.7f));
        g.drawEllipse (body, 1.0f);

        // machined top with concentric sheen
        auto top = body.reduced (br * 0.14f);
        g.setGradientFill (ColourGradient (t.panel.brighter (0.35f), k.c.x - br * 0.3f, top.getY(),
                                           t.bg.darker (0.3f), k.c.x + br * 0.3f, top.getBottom(), false));
        g.fillEllipse (top);
        for (int i = 1; i <= 4; ++i)
        {
            g.setColour (Colours::white.withAlpha (0.035f));
            g.drawEllipse (top.reduced (top.getWidth() * 0.1f * (float) i), 1.0f);
        }
        g.setGradientFill (ColourGradient (Colours::white.withAlpha (0.35f), 0.0f, top.getY(),
                                           Colours::white.withAlpha (0.0f), 0.0f, top.getCentreY(), false));
        g.drawEllipse (top.reduced (0.5f), 1.0f);

        // pointer
        const auto p1 = k.c.getPointOnCircumference (br * 0.35f, k.angle), p2 = k.c.getPointOnCircumference (br * 0.80f, k.angle);
        if (enabled)
        {
            g.setColour (t.accent2.withAlpha (0.35f));
            g.drawLine ({ p1, p2 }, jmax (5.0f, br * 0.18f));
        }
        g.setColour (enabled ? Colours::white.withAlpha (0.92f) : t.textDim);
        g.drawLine ({ p1, p2 }, jmax (2.0f, br * 0.07f));
    }
    //==========================================================================
    // shared pieces for the remaining styles

    /** Round body with a top-lit gradient, rim light and dark edge. */
    void litDisc (Graphics& g, Rectangle<float> body, Colour top, Colour bottom, float rimAlpha = 0.35f)
    {
        g.setGradientFill (ColourGradient (top, body.getCentreX(), body.getY(), bottom, body.getCentreX(), body.getBottom(), false));
        g.fillEllipse (body);
        g.setGradientFill (ColourGradient (Colours::white.withAlpha (rimAlpha), 0.0f, body.getY(),
                                           Colours::white.withAlpha (0.0f), 0.0f, body.getCentreY(), false));
        g.drawEllipse (body.reduced (0.6f), 1.1f);
        g.setColour (Colours::black.withAlpha (0.6f));
        g.drawEllipse (body.expanded (0.4f), 1.0f);
    }

    void gloss (Graphics& g, Point<float> c, float br, float alpha)
    {
        auto spec = Rectangle<float> (br * 0.9f, br * 0.42f).withCentre ({ c.x - br * 0.15f, c.y - br * 0.52f });
        g.setGradientFill (ColourGradient (Colours::white.withAlpha (alpha), spec.getCentreX(), spec.getY(),
                                           Colours::white.withAlpha (0.0f), spec.getCentreX(), spec.getBottom(), false));
        g.fillEllipse (spec);
    }

    void scaleTicks (Graphics& g, const KnobGeo& k, float r0, float len, int n, Colour c)
    {
        for (int i = 0; i <= n; ++i)
        {
            const float a = k.start + (float) i / (float) n * (k.end - k.start);
            const bool major = (i % (n / 2 > 0 ? n / 2 : 1)) == 0;
            g.setColour (c.withAlpha (major ? 0.8f : 0.45f));
            g.drawLine ({ k.c.getPointOnCircumference (r0, a), k.c.getPointOnCircumference (r0 - len * (major ? 1.5f : 1.0f), a) }, major ? 1.5f : 1.0f);
        }
    }

    float bodyRadiusAfterArc (const KnobGeo& k, float arcW, float gap) { return k.r - arcW * 2.0f - gap; }

    //==========================================================================
    // VoxPilot: cockpit instrument – metal bezel with a printed scale, black face, orange needle
    void drawInstrumentKnob (Graphics& g, const KnobGeo& k, bool enabled)
    {
        const auto& t = theme();
        const float arcW = jmax (2.0f, k.size * 0.026f);
        valueArc (g, k, k.r - arcW, arcW, Colours::black.withAlpha (0.4f), true);
        const float br = bodyRadiusAfterArc (k, arcW, 4.0f);
        if (br < 4.0f) return;
        auto body = Rectangle<float> (br * 2.0f, br * 2.0f).withCentre (k.c);
        bodyShadow (g, body, 0.6f, br * 0.1f);
        // bezel
        litDisc (g, body, Colour (0xffb8c2cf), Colour (0xff3a4250), 0.6f);
        auto face = body.reduced (br * 0.16f);
        g.setGradientFill (ColourGradient (Colour (0xff0a1018), k.c.x, face.getY(), Colour (0xff1a2433), k.c.x, face.getBottom(), false));
        g.fillEllipse (face);
        scaleTicks (g, k, br * 0.80f, br * 0.10f, 10, t.accent2);
        // needle
        const auto tip = k.c.getPointOnCircumference (br * 0.74f, k.angle);
        const auto tail = k.c.getPointOnCircumference (br * 0.20f, k.angle + MathConstants<float>::pi);
        g.setColour (Colours::black.withAlpha (0.5f));
        g.drawLine ({ tail.translated (0.0f, 2.0f), tip.translated (0.0f, 2.0f) }, jmax (2.0f, br * 0.08f));
        g.setColour (enabled ? k.fill : t.textDim);
        g.drawLine ({ tail, tip }, jmax (2.0f, br * 0.08f));
        litDisc (g, Rectangle<float> (br * 0.26f, br * 0.26f).withCentre (k.c), Colour (0xffd0d6de), Colour (0xff3a4250), 0.5f);
        gloss (g, k.c, br * 0.85f, 0.16f);
    }

    // PrismEQ: clear glass dome; the value ring runs through the spectrum
    void drawGlassKnob (Graphics& g, const KnobGeo& k, bool enabled)
    {
        const float arcW = jmax (2.5f, k.size * 0.03f), rr = k.r - arcW;
        Path tr;
        tr.addCentredArc (k.c.x, k.c.y, rr, rr, 0.0f, k.start, k.end, true);
        g.setColour (Colours::black.withAlpha (0.45f));
        g.strokePath (tr, PathStrokeType (arcW + 2.0f, PathStrokeType::curved, PathStrokeType::rounded));
        const int seg = 40;
        const float a0 = k.start + k.zeroPos * (k.end - k.start);
        for (int i = 0; i < seg && enabled; ++i)
        {
            const float u0 = (float) i / (float) seg, u1 = (float) (i + 1) / (float) seg;
            const float lo = jmin (k.zeroPos, k.pos), hi = jmax (k.zeroPos, k.pos);
            if (u1 < lo || u0 > hi) continue;
            const float s0 = k.start + jmax (u0, lo) * (k.end - k.start), s1 = k.start + jmin (u1, hi) * (k.end - k.start);
            Path p;
            p.addCentredArc (k.c.x, k.c.y, rr, rr, 0.0f, s0, s1, true);
            const auto c = Colour::fromHSV (0.83f * (1.0f - u0), 0.8f, 1.0f, 1.0f);
            g.setColour (c.withAlpha (0.25f));
            g.strokePath (p, PathStrokeType (arcW + 5.0f));
            g.setColour (c);
            g.strokePath (p, PathStrokeType (arcW));
        }
        ignoreUnused (a0);
        const float br = bodyRadiusAfterArc (k, arcW, 5.0f);
        if (br < 4.0f) return;
        auto body = Rectangle<float> (br * 2.0f, br * 2.0f).withCentre (k.c);
        bodyShadow (g, body, 0.6f, br * 0.12f);
        ColourGradient glass (Colour (0xff3a3a4a), k.c.x - br * 0.3f, k.c.y - br * 0.5f, Colour (0xff06060a), k.c.x + br * 0.6f, k.c.y + br * 0.8f, true);
        g.setGradientFill (glass);
        g.fillEllipse (body);
        // refraction: a bright crescent at the bottom edge
        Path cres;
        cres.addCentredArc (k.c.x, k.c.y, br * 0.88f, br * 0.88f, 0.0f, MathConstants<float>::pi * 0.6f, MathConstants<float>::pi * 1.4f, true);
        g.setColour (Colours::white.withAlpha (0.18f));
        g.strokePath (cres, PathStrokeType (br * 0.12f, PathStrokeType::curved, PathStrokeType::rounded));
        g.setColour (Colours::white.withAlpha (0.5f));
        g.drawEllipse (body.reduced (0.5f), 1.0f);
        gloss (g, k.c, br, 0.5f);
        const auto p = k.c.getPointOnCircumference (br * 0.66f, k.angle);
        g.setColour (Colours::white.withAlpha (enabled ? 0.95f : 0.4f));
        g.fillEllipse (Rectangle<float> (br * 0.18f, br * 0.18f).withCentre (p));
    }

    // Ember / Stressulf: knurled metal skirt, brushed cap
    void drawKnurledKnob (Graphics& g, const KnobGeo& k, bool enabled)
    {
        const auto& t = theme();
        const float arcW = jmax (2.0f, k.size * 0.03f);
        valueArc (g, k, k.r - arcW, arcW, Colours::black.withAlpha (0.45f), true);
        const float br = bodyRadiusAfterArc (k, arcW, 5.0f);
        if (br < 4.0f) return;
        auto body = Rectangle<float> (br * 2.0f, br * 2.0f).withCentre (k.c);
        // ember glow under the knob grows with the value
        if (t.motif == Motif::Sparks && enabled)
        {
            g.setGradientFill (ColourGradient (k.fill.withAlpha (0.15f + 0.45f * k.pos), k.c.x, k.c.y,
                                               k.fill.withAlpha (0.0f), k.c.x + br * 1.5f, k.c.y, true));
            g.fillEllipse (body.expanded (br * 0.5f));
        }
        bodyShadow (g, body, 0.7f, br * 0.12f);
        litDisc (g, body, Colour (0xff8a8a8a), Colour (0xff1c1c1c), 0.4f);
        const int n = 48;
        for (int i = 0; i < n; ++i)
        {
            const float a = (float) i * MathConstants<float>::twoPi / (float) n + k.angle;
            const float light = 0.5f + 0.5f * std::cos (a + 0.8f);
            g.setColour ((i % 2 ? Colours::black : Colours::white).withAlpha (i % 2 ? 0.45f : 0.10f + 0.25f * light));
            g.drawLine ({ k.c.getPointOnCircumference (br * 0.80f, a), k.c.getPointOnCircumference (br * 0.98f, a) }, 1.2f);
        }
        auto cap = body.reduced (br * 0.24f);
        g.setGradientFill (ColourGradient (Colour (0xffc9c9c9), cap.getX(), cap.getY(), Colour (0xff3a3a3a), cap.getRight(), cap.getBottom(), false));
        g.fillEllipse (cap);
        for (int i = 1; i < 6; ++i)
        {
            g.setColour (Colours::white.withAlpha (0.05f));
            g.drawEllipse (cap.reduced (cap.getWidth() * 0.08f * (float) i), 0.8f);
        }
        g.setColour (Colours::black.withAlpha (0.6f));
        g.drawEllipse (cap, 1.0f);
        g.setColour (enabled ? k.fill : t.textDim);
        g.drawLine ({ k.c.getPointOnCircumference (br * 0.15f, k.angle), k.c.getPointOnCircumference (br * 0.74f, k.angle) }, jmax (2.0f, br * 0.09f));
        gloss (g, k.c, br * 0.76f, 0.22f);
    }

    // Foss: smooth river stone with an engraved groove
    void drawStoneKnob (Graphics& g, const KnobGeo& k, bool enabled)
    {
        const auto& t = theme();
        const float arcW = jmax (2.0f, k.size * 0.03f);
        valueArc (g, k, k.r - arcW, arcW, Colours::black.withAlpha (0.4f), true);
        const float br = bodyRadiusAfterArc (k, arcW, 5.0f);
        if (br < 4.0f) return;
        auto body = Rectangle<float> (br * 2.1f, br * 1.95f).withCentre (k.c);
        bodyShadow (g, body, 0.6f, br * 0.14f);
        ColourGradient stone (Colour (0xff6f8a96), k.c.x - br * 0.35f, k.c.y - br * 0.5f, Colour (0xff15232b), k.c.x + br * 0.7f, k.c.y + br * 0.9f, true);
        stone.addColour (0.5, Colour (0xff35505d));
        g.setGradientFill (stone);
        g.fillEllipse (body);
        Random rng (3);
        for (int i = 0; i < 30; ++i)
        {
            const auto p = k.c.getPointOnCircumference (br * 0.85f * std::sqrt (rng.nextFloat()), rng.nextFloat() * 6.283f);
            g.setColour ((rng.nextBool() ? Colours::white : Colours::black).withAlpha (0.08f));
            g.fillEllipse (Rectangle<float> (1.5f, 1.5f).withCentre (p));
        }
        g.setColour (Colours::black.withAlpha (0.5f));
        g.drawEllipse (body, 1.0f);
        gloss (g, k.c, br, 0.28f);
        const auto p1 = k.c.getPointOnCircumference (br * 0.25f, k.angle), p2 = k.c.getPointOnCircumference (br * 0.78f, k.angle);
        g.setColour (Colours::black.withAlpha (0.6f));
        g.drawLine ({ p1, p2 }, jmax (2.5f, br * 0.10f));
        g.setColour (enabled ? t.accent2 : t.textDim);
        g.drawLine ({ p1.translated (0.0f, 1.0f), p2.translated (0.0f, 1.0f) }, jmax (1.2f, br * 0.04f));
    }

    // VoxHeat: 60s console knob – grey skirt with printed scale, black cap, red pointer
    void drawConsoleKnob (Graphics& g, const KnobGeo& k, bool enabled)
    {
        const auto& t = theme();
        const float tick = jmax (3.0f, k.size * 0.045f);
        scaleTicks (g, k, k.r - 1.0f, tick, 10, t.accent2);
        const float arcR = k.r - tick * 1.5f - 4.0f, arcW = jmax (2.0f, k.size * 0.024f);
        valueArc (g, k, arcR, arcW, Colours::black.withAlpha (0.35f), false);
        const float br = arcR - arcW - 4.0f;
        if (br < 4.0f) return;
        auto body = Rectangle<float> (br * 2.0f, br * 2.0f).withCentre (k.c);
        bodyShadow (g, body, 0.65f, br * 0.12f);
        litDisc (g, body, Colour (0xff7c8781), Colour (0xff272c29), 0.45f);
        auto cap = body.reduced (br * 0.28f);
        litDisc (g, cap, Colour (0xff3a3d3b), Colour (0xff0b0c0c), 0.35f);
        // red pointer skirt wedge
        Path wedge;
        wedge.startNewSubPath (k.c.getPointOnCircumference (br * 0.98f, k.angle));
        wedge.lineTo (k.c.getPointOnCircumference (br * 0.62f, k.angle - 0.22f));
        wedge.lineTo (k.c.getPointOnCircumference (br * 0.62f, k.angle + 0.22f));
        wedge.closeSubPath();
        g.setColour (enabled ? k.fill : t.textDim);
        g.fillPath (wedge);
        g.setColour (Colours::white.withAlpha (0.8f));
        g.drawLine ({ k.c.getPointOnCircumference (br * 0.15f, k.angle), k.c.getPointOnCircumference (br * 0.62f, k.angle) }, jmax (1.5f, br * 0.06f));
        gloss (g, k.c, br * 0.72f, 0.2f);
    }

    // Domina: machined aluminium with a gold notch
    void drawMachinedKnob (Graphics& g, const KnobGeo& k, bool enabled)
    {
        const auto& t = theme();
        const float arcW = jmax (1.6f, k.size * 0.02f);
        valueArc (g, k, k.r - arcW, arcW, Colours::black.withAlpha (0.45f), true);
        scaleTicks (g, k, k.r - arcW * 3.0f, jmax (2.0f, k.size * 0.025f), 20, t.textDim);
        const float br = k.r - arcW * 3.0f - jmax (2.0f, k.size * 0.025f) * 1.5f - 4.0f;
        if (br < 4.0f) return;
        auto body = Rectangle<float> (br * 2.0f, br * 2.0f).withCentre (k.c);
        bodyShadow (g, body, 0.7f, br * 0.12f);
        litDisc (g, body, Colour (0xffd6d6d2), Colour (0xff4a4a46), 0.7f);
        auto top = body.reduced (br * 0.08f);
        // concentric machining: alternating light rings, brighter on the lit side
        for (int i = 0; i < 18; ++i)
        {
            const float rr = top.getWidth() * 0.5f * (1.0f - (float) i / 18.0f);
            g.setGradientFill (ColourGradient (Colour (0xffeeeeea).withAlpha (0.55f), k.c.x - rr, k.c.y - rr,
                                               Colour (0xff6a6a66).withAlpha (0.55f), k.c.x + rr, k.c.y + rr, false));
            g.drawEllipse (Rectangle<float> (rr * 2.0f, rr * 2.0f).withCentre (k.c), 0.8f);
        }
        g.setColour (Colours::black.withAlpha (0.35f));
        g.drawEllipse (top, 1.0f);
        Path notch;
        notch.addRoundedRectangle (-br * 0.045f, -br * 0.88f, br * 0.09f, br * 0.36f, br * 0.04f);
        const auto rot = AffineTransform::rotation (k.angle).translated (k.c);
        g.setColour (Colours::black.withAlpha (0.5f));
        g.fillPath (notch, rot.translated (0.0f, 1.0f));
        g.setColour (enabled ? t.accent : t.textDim);
        g.fillPath (notch, rot);
    }

    // Dovregubben: walnut with a brass ring and brass pointer
    void drawWoodKnob (Graphics& g, const KnobGeo& k, bool enabled)
    {
        const auto& t = theme();
        const float arcW = jmax (2.0f, k.size * 0.03f);
        valueArc (g, k, k.r - arcW, arcW, Colours::black.withAlpha (0.45f), true);
        const float br = bodyRadiusAfterArc (k, arcW, 5.0f);
        if (br < 4.0f) return;
        auto body = Rectangle<float> (br * 2.0f, br * 2.0f).withCentre (k.c);
        bodyShadow (g, body, 0.7f, br * 0.12f);
        litDisc (g, body, Colour (0xffe2c47a), Colour (0xff5a4419), 0.7f); // brass ring
        auto wood = body.reduced (br * 0.12f);
        g.setGradientFill (ColourGradient (Colour (0xff6b4a2c), wood.getX(), wood.getY(), Colour (0xff24170c), wood.getRight(), wood.getBottom(), false));
        g.fillEllipse (wood);
        {
            Graphics::ScopedSaveState ss (g);
            Path clip; clip.addEllipse (wood);
            g.reduceClipRegion (clip);
            const auto rot = AffineTransform::rotation (k.angle, k.c.x, k.c.y);
            for (int i = -6; i <= 6; ++i)
            {
                Path grain;
                const float y = k.c.y + (float) i * br * 0.14f;
                grain.startNewSubPath (k.c.x - br, y);
                grain.quadraticTo (k.c.x, y + br * 0.12f * std::sin ((float) i), k.c.x + br, y);
                g.setColour (Colours::black.withAlpha (0.22f));
                g.strokePath (grain, PathStrokeType (1.0f), rot);
            }
        }
        g.setGradientFill (ColourGradient (Colours::white.withAlpha (0.25f), 0.0f, wood.getY(), Colours::white.withAlpha (0.0f), 0.0f, wood.getCentreY(), false));
        g.drawEllipse (wood.reduced (0.5f), 1.0f);
        const auto p1 = k.c.getPointOnCircumference (br * 0.2f, k.angle), p2 = k.c.getPointOnCircumference (br * 0.84f, k.angle);
        g.setColour (Colours::black.withAlpha (0.5f));
        g.drawLine ({ p1.translated (0.0f, 1.5f), p2.translated (0.0f, 1.5f) }, jmax (2.5f, br * 0.1f));
        g.setColour (enabled ? t.accent2 : t.textDim);
        g.drawLine ({ p1, p2 }, jmax (2.5f, br * 0.1f));
        gloss (g, k.c, br * 0.88f, 0.15f);
    }

    // Renske: precise matte instrument knob
    void drawPreciseKnob (Graphics& g, const KnobGeo& k, bool enabled)
    {
        const auto& t = theme();
        const float arcW = jmax (2.0f, k.size * 0.026f);
        valueArc (g, k, k.r - arcW, arcW, Colours::black.withAlpha (0.4f), true);
        const float br = bodyRadiusAfterArc (k, arcW, 6.0f);
        if (br < 4.0f) return;
        auto body = Rectangle<float> (br * 2.0f, br * 2.0f).withCentre (k.c);
        bodyShadow (g, body, 0.55f, br * 0.1f);
        litDisc (g, body, t.panel.brighter (0.9f), t.panel.darker (0.3f), 0.5f);
        auto top = body.reduced (br * 0.1f);
        g.setGradientFill (ColourGradient (t.panel.brighter (0.5f), top.getX(), top.getY(), t.panel.darker (0.1f), top.getRight(), top.getBottom(), false));
        g.fillEllipse (top);
        const auto p1 = k.c.getPointOnCircumference (br * 0.45f, k.angle), p2 = k.c.getPointOnCircumference (br * 0.82f, k.angle);
        g.setColour (enabled ? k.fill : t.textDim);
        g.drawLine ({ p1, p2 }, jmax (2.5f, br * 0.09f));
        g.setColour (Colours::white.withAlpha (0.12f));
        g.fillEllipse (Rectangle<float> (br * 0.18f, br * 0.18f).withCentre (k.c));
    }

    // Delta: slim ring with a small raised puck
    void drawSlimKnob (Graphics& g, const KnobGeo& k, bool enabled)
    {
        const auto& t = theme();
        const float arcW = jmax (2.0f, k.size * 0.024f);
        valueArc (g, k, k.r - arcW * 1.5f, arcW, Colours::black.withAlpha (0.45f), true);
        const float br = (k.r - arcW * 3.0f) * 0.68f;
        if (br < 4.0f) return;
        auto body = Rectangle<float> (br * 2.0f, br * 2.0f).withCentre (k.c);
        bodyShadow (g, body, 0.6f, br * 0.14f);
        litDisc (g, body, t.panel.brighter (0.8f), t.bg.darker (0.3f), 0.45f);
        gloss (g, k.c, br, 0.2f);
        // the pointer sits on the ring, like a bead
        const auto p = k.c.getPointOnCircumference (k.r - arcW * 1.5f, k.angle);
        g.setColour (Colours::black.withAlpha (0.5f));
        g.fillEllipse (Rectangle<float> (arcW * 3.4f, arcW * 3.4f).withCentre (p.translated (0.0f, 1.0f)));
        g.setColour (enabled ? t.accent2 : t.textDim);
        g.fillEllipse (Rectangle<float> (arcW * 3.0f, arcW * 3.0f).withCentre (p));
        const auto q = k.c.getPointOnCircumference (br * 0.6f, k.angle);
        g.setColour (enabled ? k.fill : t.textDim);
        g.fillEllipse (Rectangle<float> (br * 0.2f, br * 0.2f).withCentre (q));
    }
}

LookAndFeel::LookAndFeel()
{
    using namespace colours;
    setColour (ResizableWindow::backgroundColourId, bg);
    setColour (Label::textColourId, text);
    setColour (Slider::textBoxTextColourId, text);
    setColour (Slider::textBoxBackgroundColourId, well);
    setColour (Slider::textBoxOutlineColourId, panelEdge);
    setColour (Slider::textBoxHighlightColourId, accent.withAlpha (0.4f));
    setColour (Slider::rotarySliderFillColourId, accent);
    setColour (TextButton::buttonColourId, well);
    setColour (TextButton::buttonOnColourId, accent);
    setColour (TextButton::textColourOffId, textDim);
    setColour (TextButton::textColourOnId, bg);
    setColour (TextEditor::backgroundColourId, well);
    setColour (TextEditor::textColourId, text);
    setColour (TextEditor::highlightColourId, accent.withAlpha (0.4f));
    setColour (TextEditor::outlineColourId, panelEdge);
    setColour (TextEditor::focusedOutlineColourId, accent);
    setColour (CaretComponent::caretColourId, accent);
    setColour (ComboBox::backgroundColourId, well);
    setColour (ComboBox::textColourId, text);
    setColour (ComboBox::outlineColourId, panelEdge);
    setColour (ComboBox::arrowColourId, textDim);
    setColour (PopupMenu::backgroundColourId, panel);
    setColour (PopupMenu::textColourId, text);
    setColour (PopupMenu::highlightedBackgroundColourId, accent.withAlpha (0.25f));
    setColour (PopupMenu::highlightedTextColourId, text);
    setColour (PopupMenu::headerTextColourId, textDim);
    setColour (TooltipWindow::backgroundColourId, panel);
    setColour (TooltipWindow::textColourId, text);
    setColour (TooltipWindow::outlineColourId, panelEdge);
    setColour (AlertWindow::backgroundColourId, panel);
    setColour (AlertWindow::textColourId, text);
    setColour (AlertWindow::outlineColourId, panelEdge);
}

void LookAndFeel::drawRotarySlider (Graphics& g, int x, int y, int w, int h, float pos,
                                    float startAngle, float endAngle, Slider& s)
{
    const auto area   = Rectangle<float> ((float) x, (float) y, (float) w, (float) h).reduced (4.0f);
    const float size  = jmin (area.getWidth(), area.getHeight());

    if (theme().knob != KnobStyle::Classic)
    {
        KnobGeo k;
        k.c = area.getCentre(); k.size = size; k.r = size * 0.5f; k.start = startAngle; k.end = endAngle; k.pos = pos;
        k.angle = startAngle + pos * (endAngle - startAngle);
        k.fill = s.findColour (Slider::rotarySliderFillColourId);
        k.bipolar = (bool) s.getProperties().getWithDefault ("bipolar", false) && s.getMinimum() < 0.0 && s.getMaximum() > 0.0;
        k.zeroPos = k.bipolar ? (float) s.valueToProportionOfLength (0.0) : 0.0f;
        switch (theme().knob)
        {
            case KnobStyle::Halo:     drawHaloKnob (g, k, s.isEnabled()); break;
            case KnobStyle::Bakelite: drawBakeliteKnob (g, k, s.isEnabled()); break;
            case KnobStyle::Led:      drawLedKnob (g, k, s.isEnabled()); break;
            case KnobStyle::Instrument: drawInstrumentKnob (g, k, s.isEnabled()); break;
            case KnobStyle::Glass:    drawGlassKnob (g, k, s.isEnabled()); break;
            case KnobStyle::Knurled:  drawKnurledKnob (g, k, s.isEnabled()); break;
            case KnobStyle::Stone:    drawStoneKnob (g, k, s.isEnabled()); break;
            case KnobStyle::Console:  drawConsoleKnob (g, k, s.isEnabled()); break;
            case KnobStyle::Machined: drawMachinedKnob (g, k, s.isEnabled()); break;
            case KnobStyle::Wood:     drawWoodKnob (g, k, s.isEnabled()); break;
            case KnobStyle::Precise:  drawPreciseKnob (g, k, s.isEnabled()); break;
            case KnobStyle::Slim:     drawSlimKnob (g, k, s.isEnabled()); break;
            case KnobStyle::Classic:  break;
        }
        return;
    }

    const auto centre = area.getCentre();
    const float r     = size * 0.5f;
    const float angle = startAngle + pos * (endAngle - startAngle);
    const auto fill   = s.findColour (Slider::rotarySliderFillColourId);
    const float arcW  = jmax (2.5f, size * 0.045f);

    // Knobs with the "bipolar" property draw their value arc from zero.
    const bool bipolar = (bool) s.getProperties().getWithDefault ("bipolar", false)
                         && s.getMinimum() < 0.0 && s.getMaximum() > 0.0;
    const float zeroPos = bipolar ? (float) s.valueToProportionOfLength (0.0) : 0.0f;
    const float zeroAngle = startAngle + zeroPos * (endAngle - startAngle);

    Path track;
    track.addCentredArc (centre.x, centre.y, r - arcW, r - arcW, 0.0f, startAngle, endAngle, true);
    g.setColour (colours::well);
    g.strokePath (track, PathStrokeType (arcW + 2.0f, PathStrokeType::curved, PathStrokeType::rounded));

    if (std::abs (pos - zeroPos) > 0.001f && s.isEnabled())
    {
        Path value;
        value.addCentredArc (centre.x, centre.y, r - arcW, r - arcW, 0.0f,
                             jmin (zeroAngle, angle), jmax (zeroAngle, angle), true);
        g.setColour (fill.withAlpha (0.25f));
        g.strokePath (value, PathStrokeType (arcW + 5.0f, PathStrokeType::curved, PathStrokeType::rounded));
        g.setColour (fill);
        g.strokePath (value, PathStrokeType (arcW, PathStrokeType::curved, PathStrokeType::rounded));
    }

    const float br = r - arcW * 2.0f - 5.0f;
    if (br < 2.0f)
        return;
    auto body = Rectangle<float> (br * 2.0f, br * 2.0f).withCentre (centre);
    g.setColour (Colours::black.withAlpha (0.5f));
    g.fillEllipse (body.translated (0.0f, 3.0f).expanded (1.0f));
    g.setGradientFill (ColourGradient (Colour (0xff2c313b), body.getX(), body.getY(),
                                       Colour (0xff14171c), body.getRight(), body.getBottom(), false));
    g.fillEllipse (body);
    g.setColour (Colour (0xff3a404b));
    g.drawEllipse (body.reduced (0.5f), 1.0f);

    const auto p1 = centre.getPointOnCircumference (br * 0.30f, angle);
    const auto p2 = centre.getPointOnCircumference (br * 0.82f, angle);
    g.setColour (s.isEnabled() ? colours::text : colours::textDim);
    g.drawLine ({ p1, p2 }, jmax (2.0f, size * 0.035f));
}

void LookAndFeel::drawLinearSlider (Graphics& g, int x, int y, int w, int h, float pos, float minPos, float maxPos,
                                    Slider::SliderStyle style, Slider& s)
{
    const bool simple = style == Slider::LinearHorizontal || style == Slider::LinearVertical;
    if (! theme().depth || ! simple)
    {
        LookAndFeel_V4::drawLinearSlider (g, x, y, w, h, pos, minPos, maxPos, style, s);
        return;
    }

    const auto& t = theme();
    const bool horiz = style == Slider::LinearHorizontal;
    const auto bounds = Rectangle<float> ((float) x, (float) y, (float) w, (float) h);
    const float thick = 6.0f;
    auto groove = horiz ? Rectangle<float> (bounds.getX(), bounds.getCentreY() - thick * 0.5f, bounds.getWidth(), thick)
                        : Rectangle<float> (bounds.getCentreX() - thick * 0.5f, bounds.getY(), thick, bounds.getHeight());
    drawWell (g, groove, thick * 0.5f);

    // lit part of the groove
    const auto fillCol = s.findColour (Slider::trackColourId);
    auto lit = horiz ? groove.withRight (pos) : groove.withTop (pos);
    if (lit.getWidth() > 0.0f && lit.getHeight() > 0.0f && s.isEnabled())
    {
        g.setColour (fillCol.withAlpha (0.25f));
        g.fillRoundedRectangle (lit.expanded (2.0f), thick);
        g.setGradientFill (horiz ? ColourGradient (fillCol.brighter (0.4f), 0.0f, lit.getY(), fillCol.darker (0.3f), 0.0f, lit.getBottom(), false)
                                 : ColourGradient (fillCol.brighter (0.4f), lit.getX(), 0.0f, fillCol.darker (0.3f), lit.getRight(), 0.0f, false));
        g.fillRoundedRectangle (lit.reduced (1.0f), thick * 0.5f);
    }

    // fader cap
    const float cw = horiz ? 12.0f : 22.0f, ch = horiz ? 22.0f : 12.0f;
    auto cap = Rectangle<float> (cw, ch).withCentre (horiz ? Point<float> (pos, bounds.getCentreY()) : Point<float> (bounds.getCentreX(), pos));
    for (int i = 1; i <= 3; ++i)
    {
        g.setColour (Colours::black.withAlpha (0.18f));
        g.fillRoundedRectangle (cap.expanded ((float) i).translated (0.0f, 1.5f + (float) i), 4.0f);
    }
    g.setGradientFill (ColourGradient (t.panel.brighter (0.9f), 0.0f, cap.getY(), t.panel.darker (0.2f), 0.0f, cap.getBottom(), false));
    g.fillRoundedRectangle (cap, 3.0f);
    g.setColour (Colours::black.withAlpha (0.6f));
    g.drawRoundedRectangle (cap, 3.0f, 1.0f);
    g.setColour (Colours::white.withAlpha (0.35f));
    g.drawHorizontalLine (roundToInt (cap.getY() + 1.0f), cap.getX() + 2.0f, cap.getRight() - 2.0f);
    // centre line in the slider's colour
    g.setColour (s.isEnabled() ? fillCol.brighter (0.3f) : t.textDim);
    if (horiz) g.fillRect (Rectangle<float> (2.0f, ch - 8.0f).withCentre (cap.getCentre()));
    else       g.fillRect (Rectangle<float> (cw - 8.0f, 2.0f).withCentre (cap.getCentre()));
}

void LookAndFeel::drawButtonBackground (Graphics& g, Button& b, const Colour&, bool over, bool down)
{
    auto r = b.getLocalBounds().toFloat().reduced (1.0f);
    const bool on = b.getToggleState();
    const auto onCol = b.findColour (TextButton::buttonOnColourId);

    if (theme().depth)
    {
        // keycap: shadow, lit top, darker bottom; pressed sinks in; "on" glows
        const auto& t = theme();
        r = r.reduced (0.0f, 1.0f);
        if (! down)
        {
            g.setColour (Colours::black.withAlpha (0.55f));
            g.fillRoundedRectangle (r.translated (0.0f, 2.0f), 5.0f);
        }
        else
            r = r.translated (0.0f, 1.0f);
        if (on)
        {
            g.setColour (onCol.withAlpha (0.28f));
            g.fillRoundedRectangle (r.expanded (2.5f), 7.0f);
            g.setGradientFill (ColourGradient (onCol.brighter (0.35f), 0.0f, r.getY(), onCol.darker (0.35f), 0.0f, r.getBottom(), false));
        }
        else
        {
            const auto base = t.panel.brighter (over ? 0.30f : 0.18f);
            g.setGradientFill (down ? ColourGradient (base.darker (0.5f), 0.0f, r.getY(), base.darker (0.1f), 0.0f, r.getBottom(), false)
                                    : ColourGradient (base, 0.0f, r.getY(), t.panel.darker (0.35f), 0.0f, r.getBottom(), false));
        }
        g.fillRoundedRectangle (r, 5.0f);
        g.setGradientFill (ColourGradient (Colours::white.withAlpha (on ? 0.45f : 0.20f), 0.0f, r.getY(),
                                           Colours::white.withAlpha (0.0f), 0.0f, r.getY() + r.getHeight() * 0.5f, false));
        g.drawRoundedRectangle (r.reduced (1.0f), 4.0f, 1.0f);
        g.setColour (Colours::black.withAlpha (0.6f));
        g.drawRoundedRectangle (r, 5.0f, 1.0f);
        return;
    }

    if (on)
    {
        g.setColour (onCol.withAlpha (0.25f));
        g.fillRoundedRectangle (r.expanded (1.0f), 5.0f);
        g.setGradientFill (ColourGradient (onCol.brighter (0.15f), r.getX(), r.getY(),
                                           onCol.darker (0.25f), r.getX(), r.getBottom(), false));
    }
    else
    {
        g.setColour (colours::well.brighter (over ? 0.12f : 0.0f).darker (down ? 0.2f : 0.0f));
    }
    g.fillRoundedRectangle (r, 4.0f);
    g.setColour (on ? onCol.brighter (0.3f) : colours::panelEdge);
    g.drawRoundedRectangle (r.reduced (0.5f), 4.0f, 1.0f);
}

Font LookAndFeel::getTextButtonFont (TextButton&, int h) { return uiFont (jmin (12.0f, (float) h * 0.5f), true); }
Font LookAndFeel::getLabelFont (Label& l)                 { return l.getFont(); }
Font LookAndFeel::getComboBoxFont (ComboBox&)             { return uiFont (12.0f, true); }
Font LookAndFeel::getPopupMenuFont()                      { return uiFont (13.0f); }

Label* LookAndFeel::createSliderTextBox (Slider& s)
{
    auto* l = LookAndFeel_V4::createSliderTextBox (s);
    l->setFont (uiFont (12.0f, true));
    l->setColour (Label::outlineColourId, colours::panelEdge);
    l->setColour (Label::backgroundColourId, colours::well);
    l->setColour (Label::textColourId, colours::text);
    l->setWantsKeyboardFocus (false); // otherwise it opens its editor when the window gets focus
    return l;
}

void LookAndFeel::drawComboBox (Graphics& g, int w, int h, bool, int, int, int, int, ComboBox& box)
{
    auto r = Rectangle<float> (0.0f, 0.0f, (float) w, (float) h).reduced (0.5f);
    if (theme().depth)
        drawWell (g, r.reduced (1.0f), 4.0f);
    else
    {
        g.setColour (box.findColour (ComboBox::backgroundColourId).brighter (box.isMouseOver (true) ? 0.08f : 0.0f));
        g.fillRoundedRectangle (r, 4.0f);
        g.setColour (box.findColour (ComboBox::outlineColourId));
        g.drawRoundedRectangle (r, 4.0f, 1.0f);
    }

    Path arrow;
    const float ax = (float) w - 12.0f, ay = (float) h * 0.5f;
    arrow.addTriangle (ax - 4.0f, ay - 2.0f, ax + 4.0f, ay - 2.0f, ax, ay + 3.0f);
    g.setColour (box.findColour (ComboBox::arrowColourId).withAlpha (box.isEnabled() ? 1.0f : 0.4f));
    g.fillPath (arrow);
}

void LookAndFeel::positionComboBoxText (ComboBox& box, Label& label)
{
    label.setBounds (4, 1, box.getWidth() - 22, box.getHeight() - 2);
    label.setFont (getComboBoxFont (box));
}
}
