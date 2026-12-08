#include "Ui.h"

using namespace juce;
namespace col = sbaudio::colours;
using sbaudio::uiFont;
using namespace galder;

namespace galderui
{
    Colour accent()  { return sbaudio::theme().accent; }
    Colour accent2() { return sbaudio::theme().accent2; }

    //==========================================================================
    void Spectrum::update (const sbaudio::AnalyzerRing& ring, double sr)
    {
        if (win.empty())
        {
            win.resize ((size_t) size);
            for (int i = 0; i < size; ++i) win[(size_t) i] = 0.5f - 0.5f * std::cos (2.0f * galder::pi * (float) i / (float) size);
        }
        ring.read (buf.data(), size);
        for (int i = 0; i < size; ++i) buf[(size_t) i] *= win[(size_t) i];
        std::fill (buf.begin() + size, buf.end(), 0.0f);
        fft.performFrequencyOnlyForwardTransform (buf.data(), true);
        const float binHz = (float) sr / (float) size;
        const float norm = 4.0f / (float) size;
        for (int p = 0; p < numPoints; ++p)
        {
            const float f = freqAt (p);
            const float f0 = f * 0.94f, f1 = f * 1.06f;
            const int b0 = jlimit (1, size / 2, (int) (f0 / binHz)), b1 = jlimit (b0, size / 2, (int) std::ceil (f1 / binHz));
            float m = 0.0f;
            for (int k = b0; k <= b1; ++k) m = std::max (m, buf[(size_t) k]);
            // +4.5 dB/oct slope so a vocal reads roughly flat
            const float d = gainToDb (m * norm) + 4.5f * std::log2 (f / 1000.0f);
            auto& s = db[(size_t) p];
            s = d > s ? s + 0.6f * (d - s) : s + 0.15f * (d - s);
            if (! std::isfinite (s)) s = -100.0f;
        }
    }

    float freqToX (float hz, Rectangle<float> r) { return r.getX() + r.getWidth() * std::log (jmax (20.0f, hz) / 20.0f) / std::log (1000.0f); }
    float xToFreq (float x, Rectangle<float> r)  { return 20.0f * std::pow (1000.0f, jlimit (0.0f, 1.0f, (x - r.getX()) / r.getWidth())); }

    void drawFreqGrid (Graphics& g, Rectangle<float> r, float dbTop, float dbBottom, float dbStep)
    {
        g.setFont (uiFont (9.0f));
        for (float f : { 50.0f, 100.0f, 200.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f, 10000.0f })
        {
            const float x = freqToX (f, r);
            g.setColour (col::panelEdge.withAlpha (0.5f));
            g.drawVerticalLine (roundToInt (x), r.getY(), r.getBottom());
            g.setColour (col::textDim.withAlpha (0.8f));
            g.drawText (f >= 1000.0f ? String (roundToInt (f / 1000.0f)) + "k" : String (roundToInt (f)),
                        Rectangle<float> (x + 2.0f, r.getBottom() - 12.0f, 30.0f, 11.0f), Justification::centredLeft);
        }
        if (dbStep > 0.0f)
            for (float d = dbTop; d >= dbBottom; d -= dbStep)
            {
                const float y = jmap (d, dbTop, dbBottom, r.getY(), r.getBottom());
                g.setColour (col::panelEdge.withAlpha (std::abs (d) < 0.01f ? 0.9f : 0.35f));
                g.drawHorizontalLine (roundToInt (y), r.getX(), r.getRight());
            }
    }

    namespace
    {
        Path spectrumPath (const Spectrum& s, Rectangle<float> r, float top, float bottom, bool closed)
        {
            Path p;
            for (int i = 0; i < Spectrum::numPoints; ++i)
            {
                const float x = freqToX (Spectrum::freqAt (i), r);
                const float y = jmap (jlimit (bottom, top, s.dbAt (i)), top, bottom, r.getY(), r.getBottom());
                if (i == 0) p.startNewSubPath (x, y); else p.lineTo (x, y);
            }
            if (closed) { p.lineTo (r.getRight(), r.getBottom()); p.lineTo (r.getX(), r.getBottom()); p.closeSubPath(); }
            return p;
        }

        EqBandParams readBand (const GalderProcessor& proc, int b)
        {
            auto v = [&] (const char* s) { return proc.apvts.getRawParameterValue ("eq" + String (b + 1) + "_" + s)->load(); };
            EqBandParams e;
            e.on = v ("on") > 0.5f; e.type = roundToInt (v ("type")); e.freq = v ("freq"); e.gainDb = v ("gain"); e.q = v ("q");
            e.slope = roundToInt (v ("slope")); e.dyn = v ("dyn") > 0.5f; e.threshDb = v ("thresh"); e.rangeDb = v ("range");
            return e;
        }

        const Colour bandColours[numEqBands] = { Colour (0xffff7a8a), Colour (0xffffa54a), Colour (0xffffd25a), Colour (0xff9fd36a),
                                                 Colour (0xff4fd6c8), Colour (0xff6aa8ff), Colour (0xffb48cff), Colour (0xffe68ad0) };
    }

    //==========================================================================
    void OverviewDisplay::refresh()
    {
        in.update (proc.inRing, proc.getRate());
        out.update (proc.outRing, proc.getRate());
        repaint();
    }

    void OverviewDisplay::paint (Graphics& g)
    {
        auto full = getLocalBounds().toFloat();
        sbaudio::drawWell (g, full);
        auto r = full.reduced (10.0f, 8.0f);
        drawFreqGrid (g, r, 0.0f, -80.0f, 20.0f);

        g.setColour (col::textDim.withAlpha (0.25f));
        g.fillPath (spectrumPath (in, r, -10.0f, -90.0f, true));
        g.setColour (accent().withAlpha (0.18f));
        g.fillPath (spectrumPath (out, r, -10.0f, -90.0f, true));
        g.setColour (accent());
        g.strokePath (spectrumPath (out, r, -10.0f, -90.0f, false), PathStrokeType (1.5f));

        // EQ curve (when the EQ is on)
        if (proc.isModuleOn (ModEq))
        {
            Path curve;
            for (int i = 0; i <= 200; ++i)
            {
                const float x = r.getX() + r.getWidth() * (float) i / 200.0f, f = xToFreq (x, r);
                double db = 0.0;
                for (int b = 0; b < numEqBands; ++b)
                {
                    const auto e = readBand (proc, b);
                    if (e.on) db += eqBandResponseDb (e, proc.eq.effGain[(size_t) b].load(), f, proc.getRate());
                }
                const float y = r.getCentreY() - (float) jlimit (-24.0, 24.0, db) / 24.0f * r.getHeight() * 0.45f;
                if (i == 0) curve.startNewSubPath (x, y); else curve.lineTo (x, y);
            }
            g.setColour (accent2().withAlpha (0.9f));
            g.strokePath (curve, PathStrokeType (1.6f));
        }

        g.setColour (col::text);
        g.setFont (uiFont (11.0f, true));
        g.drawText ("SPEKTRUM", r.removeFromTop (16.0f), Justification::centredLeft);
        g.setFont (uiFont (9.5f));
        g.setColour (col::textDim);
        g.drawText (String (CharPointer_UTF8 ("grå = inn · gull = ut · rosa = EQ")), full.reduced (12.0f, 8.0f).removeFromTop (16.0f), Justification::centredRight);
    }

    //==========================================================================
    EqGraph::EqGraph (GalderProcessor& p) : proc (p) {}

    EqBandParams EqGraph::band (int b) const { return readBand (proc, b); }

    RangedAudioParameter* EqGraph::param (int b, const char* suffix) const
    {
        return proc.apvts.getParameter ("eq" + String (b + 1) + "_" + suffix);
    }

    Point<float> EqGraph::nodePos (int b) const
    {
        const auto e = band (b);
        const auto r = plot();
        float gain = e.gainDb;
        if (e.type == EqLowCut || e.type == EqHighCut || e.type == EqNotch) gain = 0.0f;
        return { freqToX (e.freq, r), r.getCentreY() - gain / dbRange * r.getHeight() * 0.5f };
    }

    int EqGraph::hit (Point<float> pt) const
    {
        int best = -1; float bd = 14.0f;
        for (int b = 0; b < numEqBands; ++b)
        {
            const float d = nodePos (b).getDistanceFrom (pt);
            if (d < bd) { bd = d; best = b; }
        }
        return best;
    }

    void EqGraph::refresh()
    {
        out.update (proc.outRing, proc.getRate());
        repaint();
    }

    void EqGraph::paint (Graphics& g)
    {
        auto full = getLocalBounds().toFloat();
        sbaudio::drawWell (g, full);
        const auto r = plot();
        drawFreqGrid (g, r, dbRange, -dbRange, 6.0f);
        g.setFont (uiFont (9.0f));
        g.setColour (col::textDim);
        for (float d : { 12.0f, 6.0f, -6.0f, -12.0f })
            g.drawText ((d > 0 ? "+" : "") + String (roundToInt (d)), Rectangle<float> (r.getX() + 2.0f, r.getCentreY() - d / dbRange * r.getHeight() * 0.5f - 6.0f, 24.0f, 12.0f), Justification::centredLeft);

        // spectrum (scaled into the EQ range)
        g.setColour (col::textDim.withAlpha (0.18f));
        g.fillPath (spectrumPath (out, r, -10.0f, -100.0f, true));

        const bool eqOn = proc.isModuleOn (ModEq);
        const double sr = proc.getRate();
        std::array<EqBandParams, numEqBands> bands;
        for (int b = 0; b < numEqBands; ++b) bands[(size_t) b] = band (b);

        auto curveFor = [&] (int only, bool dynamic)
        {
            Path c;
            for (int i = 0; i <= 300; ++i)
            {
                const float x = r.getX() + r.getWidth() * (float) i / 300.0f, f = xToFreq (x, r);
                double db = 0.0;
                for (int b = 0; b < numEqBands; ++b)
                {
                    if (! bands[(size_t) b].on || (only >= 0 && b != only)) continue;
                    const float gdb = dynamic ? proc.eq.effGain[(size_t) b].load() : bands[(size_t) b].gainDb;
                    db += eqBandResponseDb (bands[(size_t) b], gdb, f, sr);
                }
                const float y = r.getCentreY() - (float) jlimit ((double) -dbRange - 2.0, (double) dbRange + 2.0, db) / dbRange * r.getHeight() * 0.5f;
                if (i == 0) c.startNewSubPath (x, y); else c.lineTo (x, y);
            }
            return c;
        };

        // per-band fills
        for (int b = 0; b < numEqBands; ++b)
        {
            if (! bands[(size_t) b].on) continue;
            auto c = curveFor (b, false);
            Path fill (c);
            fill.lineTo (r.getRight(), r.getCentreY()); fill.lineTo (r.getX(), r.getCentreY()); fill.closeSubPath();
            g.setColour (bandColours[b].withAlpha (b == selected ? 0.16f : 0.07f));
            g.fillPath (fill);
        }
        g.setColour (eqOn ? col::text : col::textDim);
        g.strokePath (curveFor (-1, false), PathStrokeType (2.0f));
        bool anyDyn = false;
        for (auto& e : bands) anyDyn |= e.on && e.dyn;
        if (anyDyn)
        {
            g.setColour (accent().withAlpha (0.9f));
            g.strokePath (curveFor (-1, true), PathStrokeType (1.3f));
        }

        for (int b = 0; b < numEqBands; ++b)
        {
            const auto pos = nodePos (b);
            const bool on = bands[(size_t) b].on;
            const float rad = b == selected ? 8.0f : 6.5f;
            g.setColour (on ? bandColours[b] : bandColours[b].withAlpha (0.25f));
            g.fillEllipse (pos.x - rad, pos.y - rad, rad * 2.0f, rad * 2.0f);
            g.setColour (Colours::black.withAlpha (0.7f));
            g.setFont (uiFont (9.0f, true));
            g.drawText (String (b + 1), Rectangle<float> (pos.x - rad, pos.y - rad, rad * 2.0f, rad * 2.0f), Justification::centred);
            if (bands[(size_t) b].dyn && on)
            {
                g.setColour (bandColours[b]);
                g.drawEllipse (pos.x - rad - 3.0f, pos.y - rad - 3.0f, rad * 2.0f + 6.0f, rad * 2.0f + 6.0f, 1.0f);
            }
        }
        g.setColour (col::textDim);
        g.setFont (uiFont (9.5f));
        g.drawText (String (CharPointer_UTF8 ("Dra = frekvens/gain · hjul = Q · dobbeltklikk = av/på")), r.withHeight (14.0f), Justification::centredRight);
    }

    void EqGraph::mouseDown (const MouseEvent& e)
    {
        dragging = hit (e.position);
        if (dragging >= 0)
        {
            selected = dragging;
            if (onSelect) onSelect (selected);
            for (auto* s : { "freq", "gain" }) if (auto* p = param (dragging, s)) p->beginChangeGesture();
            if (! band (dragging).on) if (auto* p = param (dragging, "on")) p->setValueNotifyingHost (1.0f);
        }
        repaint();
    }

    void EqGraph::mouseDrag (const MouseEvent& e)
    {
        if (dragging < 0) return;
        const auto r = plot();
        const float f = xToFreq (jlimit (r.getX(), r.getRight(), e.position.x), r);
        if (auto* p = param (dragging, "freq")) p->setValueNotifyingHost (p->convertTo0to1 (f));
        const int type = band (dragging).type;
        if (type != EqLowCut && type != EqHighCut && type != EqNotch)
        {
            const float gdb = jlimit (-dbRange, dbRange, (r.getCentreY() - e.position.y) / (r.getHeight() * 0.5f) * dbRange);
            if (auto* p = param (dragging, "gain")) p->setValueNotifyingHost (p->convertTo0to1 (gdb));
        }
        repaint();
    }

    void EqGraph::mouseUp (const MouseEvent&)
    {
        if (dragging >= 0) for (auto* s : { "freq", "gain" }) if (auto* p = param (dragging, s)) p->endChangeGesture();
        dragging = -1;
    }

    void EqGraph::mouseDoubleClick (const MouseEvent& e)
    {
        const int b = hit (e.position);
        if (b >= 0) proc.setParamPlain ("eq" + String (b + 1) + "_on", band (b).on ? 0.0f : 1.0f);
    }

    void EqGraph::mouseWheelMove (const MouseEvent& e, const MouseWheelDetails& w)
    {
        const int b = hit (e.position) >= 0 ? hit (e.position) : selected;
        if (auto* p = param (b, "q"))
        {
            const float q = jlimit (0.1f, 18.0f, band (b).q * std::pow (1.25f, w.deltaY * 4.0f));
            p->beginChangeGesture(); p->setValueNotifyingHost (p->convertTo0to1 (q)); p->endChangeGesture();
        }
    }

    //==========================================================================
    void GrHistory::refresh (bool active)
    {
        on = active;
        hist[(size_t) write] = active ? source() : 0.0f;
        write = (write + 1) % (int) hist.size();
        repaint();
    }

    void GrHistory::paint (Graphics& g)
    {
        auto full = getLocalBounds().toFloat();
        sbaudio::drawWell (g, full);
        auto r = full.reduced (10.0f, 8.0f);
        auto head = r.removeFromTop (16.0f);
        const float cur = hist[(size_t) ((write - 1 + (int) hist.size()) % (int) hist.size())];
        g.setFont (uiFont (11.0f, true));
        g.setColour (col::text);
        g.drawText (name, head, Justification::centredLeft);
        g.setColour (on ? accent() : col::textDim);
        g.drawText (on ? String (cur, 1) + " dB" : String ("AV"), head, Justification::centredRight);

        r.removeFromTop (4.0f);
        const float zeroY = twoSided ? r.getCentreY() : r.getY();
        g.setColour (col::panelEdge.withAlpha (0.6f));
        g.drawHorizontalLine (roundToInt (zeroY), r.getX(), r.getRight());
        g.setFont (uiFont (9.0f));
        g.setColour (col::textDim);
        for (float d = 6.0f; d < range; d += 6.0f)
        {
            const float y = twoSided ? r.getCentreY() + d / range * r.getHeight() * 0.5f : r.getY() + d / range * r.getHeight();
            g.setColour (col::panelEdge.withAlpha (0.3f));
            g.drawHorizontalLine (roundToInt (y), r.getX(), r.getRight());
            g.setColour (col::textDim);
            g.drawText ("-" + String (roundToInt (d)), Rectangle<float> (r.getRight() - 22.0f, y - 6.0f, 22.0f, 12.0f), Justification::centredRight);
        }

        Path p;
        const int N = (int) hist.size();
        for (int i = 0; i < N; ++i)
        {
            const float val = hist[(size_t) ((write + i) % N)];
            const float x = r.getX() + r.getWidth() * (float) i / (float) (N - 1);
            const float y = twoSided ? r.getCentreY() - jlimit (-range, range, val) / range * r.getHeight() * 0.5f
                                     : r.getY() + jlimit (0.0f, range, -val) / range * r.getHeight();
            if (i == 0) p.startNewSubPath (x, zeroY);
            p.lineTo (x, y);
        }
        p.lineTo (r.getRight(), zeroY);
        p.closeSubPath();
        g.setColour (accent().withAlpha (0.25f));
        g.fillPath (p);
        g.setColour (accent());
        g.strokePath (p, PathStrokeType (1.2f));
    }

    //==========================================================================
    void PitchDisplay::refresh()
    {
        Pt p;
        p.voiced = proc.pitch.dispVoiced.load() && (proc.isModuleOn (ModPitch) || proc.isModuleOn (ModHarmony));
        p.in = proc.pitch.dispMidiIn.load();
        p.out = proc.pitch.dispMidiOut.load();
        hist[(size_t) write] = p;
        write = (write + 1) % (int) hist.size();
        if (p.voiced) centre += 0.03f * (p.in - centre);
        repaint();
    }

    void PitchDisplay::paint (Graphics& g)
    {
        auto full = getLocalBounds().toFloat();
        sbaudio::drawWell (g, full);
        auto r = full.reduced (10.0f, 8.0f);
        auto head = r.removeFromTop (16.0f);
        r.removeFromLeft (30.0f);

        const int key = roundToInt (proc.apvts.getRawParameterValue ("pt_key")->load());
        const int scaleIdx = roundToInt (proc.apvts.getRawParameterValue ("pt_scale")->load());
        Scale sc; sc.set (key, scaleIdx);
        const float span = 14.0f;
        const float lo = centre - span * 0.5f;
        auto yOf = [&] (float m) { return r.getBottom() - (m - lo) / span * r.getHeight(); };

        g.setFont (uiFont (9.0f));
        for (int m = (int) std::floor (lo); m <= (int) std::ceil (lo + span); ++m)
        {
            const float y = yOf ((float) m);
            if (y < r.getY() - 1 || y > r.getBottom() + 1) continue;
            const bool inScale = sc.contains (m);
            if (inScale)
            {
                g.setColour (accent().withAlpha (0.06f));
                g.fillRect (Rectangle<float> (r.getX(), y - r.getHeight() / span * 0.5f, r.getWidth(), r.getHeight() / span));
            }
            g.setColour (col::panelEdge.withAlpha (inScale ? 0.6f : 0.25f));
            g.drawHorizontalLine (roundToInt (y), r.getX(), r.getRight());
            g.setColour (inScale ? col::text : col::textDim.withAlpha (0.6f));
            g.drawText (midiName ((float) m), Rectangle<float> (r.getX() - 30.0f, y - 6.0f, 28.0f, 12.0f), Justification::centredRight);
        }

        auto trace = [&] (bool corrected)
        {
            Path p; bool started = false;
            const int N = (int) hist.size();
            for (int i = 0; i < N; ++i)
            {
                const auto& pt = hist[(size_t) ((write + i) % N)];
                const float x = r.getX() + r.getWidth() * (float) i / (float) (N - 1);
                if (! pt.voiced) { started = false; continue; }
                const float y = yOf (corrected ? pt.out : pt.in);
                if (! started) { p.startNewSubPath (x, y); started = true; } else p.lineTo (x, y);
            }
            return p;
        };
        g.setColour (col::textDim.withAlpha (0.8f));
        g.strokePath (trace (false), PathStrokeType (1.2f));
        g.setColour (accent());
        g.strokePath (trace (true), PathStrokeType (2.0f));

        const auto& last = hist[(size_t) ((write - 1 + (int) hist.size()) % (int) hist.size())];
        g.setFont (uiFont (11.0f, true));
        g.setColour (col::text);
        g.drawText (String (CharPointer_UTF8 ("TONEHØYDE")), head, Justification::centredLeft);
        if (last.voiced)
        {
            const int note = (int) std::lround (last.in);
            const int cents = roundToInt ((last.in - (float) note) * 100.0f);
            g.setColour (accent());
            g.drawText (midiName (last.in) + "  " + (cents >= 0 ? "+" : "") + String (cents) + " cent  ->  " + midiName (last.out),
                        head, Justification::centredRight);
        }
        else
        {
            g.setColour (col::textDim);
            g.drawText ("-", head, Justification::centredRight);
        }
    }

    //==========================================================================
    void BandBars::refresh()
    {
        out.update (proc.outRing, proc.getRate());
        const int n = unmask ? Unmask::numBands : Stabilizer::numBands;
        shown.resize ((size_t) n);
        for (int k = 0; k < n; ++k)
        {
            const float v = unmask ? proc.unmask.lift[(size_t) k].load() : proc.stabilizer.reduction[(size_t) k].load();
            shown[(size_t) k] += 0.4f * (v - shown[(size_t) k]);
        }
        repaint();
    }

    void BandBars::paint (Graphics& g)
    {
        auto full = getLocalBounds().toFloat();
        sbaudio::drawWell (g, full);
        auto r = full.reduced (10.0f, 8.0f);
        auto head = r.removeFromTop (16.0f);
        drawFreqGrid (g, r, 0.0f, 0.0f, 0.0f);
        g.setColour (col::textDim.withAlpha (0.18f));
        g.fillPath (spectrumPath (out, r, -10.0f, -100.0f, true));

        const int n = (int) shown.size();
        const float maxDb = unmask ? 9.0f : 12.0f;
        for (int k = 0; k < n; ++k)
        {
            const float f = unmask ? proc.unmask.bandFreq (k) : proc.stabilizer.bandFreq (k);
            const float x = freqToX (f, r);
            const float w = r.getWidth() / (float) n * 0.55f;
            const float h = jlimit (0.0f, 1.0f, shown[(size_t) k] / maxDb) * r.getHeight() * 0.9f;
            g.setColour ((unmask ? accent2() : accent()).withAlpha (0.85f));
            if (unmask) g.fillRoundedRectangle (x - w * 0.5f, r.getBottom() - h, w, h, 2.0f);
            else        g.fillRoundedRectangle (x - w * 0.5f, r.getY(), w, h, 2.0f);
        }
        g.setFont (uiFont (11.0f, true));
        g.setColour (col::text);
        g.drawText (String (CharPointer_UTF8 (unmask ? "LØFT PER BÅND" : "DEMPING PER BÅND")), head, Justification::centredLeft);
        if (unmask && ! proc.hasSidechainSignal())
        {
            g.setColour (accent2());
            g.setFont (uiFont (10.5f));
            g.drawText (String (CharPointer_UTF8 ("Ingen musikk på sidekjeden – velg et spor under «Side Chain» øverst i plugin-vinduet i Logic.")),
                        head, Justification::centredRight);
        }
    }

    //==========================================================================
    void SatCurve::refresh()
    {
        const int m = roundToInt (proc.apvts.getRawParameterValue ("sa_mode")->load());
        const float d = proc.apvts.getRawParameterValue ("sa_drive")->load();
        const float h = proc.saturation.heat.load();
        if (m != mode || std::abs (d - drive) > 0.01f || std::abs (h - heat) > 0.005f) { mode = m; drive = d; heat = h; repaint(); }
    }

    void SatCurve::paint (Graphics& g)
    {
        auto full = getLocalBounds().toFloat();
        sbaudio::drawWell (g, full);
        auto r = full.reduced (10.0f, 8.0f);
        auto head = r.removeFromTop (16.0f);
        g.setFont (uiFont (11.0f, true));
        g.setColour (col::text);
        g.drawText ("KURVE", head, Justification::centredLeft);
        g.setColour (accent());
        g.drawText (String (CharPointer_UTF8 ("varme ")) + String (roundToInt (heat * 100.0f)) + " %", head, Justification::centredRight);

        auto plotR = r.reduced (4.0f).withSizeKeepingCentre (jmin (r.getWidth(), r.getHeight() * 1.6f), r.getHeight() - 8.0f);
        g.setColour (col::panelEdge.withAlpha (0.6f));
        g.drawHorizontalLine (roundToInt (plotR.getCentreY()), plotR.getX(), plotR.getRight());
        g.drawVerticalLine (roundToInt (plotR.getCentreX()), plotR.getY(), plotR.getBottom());
        g.setColour (col::textDim.withAlpha (0.35f));
        g.drawLine (plotR.getX(), plotR.getBottom(), plotR.getRight(), plotR.getY());

        const float k = dbToGain (drive) * 1.5f;
        Path p;
        for (int i = 0; i <= 200; ++i)
        {
            const float x = -1.0f + 2.0f * (float) i / 200.0f;   // +-1 = -6 dBFS peak range
            const float u = x * 0.5f;
            const float y = Saturation::curve (mode, u * k) / k / 0.5f;
            const float px = plotR.getCentreX() + x * plotR.getWidth() * 0.5f;
            const float py = plotR.getCentreY() - jlimit (-1.2f, 1.2f, y) * plotR.getHeight() * 0.5f;
            if (i == 0) p.startNewSubPath (px, py); else p.lineTo (px, py);
        }
        if (heat > 0.01f) { g.setColour (accent().withAlpha (jmin (0.5f, heat * 2.0f))); g.strokePath (p, PathStrokeType (7.0f)); }
        g.setColour (accent());
        g.strokePath (p, PathStrokeType (2.0f));
    }
}
