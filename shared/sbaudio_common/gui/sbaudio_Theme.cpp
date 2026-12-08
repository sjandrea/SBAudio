namespace sbaudio
{
using namespace juce;

namespace
{
    Theme& current()
    {
        static Theme t;
        return t;
    }

    //==========================================================================
    // Motifs. Drawn once into a cached image (they are fairly heavy), in the editor's design coordinates.

    void drawArches (Graphics& g, Rectangle<float> a, const Theme& t)
    {
        const float w = a.getWidth(), h = a.getHeight();
        const Point<float> vp (a.getCentreX(), a.getY() + h * 0.40f);

        // light at the end of the nave
        g.setGradientFill (ColourGradient (t.accent2.withAlpha (0.55f), vp.x, vp.y, t.accent.withAlpha (0.0f), vp.x + w * 0.55f, vp.y, true));
        g.fillRect (a);

        // floor: perspective lines towards the light
        for (int i = -9; i <= 9; ++i)
        {
            g.setColour (t.accent2.withAlpha (0.09f));
            g.drawLine (vp.x, vp.y + h * 0.05f, vp.x + (float) i * w * 0.12f, a.getBottom(), 1.0f);
        }

        // receding pointed arches (gothic nave)
        for (int i = 7; i >= 0; --i)
        {
            const float s = std::pow (0.70f, (float) i);
            const float aw = w * 0.96f * s, ah = h * 1.25f * s;
            const float x0 = vp.x - aw * 0.5f, x1 = vp.x + aw * 0.5f;
            const float bottom = vp.y + h * 0.62f * s, spring = bottom - ah * 0.50f, apex = bottom - ah;
            Path p;
            p.startNewSubPath (x0, bottom);
            p.lineTo (x0, spring);
            p.cubicTo (x0, spring - ah * 0.30f, vp.x - aw * 0.18f, apex + ah * 0.08f, vp.x, apex);
            p.cubicTo (vp.x + aw * 0.18f, apex + ah * 0.08f, x1, spring - ah * 0.30f, x1, spring);
            p.lineTo (x1, bottom);
            const float alpha = jmin (0.85f, 0.22f + 0.09f * (float) (7 - i));
            g.setColour (Colours::black.withAlpha (0.35f));
            g.strokePath (p, PathStrokeType (9.0f * s + 3.0f));
            g.setColour (t.accent.withAlpha (alpha * 0.35f));
            g.strokePath (p, PathStrokeType (7.0f * s + 2.0f));
            g.setColour (t.accent2.withAlpha (alpha));
            g.strokePath (p, PathStrokeType (3.0f * s + 1.0f));

            // columns
            for (float cx : { x0, x1 })
            {
                g.setGradientFill (ColourGradient (t.accent2.withAlpha (alpha * 0.8f), cx, spring,
                                                   t.accent2.withAlpha (0.0f), cx, bottom, false));
                g.fillRect (Rectangle<float> (cx - 5.0f * s - 1.5f, spring, 10.0f * s + 3.0f, bottom - spring));
            }
        }

        // light rays from high windows
        for (int i = 0; i < 5; ++i)
        {
            const float x = a.getX() + w * (0.18f + 0.16f * (float) i);
            Path ray;
            ray.addTriangle (x, a.getY(), x + 26.0f, a.getY(), vp.x + ((float) i - 2.0f) * 30.0f, vp.y + h * 0.35f);
            g.setGradientFill (ColourGradient (t.accent2.withAlpha (0.16f), x, a.getY(), t.accent2.withAlpha (0.0f), vp.x, vp.y + h * 0.35f, false));
            g.fillPath (ray);
        }
    }

    void drawTube (Graphics& g, Rectangle<float> r, const Theme& t, float glow)
    {
        // warm glow around the tube
        const auto c = r.getCentre().translated (0.0f, r.getHeight() * 0.12f);
        g.setGradientFill (ColourGradient (t.accent.withAlpha (0.65f * glow), c.x, c.y,
                                           t.accent.withAlpha (0.0f), c.x + r.getWidth() * 1.7f, c.y, true));
        g.fillEllipse (Rectangle<float> (r.getWidth() * 3.4f, r.getHeight() * 1.4f).withCentre (c));

        auto glass = r.withTrimmedBottom (r.getHeight() * 0.13f);
        const float rad = glass.getWidth() * 0.5f;

        // internal plate structure
        auto plate = glass.reduced (glass.getWidth() * 0.24f, glass.getHeight() * 0.22f).translated (0.0f, glass.getHeight() * 0.06f);
        g.setGradientFill (ColourGradient (Colour (0xff4a4a48), plate.getX(), 0.0f, Colour (0xff1c1c1b), plate.getRight(), 0.0f, false));
        g.fillRect (plate);
        g.setColour (Colours::black.withAlpha (0.5f));
        g.drawRect (plate, 1.0f);

        // glowing filament
        auto fil = plate.reduced (plate.getWidth() * 0.36f, plate.getHeight() * 0.12f);
        g.setColour (t.accent.withAlpha (0.5f * glow));
        g.fillRoundedRectangle (fil.expanded (7.0f), 7.0f);
        g.setColour (t.accent.brighter (0.4f).withAlpha (0.95f * glow));
        g.fillRoundedRectangle (fil, 2.0f);
        g.setColour (Colours::white.withAlpha (0.6f * glow));
        g.fillRect (fil.reduced (fil.getWidth() * 0.35f, 2.0f));

        // glass envelope
        Path env;
        env.addRoundedRectangle (glass.getX(), glass.getY(), glass.getWidth(), glass.getHeight(), rad, rad, true, true, false, false);
        ColourGradient gl (Colours::white.withAlpha (0.32f), glass.getX(), 0.0f, Colours::white.withAlpha (0.24f), glass.getRight(), 0.0f, false);
        gl.addColour (0.18, Colours::white.withAlpha (0.04f));
        gl.addColour (0.75, Colours::white.withAlpha (0.02f));
        g.setGradientFill (gl);
        g.fillPath (env);
        g.setColour (Colours::white.withAlpha (0.40f));
        g.strokePath (env, PathStrokeType (1.6f));
        // reflection stripe
        g.setColour (Colours::white.withAlpha (0.18f));
        g.fillRoundedRectangle (glass.getX() + glass.getWidth() * 0.16f, glass.getY() + rad * 0.6f, glass.getWidth() * 0.08f, glass.getHeight() * 0.62f, 2.0f);

        // bakelite base with pins
        auto base = r.withTop (glass.getBottom()).expanded (glass.getWidth() * 0.06f, 0.0f);
        g.setGradientFill (ColourGradient (Colour (0xff3a2a1e), 0.0f, base.getY(), Colour (0xff0d0806), 0.0f, base.getBottom(), false));
        g.fillRoundedRectangle (base, 3.0f);
        g.setColour (Colours::white.withAlpha (0.10f));
        g.drawHorizontalLine (roundToInt (base.getY() + 1.0f), base.getX() + 2.0f, base.getRight() - 2.0f);
    }

    void drawTubes (Graphics& g, Rectangle<float> a, const Theme& t)
    {
        // walnut: warm gradient with fine grain
        Random rng (7);
        for (int i = 0; i < 90; ++i)
        {
            const float y = a.getY() + rng.nextFloat() * a.getHeight();
            const float amp = 2.0f + rng.nextFloat() * 6.0f, ph = rng.nextFloat() * 6.28f, fr = 0.004f + rng.nextFloat() * 0.01f;
            Path p;
            p.startNewSubPath (a.getX(), y);
            for (float x = a.getX(); x <= a.getRight(); x += 12.0f)
                p.lineTo (x, y + amp * std::sin (ph + x * fr));
            g.setColour ((rng.nextBool() ? t.accent2 : Colours::black).withAlpha (0.05f + rng.nextFloat() * 0.07f));
            g.strokePath (p, PathStrokeType (0.6f + rng.nextFloat() * 1.6f));
        }

        // a row of glowing tubes behind the panels
        const float tw = a.getWidth() * 0.075f, th = a.getHeight() * 0.50f;
        const float xs[] = { 0.10f, 0.30f, 0.50f, 0.70f, 0.90f };
        for (int i = 0; i < 5; ++i)
        {
            const float x = a.getX() + a.getWidth() * xs[i] - tw * 0.5f;
            drawTube (g, { x, a.getY() + a.getHeight() * 0.30f, tw, th }, t, i == 2 ? 1.0f : 0.8f);
        }
    }

    void drawAurora (Graphics& g, Rectangle<float> a, const Theme& t)
    {
        const float w = a.getWidth(), h = a.getHeight();
        g.setGradientFill (ColourGradient (Colour (0xff02050d), 0.0f, a.getY(), t.bg.brighter (0.15f), 0.0f, a.getBottom(), false));
        g.fillRect (a);

        Random rng (3);
        for (int i = 0; i < 220; ++i)
        {
            const float x = a.getX() + rng.nextFloat() * w, y = a.getY() + rng.nextFloat() * h * 0.75f;
            const float s = 0.5f + rng.nextFloat() * rng.nextFloat() * 1.8f;
            g.setColour (Colours::white.withAlpha (0.25f + rng.nextFloat() * 0.6f));
            g.fillEllipse (x, y, s, s);
        }

        // curtains: vertical rays along a wavy base line, bright at the bottom, fading upwards
        struct Curtain { Colour c; float base, amp, freq, phase, height, alpha; };
        const Curtain cs[] = { { t.accent2, 0.30f, 0.06f, 2.1f, 0.6f, 0.36f, 0.75f },
                               { t.accent,  0.44f, 0.08f, 1.5f, 2.0f, 0.45f, 0.95f },
                               { t.accent,  0.62f, 0.05f, 2.7f, 4.1f, 0.30f, 0.70f } };
        for (const auto& c : cs)
            for (float x = a.getX(); x < a.getRight(); x += 2.0f)
            {
                const float u = (x - a.getX()) / w;
                const float yb = a.getY() + h * (c.base + c.amp * std::sin (c.phase + u * c.freq * 6.283f)
                                                 + 0.015f * std::sin (u * 47.0f + c.phase));
                const float ht = h * c.height * (0.55f + 0.45f * std::sin (c.phase * 1.7f + u * 9.0f) * std::sin (u * 3.1f + 1.0f));
                const float flick = 0.6f + 0.4f * std::sin (u * 130.0f + c.phase);
                const float alpha = c.alpha * flick * std::sin (MathConstants<float>::pi * jlimit (0.0f, 1.0f, u * 1.15f));
                g.setGradientFill (ColourGradient (c.c.withAlpha (jmax (0.0f, alpha)), x, yb,
                                                   c.c.withAlpha (0.0f), x, yb - ht, false));
                g.fillRect (x, yb - ht, 2.0f, ht + 3.0f);
            }

        // mountains
        auto ridge = [&] (float base, float rough, uint32 seed, Colour col)
        {
            Random r2 ((int64) seed);
            Path p;
            p.startNewSubPath (a.getX(), a.getBottom());
            float y = a.getY() + h * base;
            for (float x = a.getX(); x <= a.getRight() + 20.0f; x += 20.0f)
            {
                y = jlimit (a.getY() + h * (base - 0.12f), a.getY() + h * (base + 0.08f), y + (r2.nextFloat() - 0.5f) * rough);
                p.lineTo (x, y);
            }
            p.lineTo (a.getRight(), a.getBottom());
            p.closeSubPath();
            g.setGradientFill (ColourGradient (col, 0.0f, a.getY() + h * (base - 0.1f), Colour (0xff010308), 0.0f, a.getBottom(), false));
            g.fillPath (p);
        };
        ridge (0.80f, 60.0f, 11, Colour (0xff0c1628));
        ridge (0.90f, 40.0f, 5, Colour (0xff070c18));
    }


    //==========================================================================
    void glowDot (Graphics& g, Point<float> p, float r, Colour c, float alpha)
    {
        g.setGradientFill (ColourGradient (c.withAlpha (alpha), p.x, p.y, c.withAlpha (0.0f), p.x + r * 3.0f, p.y, true));
        g.fillEllipse (Rectangle<float> (r * 6.0f, r * 6.0f).withCentre (p));
        g.setColour (c.brighter (0.5f).withAlpha (jmin (1.0f, alpha * 2.0f)));
        g.fillEllipse (Rectangle<float> (r * 2.0f, r * 2.0f).withCentre (p));
    }

    void drawRadar (Graphics& g, Rectangle<float> a, const Theme& t)
    {
        const float w = a.getWidth(), h = a.getHeight();
        // instrument grid
        for (float x = a.getX(); x < a.getRight(); x += 40.0f)
        {
            g.setColour (t.accent2.withAlpha (0.05f));
            g.drawVerticalLine (roundToInt (x), a.getY(), a.getBottom());
        }
        for (float y = a.getY(); y < a.getBottom(); y += 40.0f)
        {
            g.setColour (t.accent2.withAlpha (0.05f));
            g.drawHorizontalLine (roundToInt (y), a.getX(), a.getRight());
        }
        const Point<float> c (a.getX() + w * 0.68f, a.getY() + h * 0.55f);
        const float R = h * 0.62f;
        // sweep: a fading wedge behind the beam
        for (int i = 0; i < 40; ++i)
        {
            const float a0 = -0.9f - (float) i * 0.025f;
            Path wedge;
            wedge.startNewSubPath (c);
            wedge.addCentredArc (c.x, c.y, R, R, 0.0f, a0 - 0.03f, a0, false);
            wedge.closeSubPath();
            g.setColour (t.accent2.withAlpha (0.20f * (1.0f - (float) i / 40.0f)));
            g.fillPath (wedge);
        }
        g.setColour (t.accent2.withAlpha (0.65f));
        g.drawLine ({ c, c.getPointOnCircumference (R, -0.9f) }, 2.0f);
        for (int i = 1; i <= 5; ++i)
        {
            g.setColour (t.accent2.withAlpha (0.10f + 0.03f * (float) i));
            g.drawEllipse (Rectangle<float> (R * 2.0f * (float) i / 5.0f, R * 2.0f * (float) i / 5.0f).withCentre (c), 1.4f);
        }
        for (int i = 0; i < 12; ++i)
        {
            const float ang = (float) i * MathConstants<float>::twoPi / 12.0f;
            g.setColour (t.accent2.withAlpha (0.10f));
            g.drawLine ({ c, c.getPointOnCircumference (R, ang) }, 1.0f);
        }
        // artificial horizon
        g.setColour (t.accent.withAlpha (0.35f));
        g.drawLine (a.getX(), c.y + 40.0f, a.getX() + w * 0.35f, c.y + 10.0f, 2.0f);
        // blips
        const float bl[][2] = { { -0.7f, 0.55f }, { -1.1f, 0.8f }, { 0.9f, 0.35f }, { 2.4f, 0.7f } };
        for (auto& b : bl)
            glowDot (g, c.getPointOnCircumference (R * b[1], b[0]), 3.0f, b[0] < 0 ? t.accent2 : t.accent, 0.55f);
    }

    Colour spectrum (float u, float alpha)
    {
        return Colour::fromHSV (jlimit (0.0f, 0.83f, u * 0.80f), 0.85f, 1.0f, alpha);
    }

    void drawPrism (Graphics& g, Rectangle<float> a, const Theme&)
    {
        const float w = a.getWidth(), h = a.getHeight();
        const Point<float> hit (a.getX() + w * 0.38f, a.getY() + h * 0.45f), exit (a.getX() + w * 0.47f, a.getY() + h * 0.47f);
        // incoming white beam
        Path beam;
        beam.startNewSubPath (a.getX(), a.getY() + h * 0.60f);
        beam.lineTo (hit.x, hit.y - 3.0f);
        beam.lineTo (hit.x, hit.y + 3.0f);
        beam.lineTo (a.getX(), a.getY() + h * 0.60f + 10.0f);
        beam.closeSubPath();
        g.setGradientFill (ColourGradient (Colours::white.withAlpha (0.10f), a.getX(), 0.0f, Colours::white.withAlpha (0.75f), hit.x, 0.0f, false));
        g.fillPath (beam);
        // dispersed fan
        const int n = 60;
        for (int i = 0; i < n; ++i)
        {
            const float u = (float) i / (float) (n - 1);
            const float y0 = a.getY() + h * (0.05f + 0.85f * u), y1 = y0 + h * 0.85f / (float) n + 1.5f;
            Path ray;
            ray.startNewSubPath (exit);
            ray.lineTo (a.getRight(), y0);
            ray.lineTo (a.getRight(), y1);
            ray.closeSubPath();
            g.setGradientFill (ColourGradient (spectrum (u, 0.75f), exit.x, exit.y, spectrum (u, 0.18f), a.getRight(), y0, false));
            g.fillPath (ray);
        }
        // the prism: a lit glass triangle
        const float ps = h * 0.42f;
        Path tri;
        tri.addTriangle (a.getX() + w * 0.42f, a.getY() + h * 0.45f - ps * 0.62f,
                         a.getX() + w * 0.42f + ps * 0.6f, a.getY() + h * 0.45f + ps * 0.42f,
                         a.getX() + w * 0.42f - ps * 0.6f, a.getY() + h * 0.45f + ps * 0.42f);
        const auto tb = tri.getBounds();
        g.setGradientFill (ColourGradient (Colours::white.withAlpha (0.30f), tb.getX(), tb.getY(), Colours::white.withAlpha (0.06f), tb.getRight(), tb.getBottom(), false));
        g.fillPath (tri);
        g.setColour (Colours::white.withAlpha (0.65f));
        g.strokePath (tri, PathStrokeType (1.8f, PathStrokeType::curved));
        g.setColour (Colours::black.withAlpha (0.35f));
        g.strokePath (tri, PathStrokeType (5.0f, PathStrokeType::curved), AffineTransform::translation (0.0f, 4.0f));
    }

    void drawSparks (Graphics& g, Rectangle<float> a, const Theme& t)
    {
        const float w = a.getWidth(), h = a.getHeight();
        // heat from below
        g.setGradientFill (ColourGradient (t.accent.withAlpha (0.55f), a.getCentreX(), a.getBottom() + h * 0.1f,
                                           t.accent.withAlpha (0.0f), a.getCentreX(), a.getY() + h * 0.25f, false));
        g.fillRect (a);
        g.setGradientFill (ColourGradient (t.accent2.withAlpha (0.35f), a.getCentreX(), a.getBottom(),
                                           t.accent2.withAlpha (0.0f), a.getCentreX() + w * 0.5f, a.getBottom(), true));
        g.fillRect (a);
        // smoke / heat haze
        Random rng (21);
        for (int i = 0; i < 9; ++i)
        {
            Path p;
            float x = a.getX() + rng.nextFloat() * w;
            p.startNewSubPath (x, a.getBottom());
            for (float y = a.getBottom(); y > a.getY(); y -= 20.0f)
            {
                x += (rng.nextFloat() - 0.5f) * 30.0f;
                p.lineTo (x, y);
            }
            g.setColour (Colours::white.withAlpha (0.025f));
            g.strokePath (p, PathStrokeType (18.0f, PathStrokeType::curved));
        }
        // rising embers, denser and bigger near the bottom
        for (int i = 0; i < 170; ++i)
        {
            const float v = std::pow (rng.nextFloat(), 0.6f);
            const Point<float> p (a.getX() + rng.nextFloat() * w, a.getBottom() - v * h);
            const float r = (0.6f + rng.nextFloat() * 1.8f) * (1.3f - v * 0.8f);
            glowDot (g, p, r, rng.nextBool() ? t.accent : t.accent2, (0.25f + rng.nextFloat() * 0.5f) * (1.1f - v * 0.8f));
        }
    }

    void drawWater (Graphics& g, Rectangle<float> a, const Theme& t)
    {
        const float w = a.getWidth(), h = a.getHeight();
        // dark cliffs on both sides
        auto cliff = [&] (bool left)
        {
            Random r2 (left ? 4 : 9);
            Path p;
            const float edge = left ? a.getX() : a.getRight();
            p.startNewSubPath (edge, a.getY());
            for (float y = a.getY(); y <= a.getBottom(); y += 30.0f)
            {
                const float d = w * (0.20f + 0.08f * r2.nextFloat());
                p.lineTo (left ? edge + d : edge - d, y);
            }
            p.lineTo (edge, a.getBottom());
            p.closeSubPath();
            g.setGradientFill (ColourGradient (t.panel.brighter (0.3f), left ? edge + w * 0.25f : edge - w * 0.25f, 0.0f,
                                               Colour (0xff03080b), edge, 0.0f, false));
            g.fillPath (p);
        };
        // falling water: streaks with bright crests
        Random rng (13);
        const float x0 = a.getX() + w * 0.22f, x1 = a.getRight() - w * 0.22f;
        for (int i = 0; i < 260; ++i)
        {
            const float x = x0 + rng.nextFloat() * (x1 - x0);
            const float y = a.getY() + rng.nextFloat() * h * 0.9f, len = 30.0f + rng.nextFloat() * 120.0f;
            const auto c = rng.nextFloat() < 0.3f ? t.accent2 : t.accent;
            g.setGradientFill (ColourGradient (c.withAlpha (0.0f), x, y, c.withAlpha (0.12f + rng.nextFloat() * 0.25f), x, y + len, false));
            g.fillRect (x, y, 1.0f + rng.nextFloat() * 2.5f, len);
        }
        cliff (true);
        cliff (false);
        // mist where the water lands
        g.setGradientFill (ColourGradient (t.accent2.withAlpha (0.40f), a.getCentreX(), a.getBottom(),
                                           t.accent2.withAlpha (0.0f), a.getCentreX() + w * 0.45f, a.getBottom(), true));
        g.fillRect (a);
    }

    void drawScrew (Graphics& g, Point<float> c, float r)
    {
        g.setColour (Colours::black.withAlpha (0.5f));
        g.fillEllipse (Rectangle<float> (r * 2.0f, r * 2.0f).withCentre (c.translated (0.0f, 1.5f)));
        g.setGradientFill (ColourGradient (Colour (0xffd8ddd8), c.x - r * 0.5f, c.y - r * 0.6f, Colour (0xff59605a), c.x + r, c.y + r, true));
        g.fillEllipse (Rectangle<float> (r * 2.0f, r * 2.0f).withCentre (c));
        g.setColour (Colour (0xff2a2e2b));
        g.drawLine ({ c.getPointOnCircumference (r * 0.75f, 0.6f), c.getPointOnCircumference (r * 0.75f, 0.6f + MathConstants<float>::pi) }, r * 0.3f);
    }

    void drawPlate (Graphics& g, Rectangle<float> a, const Theme& t)
    {
        // brushed metal
        Random rng (17);
        for (float y = a.getY(); y < a.getBottom(); y += 1.5f)
        {
            g.setColour ((rng.nextBool() ? Colours::white : Colours::black).withAlpha (0.015f + rng.nextFloat() * 0.03f));
            g.drawHorizontalLine (roundToInt (y), a.getX(), a.getRight());
        }
        // lighter centre plate with bevel and screws
        auto pl = a.reduced (a.getWidth() * 0.02f, a.getHeight() * 0.03f);
        g.setColour (Colours::black.withAlpha (0.35f));
        g.drawRoundedRectangle (pl.translated (0.0f, 2.0f), 8.0f, 2.0f);
        g.setColour (Colours::white.withAlpha (0.12f));
        g.drawRoundedRectangle (pl, 8.0f, 1.2f);
        for (auto c : { pl.getTopLeft().translated (14.0f, 14.0f), pl.getTopRight().translated (-14.0f, 14.0f),
                        pl.getBottomLeft().translated (14.0f, -14.0f), pl.getBottomRight().translated (-14.0f, -14.0f) })
            drawScrew (g, c, 7.0f);
        // vent slots
        for (int i = 0; i < 14; ++i)
        {
            auto slot = Rectangle<float> (pl.getRight() - 230.0f + (float) i * 15.0f, pl.getBottom() - 34.0f, 6.0f, 22.0f);
            g.setColour (Colours::black.withAlpha (0.45f));
            g.fillRoundedRectangle (slot, 3.0f);
            g.setColour (Colours::white.withAlpha (0.10f));
            g.drawHorizontalLine (roundToInt (slot.getBottom()), slot.getX() + 1.0f, slot.getRight() - 1.0f);
        }
        // stamped type plate
        g.setColour (t.accent2.withAlpha (0.12f));
        g.setFont (uiFont (64.0f, true).withExtraKerningFactor (0.3f));
        g.drawText ("TG  /  VALVE", pl.withTrimmedTop (pl.getHeight() * 0.45f).withHeight (80.0f), Justification::centred);
        g.setColour (t.accent.withAlpha (0.4f));
        g.fillRect (pl.getX() + 30.0f, pl.getBottom() - 20.0f, 60.0f, 3.0f);
    }

    void drawTapeReel (Graphics& g, Point<float> c, float r, Colour col)
    {
        g.setColour (col.withAlpha (0.20f));
        g.fillEllipse (Rectangle<float> (r * 2.0f, r * 2.0f).withCentre (c));
        g.setColour (col.withAlpha (0.55f));
        g.drawEllipse (Rectangle<float> (r * 2.0f, r * 2.0f).withCentre (c), 2.0f);
        g.drawEllipse (Rectangle<float> (r * 0.5f, r * 0.5f).withCentre (c), 2.0f);
        for (int i = 0; i < 3; ++i)
        {
            Path hole;
            const float a0 = (float) i * MathConstants<float>::twoPi / 3.0f;
            hole.addCentredArc (c.x, c.y, r * 0.62f, r * 0.62f, 0.0f, a0 + 0.35f, a0 + 1.65f, true);
            g.setColour (Colours::black.withAlpha (0.35f));
            g.strokePath (hole, PathStrokeType (r * 0.42f));
        }
    }

    void drawMountains (Graphics& g, Rectangle<float> a, const Theme& t)
    {
        const float w = a.getWidth(), h = a.getHeight();
        g.setGradientFill (ColourGradient (t.accent2.withAlpha (0.22f), a.getCentreX(), a.getY() + h * 0.35f,
                                           t.accent2.withAlpha (0.0f), a.getCentreX() + w * 0.6f, a.getY() + h * 0.35f, true));
        g.fillRect (a);
        drawTapeReel (g, { a.getX() + w * 0.70f, a.getY() + h * 0.24f }, h * 0.13f, t.accent2);
        drawTapeReel (g, { a.getX() + w * 0.86f, a.getY() + h * 0.24f }, h * 0.13f, t.accent2);
        g.setColour (t.accent2.withAlpha (0.4f));
        g.drawLine (a.getX() + w * 0.70f, a.getY() + h * 0.37f, a.getX() + w * 0.86f, a.getY() + h * 0.37f, 2.0f);

        auto ridge = [&] (float base, float peak, uint32 seed, Colour top, Colour bottom, bool snow)
        {
            Random r2 ((int64) seed);
            Path p;
            p.startNewSubPath (a.getX(), a.getBottom());
            std::vector<Point<float>> pts;
            for (float x = a.getX(); x <= a.getRight() + 60.0f; x += 60.0f)
                pts.push_back ({ x, a.getY() + h * (base - peak * r2.nextFloat()) });
            for (auto& pt : pts) p.lineTo (pt);
            p.lineTo (a.getRight(), a.getBottom());
            p.closeSubPath();
            g.setGradientFill (ColourGradient (top, 0.0f, a.getY() + h * (base - peak), bottom, 0.0f, a.getBottom(), false));
            g.fillPath (p);
            if (snow)
                for (size_t i = 1; i + 1 < pts.size(); ++i)
                    if (pts[i].y < pts[i - 1].y && pts[i].y < pts[i + 1].y)
                    {
                        Path cap;
                        cap.addTriangle (pts[i], pts[i] + (pts[i - 1] - pts[i]) * 0.25f, pts[i] + (pts[i + 1] - pts[i]) * 0.25f);
                        g.setColour (Colours::white.withAlpha (0.35f));
                        g.fillPath (cap);
                    }
        };
        ridge (0.62f, 0.30f, 3, t.accent.withAlpha (0.35f).overlaidWith (t.bg.withAlpha (0.4f)), t.bg, true);
        // mist between the ridges
        g.setGradientFill (ColourGradient (t.accent2.withAlpha (0.18f), 0.0f, a.getY() + h * 0.62f, t.accent2.withAlpha (0.0f), 0.0f, a.getY() + h * 0.80f, false));
        g.fillRect (a);
        ridge (0.82f, 0.22f, 8, t.panel.brighter (0.4f), t.bg.darker (0.5f), false);
        ridge (0.95f, 0.12f, 12, t.bg.darker (0.2f), Colours::black, false);
    }

    void drawClean (Graphics& g, Rectangle<float> a, const Theme& t)
    {
        const float w = a.getWidth(), h = a.getHeight();
        // fine measurement grid
        for (float x = a.getX(); x < a.getRight(); x += 24.0f)
        {
            g.setColour (t.accent.withAlpha (0.035f));
            g.drawVerticalLine (roundToInt (x), a.getY(), a.getBottom());
        }
        for (float y = a.getY(); y < a.getBottom(); y += 24.0f)
        {
            g.setColour (t.accent.withAlpha (0.035f));
            g.drawHorizontalLine (roundToInt (y), a.getX(), a.getRight());
        }
        // a spectrogram that turns from noisy (left) to clean (right)
        Random rng (5);
        const int cols = 90;
        for (int i = 0; i < cols; ++i)
        {
            const float u = (float) i / (float) cols;
            const float x = a.getX() + u * w;
            for (int k = 0; k < 40; ++k)
            {
                const float v = (float) k / 40.0f;
                const bool harmonic = (k % 6) == 2;
                const float noise = (1.0f - u) * rng.nextFloat() * 0.25f;
                const float alpha = (harmonic ? 0.30f : 0.0f) + noise;
                if (alpha < 0.02f) continue;
                g.setColour ((harmonic && u > 0.5f ? t.accent2 : t.accent).withAlpha (alpha * 0.8f));
                g.fillRect (x, a.getBottom() - v * h * 0.65f, w / (float) cols - 1.0f, h * 0.65f / 40.0f - 1.0f);
            }
        }
        // sparkle where it is clean
        auto sparkle = [&] (Point<float> c, float r)
        {
            Path st;
            st.startNewSubPath (c.x, c.y - r);
            st.quadraticTo (c.x, c.y, c.x + r, c.y);
            st.quadraticTo (c.x, c.y, c.x, c.y + r);
            st.quadraticTo (c.x, c.y, c.x - r, c.y);
            st.quadraticTo (c.x, c.y, c.x, c.y - r);
            glowDot (g, c, r * 0.25f, t.accent2, 0.6f);
            g.setColour (t.accent2.withAlpha (0.85f));
            g.fillPath (st);
        };
        sparkle ({ a.getX() + w * 0.80f, a.getY() + h * 0.22f }, 22.0f);
        sparkle ({ a.getX() + w * 0.90f, a.getY() + h * 0.38f }, 12.0f);
        sparkle ({ a.getX() + w * 0.70f, a.getY() + h * 0.34f }, 9.0f);
    }

    void drawDelta (Graphics& g, Rectangle<float> a, const Theme& t)
    {
        const float w = a.getWidth(), h = a.getHeight();
        // sand banks
        Random rng (2);
        for (int i = 0; i < 1200; ++i)
        {
            g.setColour (t.accent2.withAlpha (0.03f + rng.nextFloat() * 0.05f));
            g.fillRect (a.getX() + rng.nextFloat() * w, a.getY() + rng.nextFloat() * h, 1.2f, 1.2f);
        }
        const Point<float> src (a.getX(), a.getY() + h * 0.5f), fork (a.getX() + w * 0.30f, a.getY() + h * 0.5f);
        const Colour stem[] = { Colour (0xffff7a8a), Colour (0xff3fd0b0), Colour (0xffffc857), Colour (0xff6aa8ff), Colour (0xffb48cff), Colour (0xff9fd36a) };
        auto river = [&] (Path p, float width, Colour c)
        {
            g.setColour (Colours::black.withAlpha (0.35f));
            g.strokePath (p, PathStrokeType (width + 6.0f, PathStrokeType::curved, PathStrokeType::rounded), AffineTransform::translation (0.0f, 3.0f));
            g.setColour (c.withAlpha (0.35f));
            g.strokePath (p, PathStrokeType (width + 8.0f, PathStrokeType::curved, PathStrokeType::rounded));
            g.setColour (c.withAlpha (0.75f));
            g.strokePath (p, PathStrokeType (width, PathStrokeType::curved, PathStrokeType::rounded));
            g.setColour (Colours::white.withAlpha (0.35f));
            g.strokePath (p, PathStrokeType (width * 0.25f, PathStrokeType::curved, PathStrokeType::rounded), AffineTransform::translation (0.0f, -width * 0.2f));
        };
        for (int i = 0; i < 6; ++i)
        {
            const float y = a.getY() + h * (0.08f + 0.168f * (float) i);
            Path p;
            p.startNewSubPath (fork);
            p.cubicTo (fork.x + w * 0.25f, fork.y, fork.x + w * 0.25f, y, a.getRight(), y);
            river (p, 7.0f, stem[i]);
        }
        Path main;
        main.startNewSubPath (src);
        main.lineTo (fork);
        river (main, 18.0f, t.accent);
    }

    void drawVoice (Graphics& g, Rectangle<float> a, const Theme& t)
    {
        const float w = a.getWidth(), h = a.getHeight();
        const Point<float> src (a.getX() + w * 0.08f, a.getY() + h * 0.55f);
        // rings of sound spreading from the singer
        for (int i = 1; i <= 14; ++i)
        {
            const float r = (float) i * w * 0.075f;
            const float alpha = 0.10f * (1.0f - (float) i / 15.0f);
            Path arc;
            arc.addCentredArc (src.x, src.y, r, r * 0.9f, 0.0f, MathConstants<float>::pi * 0.18f, MathConstants<float>::pi * 0.82f, true);
            g.setColour ((i % 3 == 0 ? t.accent2 : t.accent).withAlpha (alpha));
            g.strokePath (arc, PathStrokeType (1.4f));
        }
        // a sung phrase: waveform with an envelope, glowing
        Path wave;
        const float mid = a.getY() + h * 0.55f;
        for (int i = 0; i <= 900; ++i)
        {
            const float u = (float) i / 900.0f;
            const float env = std::pow (std::sin (MathConstants<float>::pi * jlimit (0.0f, 1.0f, (u - 0.05f) / 0.9f)), 1.5f)
                            * (0.55f + 0.45f * std::sin (u * 9.0f));
            const float y = mid + h * 0.16f * env * std::sin (u * 210.0f) * (0.7f + 0.3f * std::sin (u * 37.0f));
            if (i == 0) wave.startNewSubPath (a.getX() + u * w, y); else wave.lineTo (a.getX() + u * w, y);
        }
        g.setColour (t.accent.withAlpha (0.05f));
        g.strokePath (wave, PathStrokeType (7.0f));
        g.setColour (t.accent.withAlpha (0.14f));
        g.strokePath (wave, PathStrokeType (1.2f));
        // honey glow behind the singer
        g.setGradientFill (ColourGradient (t.accent.withAlpha (0.16f), src.x, src.y, t.accent.withAlpha (0.0f), src.x + w * 0.35f, src.y, true));
        g.fillEllipse (src.x - w * 0.35f, src.y - w * 0.35f, w * 0.7f, w * 0.7f);
    }

    Image& bgCache() { static Image img; return img; }
    String& bgKey()  { static String k; return k; }
}

const Theme& theme() { return current(); }

void setTheme (const Theme& t)
{
    current() = t;
    colours::bg = t.bg;
    colours::panel = t.panel;
    colours::panelEdge = t.panelEdge;
    colours::well = t.well;
    colours::text = t.text;
    colours::textDim = t.textDim;
    colours::accent = t.accent;
    bgCache() = {};
}

namespace themes
{
    Theme aura()
    {
        Theme t;
        t.bg = Colour (0xff0e0c20);  t.panel = Colour (0xff1d1a3c);  t.panelEdge = Colour (0xff332f5e);
        t.well = Colour (0xff09081a); t.text = Colour (0xffdedaf5);  t.textDim = Colour (0xff8a84ad);
        t.accent = Colour (0xffa99bff); t.accent2 = Colour (0xffe6dcff);
        t.knob = KnobStyle::Halo; t.motif = Motif::Arches; t.depth = true; t.panelAlpha = 0.60f;
        return t;
    }

    Theme optoTube()
    {
        Theme t;
        t.bg = Colour (0xff2a1b12);  t.panel = Colour (0xff3b2a1d);  t.panelEdge = Colour (0xff5a412c);
        t.well = Colour (0xff120b07); t.text = Colour (0xfff3e5c9);  t.textDim = Colour (0xffae9676);
        t.accent = Colour (0xffffb347); t.accent2 = Colour (0xfff2e3c6);
        t.knob = KnobStyle::Bakelite; t.motif = Motif::Tubes; t.depth = true; t.panelAlpha = 0.62f;
        return t;
    }

    Theme nordlys()
    {
        Theme t;
        t.bg = Colour (0xff070d1c);  t.panel = Colour (0xff111c35);  t.panelEdge = Colour (0xff24375e);
        t.well = Colour (0xff050914); t.text = Colour (0xffdde7ff);  t.textDim = Colour (0xff7f8fb2);
        t.accent = Colour (0xff5cffb0); t.accent2 = Colour (0xffb48cff);
        t.knob = KnobStyle::Led; t.motif = Motif::Aurora; t.depth = true; t.panelAlpha = 0.56f;
        return t;
    }

    namespace
    {
        Theme make (uint32 bg, uint32 panel, uint32 edge, uint32 well, uint32 text, uint32 dim, uint32 acc, uint32 acc2,
                    KnobStyle k, Motif m, float alpha)
        {
            Theme t;
            t.bg = Colour (bg); t.panel = Colour (panel); t.panelEdge = Colour (edge); t.well = Colour (well);
            t.text = Colour (text); t.textDim = Colour (dim); t.accent = Colour (acc); t.accent2 = Colour (acc2);
            t.knob = k; t.motif = m; t.depth = true; t.panelAlpha = alpha;
            return t;
        }
    }

    Theme voxPilot()    { return make (0xff0d1622, 0xff182840, 0xff2c4366, 0xff08101a, 0xffdce8f5, 0xff7d90aa, 0xffff9f1c, 0xff5fd3ff, KnobStyle::Instrument, Motif::Radar, 0.62f); }
    Theme prismEq()     { return make (0xff0b0b10, 0xff1a1a24, 0xff30303f, 0xff060609, 0xffe6e6f0, 0xff8a8aa0, 0xff9fd8ff, 0xffffffff, KnobStyle::Glass, Motif::Prism, 0.62f); }
    Theme ember()       { return make (0xff140c0a, 0xff251714, 0xff40271f, 0xff0b0605, 0xfff2e0d6, 0xffa08070, 0xffff6a2b, 0xffffd23f, KnobStyle::Knurled, Motif::Sparks, 0.62f); }
    Theme foss()        { return make (0xff0c1a22, 0xff15293a, 0xff25455a, 0xff06111a, 0xffdcf2fa, 0xff7fa0b0, 0xff5fd8ff, 0xffd8f6ff, KnobStyle::Stone, Motif::Water, 0.60f); }
    Theme voxHeat()     { return make (0xff2f3633, 0xff434d48, 0xff5d6a64, 0xff1a1e1c, 0xffefe6d0, 0xffa3a99c, 0xffe2453c, 0xffefe6d0, KnobStyle::Console, Motif::Plate, 0.70f); }
    Theme domina()      { return make (0xff0c0c0c, 0xff1c1b18, 0xff3a3630, 0xff080807, 0xfff0e9d8, 0xff9a9284, 0xffe8c35a, 0xfff6ecd0, KnobStyle::Machined, Motif::None, 0.70f); }
    Theme stressulf()   { return make (0xff120909, 0xff221313, 0xff3d2222, 0xff0a0505, 0xffe8dede, 0xff9a8080, 0xffe0303a, 0xffd0d0d0, KnobStyle::Knurled, Motif::None, 0.70f); }
    Theme dovregubben() { return make (0xff121810, 0xff1f2a1b, 0xff344530, 0xff090d08, 0xffe6ecd8, 0xff8d9a80, 0xff9fd36a, 0xffd9c79a, KnobStyle::Wood, Motif::Mountains, 0.60f); }
    Theme renske()      { return make (0xff0e1716, 0xff182826, 0xff2b433f, 0xff08100f, 0xffe2f2ee, 0xff7fa09a, 0xff3fe0b0, 0xffc4f2e2, KnobStyle::Precise, Motif::Clean, 0.66f); }
    Theme delta()       { return make (0xff0b1716, 0xff142624, 0xff264340, 0xff060e0d, 0xffe0f0ec, 0xff7f9e98, 0xff3fd0b0, 0xffe9c46a, KnobStyle::Slim, Motif::Delta, 0.62f); }
    Theme galder()      { return make (0xff150d15, 0xff241826, 0xff3d2a40, 0xff0b070b, 0xfff3e6ee, 0xffa48ea0, 0xffffb547, 0xffe8668f, KnobStyle::Halo, Motif::Voice, 0.64f); }
}

//==============================================================================
void drawBackground (Graphics& g, Rectangle<float> area)
{
    const auto& t = theme();
    if (t.motif == Motif::None)
    {
        g.setColour (t.bg);
        g.fillRect (area);
        return;
    }

    const float scale = jmax (1.0f, g.getInternalContext().getPhysicalPixelScaleFactor());
    const int pw = roundToInt (area.getWidth() * scale), ph = roundToInt (area.getHeight() * scale);
    const String key = String (pw) + "x" + String (ph);
    auto& img = bgCache();
    if (! img.isValid() || bgKey() != key)
    {
        img = Image (Image::RGB, jmax (1, pw), jmax (1, ph), true);
        Graphics ig (img);
        ig.addTransform (AffineTransform::scale (scale));
        const Rectangle<float> a (0.0f, 0.0f, area.getWidth(), area.getHeight());

        ig.setGradientFill (ColourGradient (t.bg.brighter (0.12f), 0.0f, 0.0f, t.bg.darker (0.35f), 0.0f, a.getBottom(), false));
        ig.fillRect (a);
        switch (t.motif)
        {
            case Motif::Arches: drawArches (ig, a, t); break;
            case Motif::Tubes:  drawTubes (ig, a, t);  break;
            case Motif::Aurora: drawAurora (ig, a, t); break;
            case Motif::Radar:  drawRadar (ig, a, t);  break;
            case Motif::Prism:  drawPrism (ig, a, t);  break;
            case Motif::Sparks: drawSparks (ig, a, t); break;
            case Motif::Water:  drawWater (ig, a, t);  break;
            case Motif::Plate:  drawPlate (ig, a, t);  break;
            case Motif::Mountains: drawMountains (ig, a, t); break;
            case Motif::Clean:  drawClean (ig, a, t);  break;
            case Motif::Delta:  drawDelta (ig, a, t);  break;
            case Motif::Voice:  drawVoice (ig, a, t);  break;
            case Motif::None:   break;
        }
        // vignette
        ig.setGradientFill (ColourGradient (Colours::black.withAlpha (0.0f), a.getCentreX(), a.getCentreY(),
                                            Colours::black.withAlpha (0.40f), 0.0f, 0.0f, true));
        ig.fillRect (a);
        bgKey() = key;
    }
    g.drawImage (img, area, RectanglePlacement::stretchToFit);
}

void drawPanel (Graphics& g, Rectangle<float> r, float radius)
{
    const auto& t = theme();
    if (! t.depth)
    {
        g.setColour (t.panel);
        g.fillRoundedRectangle (r, radius);
        g.setColour (t.panelEdge);
        g.drawRoundedRectangle (r.reduced (0.5f), radius, 1.0f);
        return;
    }

    // soft drop shadow (layered, cheap)
    for (int i = 1; i <= 5; ++i)
    {
        g.setColour (Colours::black.withAlpha (0.07f));
        g.fillRoundedRectangle (r.expanded ((float) i * 1.6f).translated (0.0f, 2.0f + (float) i * 0.9f), radius + (float) i * 1.6f);
    }

    g.setGradientFill (ColourGradient (t.panel.brighter (0.16f).withAlpha (t.panelAlpha), 0.0f, r.getY(),
                                       t.panel.darker (0.20f).withAlpha (t.panelAlpha), 0.0f, r.getBottom(), false));
    g.fillRoundedRectangle (r, radius);

    // bevel: light from above, shade below
    g.setGradientFill (ColourGradient (Colours::white.withAlpha (0.16f), 0.0f, r.getY(),
                                       Colours::white.withAlpha (0.0f), 0.0f, r.getY() + 14.0f, false));
    g.drawRoundedRectangle (r.reduced (1.0f), radius - 0.5f, 1.2f);
    g.setColour (Colours::black.withAlpha (0.55f));
    g.drawRoundedRectangle (r.reduced (0.0f), radius, 1.0f);
}

void drawWell (Graphics& g, Rectangle<float> r, float radius)
{
    const auto& t = theme();
    if (! t.depth)
    {
        g.setColour (t.well);
        g.fillRoundedRectangle (r, radius);
        g.setColour (t.panelEdge);
        g.drawRoundedRectangle (r.reduced (0.5f), radius, 1.0f);
        return;
    }

    // a lit lip around the recess, then the dark recess with an inner shadow along the top
    g.setGradientFill (ColourGradient (Colours::black.withAlpha (0.35f), 0.0f, r.getY(),
                                       Colours::white.withAlpha (0.10f), 0.0f, r.getBottom(), false));
    g.fillRoundedRectangle (r.expanded (1.5f), radius + 1.5f);
    g.setColour (t.well.withAlpha (0.86f));
    g.fillRoundedRectangle (r, radius);

    Graphics::ScopedSaveState ss (g);
    Path clip;
    clip.addRoundedRectangle (r, radius);
    g.reduceClipRegion (clip);
    g.setGradientFill (ColourGradient (Colours::black.withAlpha (0.60f), 0.0f, r.getY(),
                                       Colours::black.withAlpha (0.0f), 0.0f, r.getY() + 14.0f, false));
    g.fillRect (r.withHeight (14.0f));
    g.setGradientFill (ColourGradient (Colours::black.withAlpha (0.35f), r.getX(), 0.0f,
                                       Colours::black.withAlpha (0.0f), r.getX() + 10.0f, 0.0f, false));
    g.fillRect (r.withWidth (10.0f));
}

void drawTopBar (Graphics& g, Rectangle<float> bar)
{
    const auto& t = theme();
    if (! t.depth)
    {
        g.setColour (t.panel);
        g.fillRect (bar);
        g.setColour (t.panelEdge);
        g.fillRect (bar.removeFromBottom (1.0f));
        return;
    }
    g.setGradientFill (ColourGradient (t.panel.brighter (0.12f).withAlpha (0.40f), 0.0f, bar.getY(),
                                       t.panel.darker (0.25f).withAlpha (0.55f), 0.0f, bar.getBottom(), false));
    g.fillRect (bar);
    g.setColour (Colours::black.withAlpha (0.6f));
    g.fillRect (bar.withTop (bar.getBottom() - 1.0f));
    g.setGradientFill (ColourGradient (Colours::black.withAlpha (0.35f), 0.0f, bar.getBottom(),
                                       Colours::black.withAlpha (0.0f), 0.0f, bar.getBottom() + 8.0f, false));
    g.fillRect (bar.withY (bar.getBottom()).withHeight (8.0f));
}
}
