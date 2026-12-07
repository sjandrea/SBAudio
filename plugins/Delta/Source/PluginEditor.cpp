#include "PluginEditor.h"

using namespace juce;
using namespace delta;
namespace col = sbaudio::colours;
using sbaudio::uiFont;

namespace
{
    const Colour deltaCol  { 0xff5fd4ff };   // river blue
    const Colour deltaCol2 { 0xffb48cff };

    void drawWell (Graphics& g, Rectangle<float> r, float radius = 6.0f)
    {
        g.setColour (col::well);
        g.fillRoundedRectangle (r, radius);
        g.setColour (col::panelEdge);
        g.drawRoundedRectangle (r.reduced (0.5f), radius, 1.0f);
    }

    void drawPanel (Graphics& g, Rectangle<float> r)
    {
        g.setColour (col::panel);
        g.fillRoundedRectangle (r, 8.0f);
        g.setColour (col::panelEdge);
        g.drawRoundedRectangle (r.reduced (0.5f), 8.0f, 1.0f);
    }

    String timeText (double s, bool tenths = true)
    {
        if (s < 0.0) s = 0.0;
        const int m = (int) (s / 60.0);
        const double rest = s - m * 60.0;
        return String (m) + ":" + (rest < 10.0 ? "0" : "") + String (rest, tenths ? 1 : 0);
    }

    void styleToggle (TextButton& b, Colour on)
    {
        b.setClickingTogglesState (false);
        b.setColour (TextButton::buttonOnColourId, on);
        b.setColour (TextButton::textColourOnId, col::bg);
    }
}

namespace deltaui
{
    //==========================================================================
    StemLane::StemLane (DeltaProcessor& p, ViewState& v, int s) : stem (s), proc (p), view (v)
    {
        const Colour c (stemInfo (stem).colour);
        styleToggle (muteBtn, col::red);
        styleToggle (soloBtn, col::amber);
        muteBtn.setClickingTogglesState (true);
        soloBtn.setClickingTogglesState (true);
        muteBtn.setTooltip (u8 ("Demp stemmen (M)"));
        soloBtn.setTooltip (u8 ("Spill bare denne (og andre med S)"));
        for (auto* b : { &muteBtn, &soloBtn }) addAndMakeVisible (b);

        level.setColour (Slider::trackColourId, c);
        level.setColour (Slider::backgroundColourId, col::well);
        level.setColour (Slider::thumbColourId, c.brighter (0.3f));
        level.setTooltip (u8 ("Nivå for stemmen. Dobbeltklikk = 0 dB, helt til venstre = av."));
        addAndMakeVisible (level);

        pan.setColour (Slider::rotarySliderFillColourId, c);
        pan.getProperties().set ("bipolar", true);
        pan.setTooltip (u8 ("Panorering. Dobbeltklikk = midten."));
        addAndMakeVisible (pan);

        levelText.setJustificationType (Justification::centredRight);
        levelText.setFont (uiFont (10.5f));
        levelText.setColour (Label::textColourId, col::textDim);
        levelText.setInterceptsMouseClicks (false, false);
        addAndMakeVisible (levelText);

        levelAtt = std::make_unique<AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, ParamIDs::level (stem), level);
        panAtt = std::make_unique<AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, ParamIDs::pan (stem), pan);
        muteAtt = std::make_unique<AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, ParamIDs::mute (stem), muteBtn);
        soloAtt = std::make_unique<AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, ParamIDs::solo (stem), soloBtn);
        level.setDoubleClickReturnValue (true, 0.0);
        pan.setDoubleClickReturnValue (true, 0.0);
        level.onValueChange = [this]
        {
            const double v = level.getValue();
            levelText.setText (v <= -59.95 ? String ("av") : (v > 0.05 ? "+" : "") + String (v, 1) + " dB", dontSendNotification);
        };
        level.onValueChange();
    }

    bool StemLane::hasAudio() const
    {
        return view.session != nullptr && view.session->readers[(size_t) stem] != nullptr
            && (view.session->analysis == nullptr || view.session->analysis->present[(size_t) stem]);
    }

    Rectangle<int> StemLane::dragHandle() const
    {
        auto r = controlArea().reduced (6, 0);
        return r.removeFromRight (34).withSizeKeepingCentre (30, jmin (30, getHeight() - 10));
    }

    std::array<int, 5> StemLane::columns() const
    {
        return { muteBtn.getBounds().getCentreX(), soloBtn.getBounds().getCentreX(), level.getBounds().getCentreX(),
                 pan.getBounds().getCentreX(), dragHandle().getCentreX() };
    }

    void StemLane::resized()
    {
        auto r = controlArea().reduced (6, 0);
        r.removeFromLeft (96);      // colour + name
        r.removeFromRight (40);     // drag handle
        const int h = jmin (24, getHeight() - 12);
        auto row = r.withSizeKeepingCentre (r.getWidth(), h);
        muteBtn.setBounds (row.removeFromLeft (26));
        row.removeFromLeft (4);
        soloBtn.setBounds (row.removeFromLeft (26));
        row.removeFromLeft (8);
        pan.setBounds (row.removeFromRight (h + 6).withSizeKeepingCentre (h + 6, h + 6));
        row.removeFromRight (4);
        levelText.setBounds (row.removeFromRight (50));
        level.setBounds (row);
    }

    void StemLane::setMeter (float peak)
    {
        const float m = jmax (peak, meter * 0.85f);
        if (std::abs (m - meter) > 0.002f)
        {
            meter = m;
            repaint (controlArea().removeFromLeft (8));
        }
    }

    Rectangle<int> StemLane::playheadStrip (double t) const
    {
        const auto w = waveArea().reduced (1);
        const double dur = view.duration();
        const int x = w.getX() + (int) (w.getWidth() * (dur > 0.0 ? jlimit (0.0, 1.0, t / dur) : 0.0));
        return { x - 3, w.getY(), 6, w.getHeight() };
    }

    double StemLane::xToSeconds (int x) const
    {
        const auto w = waveArea();
        return jlimit (0.0, 1.0, (double) (x - w.getX()) / jmax (1, w.getWidth())) * view.duration();
    }

    void StemLane::paint (Graphics& g)
    {
        const Colour c (stemInfo (stem).colour);
        const bool audio = hasAudio();
        auto ctrl = controlArea().toFloat();

        g.setColour (col::panel.brighter (0.03f));
        g.fillRoundedRectangle (ctrl, 6.0f);

        // colour strip doubles as meter
        auto strip = ctrl.removeFromLeft (6.0f).reduced (0.0f, 2.0f);
        g.setColour (c.withAlpha (0.25f));
        g.fillRoundedRectangle (strip, 2.0f);
        const float mh = strip.getHeight() * jlimit (0.0f, 1.0f, std::sqrt (meter));
        g.setColour (c);
        g.fillRoundedRectangle (strip.withTop (strip.getBottom() - mh), 2.0f);

        g.setColour (audio ? c : col::textDim);
        g.setFont (uiFont (14.0f, true));
        g.drawText (u8 (stemInfo (stem).name), Rectangle<float> (ctrl.getX() + 8.0f, ctrl.getY(), 84.0f, ctrl.getHeight()),
                    Justification::centredLeft);
        if (view.session != nullptr && ! audio)
        {
            g.setFont (uiFont (9.5f));
            g.setColour (col::textDim);
            g.drawText ("(tom)", Rectangle<float> (ctrl.getX() + 8.0f, ctrl.getCentreY() + 6.0f, 84.0f, 14.0f), Justification::centredLeft);
        }

        // drag handle: drag the stem file into Logic
        if (audio)
        {
            auto h = dragHandle().toFloat();
            g.setColour (col::well);
            g.fillRoundedRectangle (h, 5.0f);
            g.setColour (c.withAlpha (0.8f));
            g.drawRoundedRectangle (h.reduced (0.5f), 5.0f, 1.0f);
            Path arrow;
            const auto cx = h.getCentreX(), cy = h.getCentreY();
            arrow.startNewSubPath (cx - 6.0f, cy + 5.0f);
            arrow.lineTo (cx + 5.0f, cy - 6.0f);
            arrow.startNewSubPath (cx - 1.0f, cy - 6.0f);
            arrow.lineTo (cx + 5.0f, cy - 6.0f);
            arrow.lineTo (cx + 5.0f, cy);
            g.strokePath (arrow, PathStrokeType (1.6f, PathStrokeType::curved, PathStrokeType::rounded));
        }

        // waveform / spectrogram
        auto w = waveArea().toFloat();
        drawWell (g, w, 5.0f);
        if (view.session == nullptr || view.session->analysis == nullptr)
            return;
        const auto& a = *view.session->analysis;
        auto inner = w.reduced (1.0f);

        bool anySolo = false;
        for (int i = 0; i < numStems; ++i) anySolo = anySolo || proc.apvts.getRawParameterValue (ParamIDs::solo (i))->load() > 0.5f;
        const bool audible = proc.apvts.getRawParameterValue (ParamIDs::mute (stem))->load() < 0.5f
                          && (! anySolo || proc.apvts.getRawParameterValue (ParamIDs::solo (stem))->load() > 0.5f);
        const float alpha = audible ? 1.0f : 0.3f;

        if (audio && view.spectrum && view.spectra[(size_t) stem].isValid())
        {
            g.setOpacity (alpha);
            g.drawImage (view.spectra[(size_t) stem], inner, RectanglePlacement::stretchToFit);
            g.setOpacity (1.0f);
        }
        else if (audio)
        {
            const auto& mn = a.peakMin[(size_t) stem];
            const auto& mx = a.peakMax[(size_t) stem];
            float peak = 1.0e-3f;
            for (size_t i = 0; i < mx.size(); ++i) peak = jmax (peak, mx[i], -mn[i]);
            const float scale = jmin (1.0f / peak, 4.0f) * 0.92f;   // normalised view, quiet stems still readable
            const float cy = inner.getCentreY(), hh = inner.getHeight() * 0.5f;
            Path p;
            const int W = (int) inner.getWidth();
            // only the columns inside the clip (the playhead repaints a narrow strip 30 times a second)
            const auto clip = g.getClipBounds();
            const int xa = jlimit (0, W, clip.getX() - (int) inner.getX() - 1);
            const int xb = jlimit (0, W, clip.getRight() - (int) inner.getX() + 1);
            for (int x = xa; x < xb; ++x)
            {
                const size_t b0 = (size_t) x * mx.size() / (size_t) W, b1 = jmax (b0 + 1, (size_t) (x + 1) * mx.size() / (size_t) W);
                float lo = 0.0f, hi = 0.0f;
                for (size_t b = b0; b < b1 && b < mx.size(); ++b) { lo = jmin (lo, mn[b]); hi = jmax (hi, mx[b]); }
                p.addRectangle (inner.getX() + (float) x, cy - hi * scale * hh, 1.0f, jmax (1.0f, (hi - lo) * scale * hh));
            }
            g.setColour (c.withAlpha (0.85f * alpha));
            g.fillPath (p);
        }

        const double dur = view.duration();
        if (dur <= 0.0)
            return;
        auto xOf = [&] (double t) { return inner.getX() + inner.getWidth() * (float) jlimit (0.0, 1.0, t / dur); };

        if (view.loop.getLength() > 0.01)
        {
            const float x0 = xOf (view.loop.getStart()), x1 = xOf (view.loop.getEnd());
            g.setColour ((view.loopOn ? col::amber : col::textDim).withAlpha (view.loopOn ? 0.16f : 0.08f));
            g.fillRect (Rectangle<float> (x0, inner.getY(), x1 - x0, inner.getHeight()));
            g.setColour ((view.loopOn ? col::amber : col::textDim).withAlpha (0.6f));
            g.drawVerticalLine ((int) x0, inner.getY(), inner.getBottom());
            g.drawVerticalLine ((int) x1, inner.getY(), inner.getBottom());
        }

        g.setColour (Colours::white.withAlpha (0.85f));
        g.fillRect (Rectangle<float> (xOf (view.position) - 0.75f, inner.getY(), 1.5f, inner.getHeight()));
    }

    void StemLane::mouseMove (const MouseEvent& e)
    {
        setMouseCursor (hasAudio() && dragHandle().contains (e.getPosition()) ? MouseCursor::DraggingHandCursor
                        : waveArea().contains (e.getPosition()) ? MouseCursor::IBeamCursor : MouseCursor::NormalCursor);
    }

    void StemLane::mouseDown (const MouseEvent& e)
    {
        dragStartX = -1;
        draggingLoop = draggingFile = false;
        if (hasAudio() && dragHandle().contains (e.getPosition()))
            draggingFile = true;
        else if (waveArea().contains (e.getPosition()) && view.session != nullptr)
            dragStartX = e.x;
    }

    void StemLane::mouseDrag (const MouseEvent& e)
    {
        if (draggingFile && e.getDistanceFromDragStart() > 4)
        {
            draggingFile = false;
            const auto f = view.session->stemFiles[(size_t) stem];
            if (f.existsAsFile())
            {
                view.session->markVersionInUse();
                DragAndDropContainer::performExternalDragDropOfFiles ({ f.getFullPathName() }, false, this);
            }
            return;
        }
        if (dragStartX >= 0 && std::abs (e.x - dragStartX) > 3)
        {
            draggingLoop = true;
            if (onLoop) onLoop (xToSeconds (dragStartX), xToSeconds (e.x));
        }
    }

    void StemLane::mouseUp (const MouseEvent& e)
    {
        if (dragStartX >= 0 && ! draggingLoop && onSeek)
            onSeek (xToSeconds (e.x));
        dragStartX = -1;
        draggingLoop = draggingFile = false;
    }

    //==========================================================================
    void EmptyState::paint (Graphics& g)
    {
        auto r = getLocalBounds().toFloat().reduced (2.0f);
        g.setColour (dragHover ? deltaCol.withAlpha (0.08f) : col::well);
        g.fillRoundedRectangle (r, 10.0f);
        Path border;
        border.addRoundedRectangle (r.reduced (1.0f), 10.0f);
        const float dash[] = { 6.0f, 5.0f };
        PathStrokeType (1.5f).createDashedStroke (border, border, dash, 2);
        g.setColour (dragHover ? deltaCol : col::panelEdge.brighter (0.2f));
        g.fillPath (border);

        auto t = r.reduced (40.0f, 30.0f);
        g.setColour (col::text);
        g.setFont (uiFont (22.0f, true));
        g.drawText (sourceText.isNotEmpty() ? sourceText : u8 ("Slipp en lydfil her"), t.removeFromTop (40.0f), Justification::centred);
        t.removeFromTop (14.0f);

        if (araMode)
        {
            g.setFont (uiFont (13.5f));
            g.setColour (col::textDim);
            g.drawText (u8 ("Delta leser regionene på sporet direkte fra Logic (ARA) og skiller dem automatisk."),
                        t.removeFromTop (26.0f), Justification::centred);
            g.drawText (u8 ("Flytter eller trimmer du regionene, lages stemmene på nytt."), t.removeFromTop (26.0f), Justification::centred);
            return;
        }
        const char* steps[] = {
            "1   Delta står klar til opptak: trykk play i Logic og spill gjennom sporet – eller slipp/åpne en lydfil.",
            "2   Når avspillingen stopper, skiller Delta lyden i vokal, trommer, bass, gitar, piano og resten.",
            "3   Miks stemmene, lag karaoke eller øvespor, dra stemmer rett inn i Logic, eller eksporter dem som WAV.",
        };
        g.setFont (uiFont (13.5f));
        g.setColour (col::textDim);
        for (auto* s : steps)
            g.drawText (u8 (s), t.removeFromTop (26.0f), Justification::centred);
    }
}

//==============================================================================
DeltaEditor::DeltaEditor (DeltaProcessor& p)
    : AudioProcessorEditor (&p),
     #if JucePlugin_Enable_ARA
      AudioProcessorEditorARAExtension (&p),
     #endif
      proc (p), presetBar (*p.presets)
{
    setLookAndFeel (&lnf);
    addAndMakeVisible (content);

    content.addAndMakeVisible (presetBar);
    presetBar.attachOverlayTo (content);

    captureBtn.setTooltip (u8 ("Tar opp det som spilles på sporet mens Logic spiller (som Melodyne). "
                               "Når avspillingen stopper, skilles opptaket automatisk og spilles av på samme sted i tidslinjen."));
    openBtn.setButtonText (u8 ("ÅPNE FIL …"));
    openBtn.setTooltip (u8 ("Åpne en lydfil (WAV, AIFF, FLAC, MP3, M4A). Du kan også slippe filen rett på vinduet."));
    separateBtn.setTooltip (u8 ("Skill lyden i stemmer med den nevrale modellen."));
    styleToggle (captureBtn, col::red);
    separateBtn.setColour (TextButton::buttonColourId, deltaCol.withAlpha (0.25f));
    separateBtn.setColour (TextButton::textColourOffId, col::text);
    cancelBtn.setTooltip (u8 ("Avbryt jobben som pågår."));
    toolsBtn.setTooltip (u8 ("Flere valg"));
    for (auto* b : { &captureBtn, &openBtn, &separateBtn, &cancelBtn, &toolsBtn })
        content.addAndMakeVisible (b);

    captureBtn.onClick = [this]
    {
        if (proc.isCapturing())
        {
            if (proc.getCapturedSeconds() <= 0.0) proc.cancelCapture();
            else proc.stopCapture (true);
        }
        else proc.startCapture();
        updateButtons();
    };
    openBtn.onClick = [this] { chooseFile(); };
    separateBtn.onClick = [this]
    {
        if (proc.isCapturing()) proc.stopCapture (true);
        else proc.separate();
    };
    cancelBtn.onClick = [this] { proc.cancelJob(); };
    toolsBtn.onClick = [this] { showToolsMenu(); };

    qualityBox.addItem ("Rask", 1);
    qualityBox.addItem (u8 ("Høy"), 2);
    qualityBox.addItem ("Maks", 3);
    qualityBox.setTooltip (u8 ("Hvor mye segmentene overlapper (flere snitt = jevnere overganger). "
                               "Rask: 2 (en låt på 4 min tar rundt 2 minutter på M1 Pro). Høy: 3 (ca. 1,5 ganger så lang tid). "
                               "Maks: 6 (ca. 3 ganger så lang tid). På macOS 13–14 brukes den eldre Demucs-modellen."));
    refineBox.addItem ("Av", 1);
    refineBox.addItem ("Myk", 2);
    refineBox.addItem ("Sterk", 3);
    refineBox.setTooltip (u8 ("Av: rå lyd fra modellen. Myk (anbefalt): beholder lyden fra modellen og fordeler det som mangler, så "
                              "stemmene til sammen blir nøyaktig originalen. Sterk: kutter mer lekkasje mellom stemmene, men kan gi "
                              "«undervannslyd»."));
    splitToggle.setButtonText (u8 ("Del vokal i lead og kor"));
    splitToggle.setTooltip (u8 ("Skiller vokalen i en sentrert lead og et kor (det som ligger bredt i stereobildet). "
                                "Fungerer best når koret er panorert ut til sidene."));
    leadWidth.setRange (0.0, 1.0, 0.01);
    leadWidth.setColour (Slider::trackColourId, Colour (stemInfo (vocals).colour));
    leadWidth.setColour (Slider::backgroundColourId, col::well);
    leadWidth.setTooltip (u8 ("Hvor strengt «midten» tolkes for lead: til høyre = smalere lead, mer går til koret."));
    for (auto* c : std::initializer_list<Component*> { &qualityBox, &refineBox, &splitToggle, &leadWidth })
        content.addAndMakeVisible (c);

    const auto rs = proc.getRenderSettings();
    qualityBox.setSelectedId (rs.quality + 1, dontSendNotification);
    refineBox.setSelectedId (rs.refine + 1, dontSendNotification);
    splitToggle.setToggleState (rs.splitVocals, dontSendNotification);
    leadWidth.setValue (rs.leadWidth, dontSendNotification);
    instruments = rs.instruments;
    for (int st = 0; st < numStems; ++st)
    {
        auto* b = instrumentBtns.add (new TextButton (u8 (stemInfo (st).name)));
        if (st == backing) continue;   // follows Vokal (lead/kor split)
        styleToggle (*b, Colour (stemInfo (st).colour));
        b->setTooltip (u8 ("Er ") + u8 (stemInfo (st).name).toLowerCase()
                       + u8 (" med i låta? Slå av instrumenter som ikke finnes – det modellen ellers ville lagt der, "
                             "fordeles på instrumentene som er valgt. Kan endres etter skilling (tar noen sekunder)."));
        b->onClick = [this, st]
        {
            const int next = instruments ^ (1 << st);
            if ((next & allInstruments) == 0) return;   // at least one instrument
            instruments = next;
            pushSettings();
        };
        content.addAndMakeVisible (b);
    }
    qualityBox.onChange = [this] { pushSettings(); };
    refineBox.onChange = [this] { pushSettings(); };
    splitToggle.onClick = [this] { pushSettings(); };
    leadWidth.onDragEnd = [this] { pushSettings(); };

    for (int s = 0; s < numStems; ++s)
    {
        auto* lane = lanes.add (new deltaui::StemLane (proc, view, s));
        lane->onSeek = [this] (double t) { proc.seek (t); proc.setLoop (0, 0, false); };
        lane->onLoop = [this] (double a, double b) { proc.setLoop (a, b, true); proc.seek (jmin (a, b)); };
        content.addAndMakeVisible (lane);
    }
    content.addAndMakeVisible (empty);

    // footer
    styleToggle (playBtn, deltaCol);
    styleToggle (loopBtn, col::amber);
    styleToggle (viewWave, deltaCol);
    styleToggle (viewSpec, deltaCol);
    styleToggle (listenStems, deltaCol);
    styleToggle (listenOrig, col::amber);
    viewWave.setButtonText (u8 ("BØLGE"));
    viewSpec.setComponentID ("viewSpec");
    exportBtn.setButtonText (u8 ("EKSPORTER …"));
    playBtn.setTooltip (u8 ("Spill av stemmene i Delta når Logic står stille (mellomrom styrer Logic). Sporet må være valgt i Logic."));
    loopBtn.setTooltip (u8 ("Loop: dra over et spor for å velge område."));
    listenOrig.setTooltip (u8 ("Lytt til originalen (A/B) – mikseren omgås."));
    exportBtn.setTooltip (u8 ("Lagre stemmene som WAV (32-bit float) og eventuelt miksen slik den står nå."));
    styleToggle (logicBtn, deltaCol);
    styleToggle (muteTrackBtn, col::red);
    muteTrackBtn.setButtonText (u8 ("DEMP SPORET"));
    logicBtn.setTooltip (u8 ("Legg stemmene ut på egne spor i Logic: klikk for å lage sporene, dra så knappen til starten av "
                             "takt 1 i Logic og velg «Lag nye spor». Filene starter ved takt 1, så stemmene havner der opptaket var. "
                             "Originalsporet (sporet Delta står på) dempes når du har dratt dem ut."));
    muteTrackBtn.setTooltip (u8 ("Demp sporet Delta står på (originalen), f.eks. når stemmene ligger på egne spor i Logic. "
                                 "Delta tar fortsatt opp fra sporet."));
    for (auto* b : { &playBtn, &loopBtn, &viewWave, &viewSpec, &listenStems, &listenOrig, &exportBtn, &muteTrackBtn })
        content.addAndMakeVisible (b);
    content.addAndMakeVisible (logicBtn);
    logicBtn.files = [this] { return proc.getLogicTrackFiles(); };
    logicBtn.onClick = [this]
    {
        if (logicBtn.consumeDrag())
            return;   // the end of a drag, not a click
        if (proc.getLogicTrackFiles().isEmpty())
            proc.prepareLogicTracks();
        else
            AlertWindow::showAsync (MessageBoxOptions::makeOptionsOk (MessageBoxIconType::InfoIcon, u8 ("Stemmene er klare"),
                u8 ("Dra knappen «↗ DRA TIL TAKT 1» inn på tidslinjen i Logic og slipp den nøyaktig på takt 1. "
                    "Velg «Create new tracks» hvis Logic spør. Hver stemme får sitt eget spor på samme sted som "
                    "originalen, og Delta demper originalsporet.\n\n"
                    "Starter regionene ikke på 1 1 1 1: la dem være markert og velg Edit › Move › To Recorded Position "
                    "(filene har tidsstempel for prosjektstart 01:00:00:00)."), "OK", this), nullptr);
    };
    logicBtn.onDragEnded = [this] (bool dropped)
    {
        if (dropped)
        {
            proc.setTrackMuted (true);   // the stems now play from their own tracks
            proc.setStatus (u8 ("Stemmene er lagt ut på egne spor – originalsporet er dempet (DEMP SPORET)."), 0.0f);
        }
        updateButtons();
    };
    muteTrackBtn.onClick = [this] { proc.setTrackMuted (! proc.isTrackMuted()); updateButtons(); };

    playBtn.onClick = [this] { proc.setPreviewPlaying (! proc.isPreviewPlaying()); };
    loopBtn.onClick = [this]
    {
        auto l = proc.getLoop();
        if (l.getLength() < 0.05 && view.session != nullptr)
            l = { proc.getPlayPositionSeconds(), jmin (view.duration(), proc.getPlayPositionSeconds() + 8.0) };
        proc.setLoop (l.getStart(), l.getEnd(), ! proc.isLoopOn());
    };
    viewWave.onClick = [this] { view.spectrum = false; for (auto* l : lanes) l->repaint(); updateButtons(); };
    viewSpec.onClick = [this] { view.spectrum = true; for (auto* l : lanes) l->repaint(); updateButtons(); };
    exportBtn.onClick = [this] { chooseExportFolder(); };

    listenAtt = std::make_unique<ParameterAttachment> (*proc.apvts.getParameter (ParamIDs::listen),
                                                       [this] (float) { updateButtons(); }, nullptr);
    listenStems.onClick = [this] { listenAtt->setValueAsCompleteGesture (0.0f); };
    listenOrig.onClick = [this] { listenAtt->setValueAsCompleteGesture (1.0f); };

    content.addAndMakeVisible (outputSlider);
    outputAtt = std::make_unique<AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, ParamIDs::output, outputSlider);
    outputSlider.setDoubleClickReturnValue (true, 0.0);
    outputSlider.setColour (Slider::trackColourId, deltaCol);
    outputSlider.setColour (Slider::backgroundColourId, col::well);
    outputSlider.setTooltip (u8 ("Utnivå for hele Delta. Dobbeltklikk = 0 dB."));
    outputSlider.onValueChange = [this] { content.repaint (footer); };

    proc.onSessionChanged = [this] { sessionChanged(); };

    setResizable (true, true);
    setResizeLimits (designW * 3 / 4, designH * 3 / 4, designW * 2, designH * 2);
    getConstrainer()->setFixedAspectRatio ((double) designW / (double) designH);
    setSize (designW, designH);

    sessionChanged();
    startTimerHz (30);
}

DeltaEditor::~DeltaEditor()
{
    proc.onSessionChanged = nullptr;
    setLookAndFeel (nullptr);
}

void DeltaEditor::paint (Graphics& g) { g.fillAll (col::bg); }

void DeltaEditor::resized()
{
    const float s = (float) getWidth() / (float) designW;
    content.setBounds (0, 0, designW, designH);
    content.setTransform (AffineTransform::scale (s));
    layoutContent();
}

void DeltaEditor::layoutContent()
{
    presetBar.setBounds (designW - 12 - 470, 14, 420, 28);
    toolsBtn.setBounds (designW - 12 - 40, 14, 40, 28);
    presetBar.getOverlay().setBounds (content.getLocalBounds());

    sourcePanel = { 12, 58, designW - 24, 126 };
    {
        auto r = sourcePanel.reduced (12, 12);
        auto top = r.removeFromTop (32);
        captureBtn.setBounds (top.removeFromLeft (170));
        top.removeFromLeft (8);
        openBtn.setBounds (top.removeFromLeft (120));
        top.removeFromLeft (16);
        separateBtn.setBounds (top.removeFromRight (150));
        top.removeFromRight (8);
        cancelBtn.setBounds (top.removeFromRight (90));
        top.removeFromRight (12);
        qualityBox.setBounds (top.removeFromRight (100));
        top.removeFromRight (70);   // "KVALITET" caption
        r.removeFromTop (10);
        auto bottom = r.removeFromTop (26);
        refineBox.setBounds (bottom.removeFromLeft (190).withTrimmedLeft (90));
        bottom.removeFromLeft (20);
        splitToggle.setBounds (bottom.removeFromLeft (190));
        leadWidth.setBounds (bottom.removeFromLeft (120).reduced (0, 4));
        r.removeFromTop (8);
        auto third = r.removeFromTop (26);
        third.removeFromLeft (90);   // "INSTRUMENTER" caption
        for (int st = 0; st < numStems; ++st)
        {
            if (st == backing) continue;
            instrumentBtns[st]->setBounds (third.removeFromLeft (84));
            third.removeFromLeft (6);
        }
    }

    footer = { 12, designH - 70, designW - 24, 58 };
    lanePanel = { 12, sourcePanel.getBottom() + 10, designW - 24, footer.getY() - sourcePanel.getBottom() - 20 };

    {
        auto r = lanePanel.reduced (10, 0).withTrimmedTop (28).withTrimmedBottom (10);
        empty.setBounds (r);
        RenderSettings shown = proc.getRenderSettings();
        if (view.session != nullptr) shown = view.session->settings;
        int rows = 0;
        for (int st = 0; st < numStems; ++st) rows += shown.hasStem (st) ? 1 : 0;
        rows = jmax (1, rows);
        const int gap = 6;
        const int h = jmin (110, (r.getHeight() - gap * (rows - 1)) / rows);
        int y = r.getY();
        for (auto* lane : lanes)
        {
            const bool show = shown.hasStem (lane->stem);
            lane->setVisible (show && view.session != nullptr);
            if (! show) continue;
            lane->setBounds (r.getX(), y, r.getWidth(), h);
            y += h + gap;
        }
    }

    {
        auto r = footer.reduced (10, 12);
        playBtn.setBounds (r.removeFromLeft (44));
        r.removeFromLeft (6);
        loopBtn.setBounds (r.removeFromLeft (64));
        r.removeFromLeft (230);  // time + tempo/key text
        outputSlider.setBounds (r.removeFromRight (100).withSizeKeepingCentre (100, 22).translated (0, 6));
        r.removeFromRight (14);
        exportBtn.setBounds (r.removeFromRight (112));
        r.removeFromRight (6);
        muteTrackBtn.setBounds (r.removeFromRight (96));
        r.removeFromRight (6);
        logicBtn.setBounds (r.removeFromRight (128));
        r.removeFromRight (12);
        listenOrig.setBounds (r.removeFromRight (78));
        listenStems.setBounds (r.removeFromRight (78));
        r.removeFromRight (12);
        viewSpec.setBounds (r.removeFromRight (80));
        viewWave.setBounds (r.removeFromRight (64));
    }
}

void DeltaEditor::paintContent (Graphics& g)
{
    g.fillAll (col::bg);

    // top bar
    ColourGradient grad (deltaCol, 20.0f, 0.0f, deltaCol2, 140.0f, 0.0f, false);
    sbaudio::drawBrandTitle (g, Rectangle<float> (16.0f, 6.0f, 360.0f, 46.0f), "Delta", "STEM SPLITTER", FillType (grad));

    // source panel
    drawPanel (g, sourcePanel.toFloat());
    g.setFont (uiFont (10.5f, true));
    g.setColour (col::textDim);
    g.drawText ("KVALITET", qualityBox.getBounds().translated (-72, 0).withWidth (66), Justification::centredRight);
    g.drawText ("FORFINING", refineBox.getBounds().translated (-90, 0).withWidth (84), Justification::centredRight);
    if (auto* first = instrumentBtns[vocals])
    {
        g.drawText ("INSTRUMENTER", first->getBounds().translated (-98, 0).withWidth (92), Justification::centredRight);
        g.setFont (uiFont (11.5f));
        g.drawText (u8 ("Slå av det som ikke er med – alt fordeles på de valgte."),
                    Rectangle<int> (instrumentBtns[other]->getRight() + 14, first->getY(), 420, first->getHeight()),
                    Justification::centredLeft);
        g.setFont (uiFont (10.5f, true));
    }

    // status / progress between the source buttons and the quality box
    auto info = Rectangle<int> (openBtn.getRight() + 16, sourcePanel.getY() + 12,
                                qualityBox.getX() - 80 - openBtn.getRight() - 24, 32);
    drawWell (g, info.toFloat(), 5.0f);
    if (lastBusy || lastStatus.progress > 0.0f)
    {
        auto bar = info.toFloat().reduced (2.0f);
        g.setColour (deltaCol.withAlpha (lastBusy ? 0.28f : 0.12f));
        g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * jlimit (0.0f, 1.0f, lastStatus.progress)), 4.0f);
    }
    g.setFont (uiFont (12.5f));
    g.setColour (lastStatus.error.isNotEmpty() ? col::red : col::text);
    const String line = lastStatus.error.isNotEmpty() ? lastStatus.error
                      : lastStatus.text.isNotEmpty() ? lastStatus.text : sourceLine;
    g.drawFittedText (line, info.reduced (10, 0), Justification::centredLeft, 2, 0.85f);

    // session facts on the right of the second row
    auto facts = Rectangle<int> (leadWidth.getRight() + 20, refineBox.getY(), sourcePanel.getRight() - 12 - leadWidth.getRight() - 20, 26);
    g.setFont (uiFont (12.0f));
    g.setColour (col::textDim);
    if (view.session != nullptr)
    {
        String f = view.session->sourceName + "   " + timeText (view.duration(), false);
        if (view.session->fromCapture)
            f << u8 ("   ·   starter ") << timeText ((double) view.session->timelineStart / view.session->sampleRate) << u8 (" i prosjektet");
        g.drawText (f, facts, Justification::centredRight);
    }

    // lanes
    drawPanel (g, lanePanel.toFloat());
    if (view.session != nullptr)
    {
        // time ruler
        auto ruler = lanePanel.reduced (10, 0).withTrimmedLeft (deltaui::StemLane::controlWidth + 8).withHeight (24).translated (0, 2);
        const double dur = view.duration();
        if (dur > 0.0)
        {
            const double step = dur > 600 ? 60 : dur > 240 ? 30 : dur > 90 ? 10 : dur > 30 ? 5 : 1;
            g.setFont (uiFont (9.5f));
            for (double t = 0; t <= dur; t += step)
            {
                const float x = (float) ruler.getX() + (float) ruler.getWidth() * (float) (t / dur);
                g.setColour (col::panelEdge.brighter (0.3f));
                g.drawVerticalLine ((int) x, (float) ruler.getBottom() - 6.0f, (float) ruler.getBottom());
                g.setColour (col::textDim);
                g.drawText (timeText (t, false), Rectangle<float> (x + 3.0f, (float) ruler.getY(), 50.0f, 16.0f), Justification::centredLeft);
            }
        }
        if (auto* first = lanes[0])
        {
            g.setFont (uiFont (9.5f, true));
            g.setColour (col::textDim);
            const auto cols = first->columns();
            const int y = lanePanel.getY() + 4, x0 = first->getX();
            g.drawText ("STEMME", Rectangle<int> (x0 + 14, y, 80, 18), Justification::centredLeft);
            const char* caps[] = { "M", "S", "NIVÅ", "PAN", "DRA UT" };
            for (int i = 0; i < 5; ++i)
                g.drawText (u8 (caps[i]), Rectangle<int> (x0 + cols[(size_t) i] - 40, y, 80, 18), Justification::centred);
        }
    }

    // footer
    drawPanel (g, footer.toFloat());
    auto t = Rectangle<int> (loopBtn.getRight() + 14, footer.getY() + 8, 220, footer.getHeight() - 16);
    g.setFont (uiFont (17.0f, true));
    g.setColour (col::text);
    g.drawText (timeText (view.position) + " / " + timeText (view.duration()), t.removeFromTop (22), Justification::centredLeft);
    g.setFont (uiFont (9.5f, true));
    g.setColour (col::textDim);
    g.drawText ("UT  " + outputSlider.getTextFromValue (outputSlider.getValue()),
                outputSlider.getBounds().translated (0, -17).withHeight (14), Justification::centred);

    g.setFont (uiFont (11.5f));
    String facts2 = "Tempo  ";
    const auto* an = view.session != nullptr ? view.session->analysis.get() : nullptr;
    facts2 << (an != nullptr && an->bpm > 0.0f ? String (roundToInt (an->bpm)) + " BPM" : String (u8 ("–")));
    facts2 << "      Toneart  " << (an != nullptr ? Analysis::keyName (an->key) : String (u8 ("–")));
    g.drawText (facts2, t, Justification::centredLeft);
}

void DeltaEditor::sessionChanged()
{
    view.session = proc.getSession();
    buildSpectra();
    const auto pending = proc.getPendingSourceName();
    if (proc.isAraMode())
    {
        const int regions = proc.getAraRegionCount();
        sourceLine = regions == 0 ? u8 ("ARA: ingen regioner på sporet ennå – Delta henter dem automatisk når de kommer.")
                   : proc.isAraSessionCurrent() ? u8 ("Klar. Delta følger regionene på sporet (ARA) – spill av i Logic.")
                   : view.session != nullptr ? u8 ("Regionene på sporet er endret – stemmene lages på nytt automatisk.")
                   : u8 ("Henter sporet fra Logic (ARA) og skiller automatisk …");
        empty.sourceText = regions == 0 ? u8 ("Ingen regioner på sporet") : u8 ("Henter sporet fra Logic …");
    }
    else
    {
        sourceLine = view.session != nullptr ? u8 ("Klar. Spill av i Logic, eller trykk ▶ for å lytte her.")
                   : pending.isNotEmpty() ? u8 ("Klar til å skille: ") + pending + u8 (" – trykk SKILL.")
                   : u8 ("Ta opp fra sporet med FANG OPP, eller åpne/slipp en lydfil.");
        empty.sourceText = pending.isNotEmpty() ? pending : String();
    }
    empty.araMode = proc.isAraMode();
    empty.setVisible (view.session == nullptr);
    layoutContent();
    for (auto* l : lanes) l->repaint();
    updateButtons();
    content.repaint();
}

void DeltaEditor::buildSpectra()
{
    for (auto& img : view.spectra) img = {};
    if (view.session == nullptr || view.session->analysis == nullptr)
        return;
    const auto& a = *view.session->analysis;
    for (int s = 0; s < numStems; ++s)
    {
        const auto& sp = a.spectro[(size_t) s];
        if (sp.size() != (size_t) Analysis::numBuckets * Analysis::numBands)
            continue;
        const Colour c (stemInfo (s).colour);
        Image img (Image::ARGB, Analysis::numBuckets, Analysis::numBands, true);
        Image::BitmapData bd (img, Image::BitmapData::writeOnly);
        for (int x = 0; x < Analysis::numBuckets; ++x)
            for (int y = 0; y < Analysis::numBands; ++y)
            {
                const float v = sp[(size_t) x * Analysis::numBands + (size_t) (Analysis::numBands - 1 - y)] / 255.0f;
                const float k = jlimit (0.0f, 1.0f, (v - 0.25f) / 0.75f);
                bd.setPixelColour (x, y, col::well.interpolatedWith (c, k).interpolatedWith (Colours::white, k * k * 0.5f));
            }
        view.spectra[(size_t) s] = img;
    }
}

void DeltaEditor::pushSettings()
{
    RenderSettings r;
    r.quality = qualityBox.getSelectedId() - 1;
    r.refine = refineBox.getSelectedId() - 1;
    r.splitVocals = splitToggle.getToggleState();
    r.leadWidth = (float) leadWidth.getValue();
    r.instruments = instruments;
    proc.setRenderSettings (r);
    updateButtons();
}

void DeltaEditor::updateButtons()
{
    const bool capturing = proc.isCapturing();
    captureBtn.setButtonText (! capturing ? u8 ("●  FANG OPP")
                              : proc.getCapturedSeconds() <= 0.0 ? u8 ("■  AVBRYT OPPTAK") : u8 ("■  STOPP OG SKILL"));
    captureBtn.setToggleState (capturing, dontSendNotification);
    const bool busy = lastBusy;
    const bool ara = proc.isAraMode();
    const bool canRedo = ! ara && view.session != nullptr && ! proc.hasPendingSource() && ! (capturing && proc.getCapturedSeconds() > 0.0);
    separateBtn.setEnabled (! busy && (ara ? proc.getAraRegionCount() > 0
                                            : (proc.hasPendingSource() || (capturing && proc.getCapturedSeconds() > 0.0) || canRedo)));
    separateBtn.setButtonText ((ara && view.session != nullptr) || canRedo ? u8 ("SKILL PÅ NYTT") : u8 ("SKILL"));
    cancelBtn.setEnabled (busy);
    const bool idleRecording = capturing && proc.getCapturedSeconds() <= 0.0;   // armed, nothing recorded yet
    openBtn.setEnabled (! busy && (! capturing || idleRecording) && ! ara);
    captureBtn.setEnabled ((! busy || capturing) && ! ara);
    captureBtn.setTooltip (ara ? u8 ("Ikke nødvendig her: Logic gir Delta regionene på sporet direkte (ARA).")
                               : u8 ("Tar opp det som spilles på sporet mens Logic spiller (som Melodyne). "
                                     "Når avspillingen stopper, skilles opptaket automatisk og spilles av på samme sted i tidslinjen."));
    leadWidth.setVisible (splitToggle.getToggleState());
    for (int st = 0; st < numStems; ++st)
        if (st != backing)
            instrumentBtns[st]->setToggleState ((instruments & (1 << st)) != 0, dontSendNotification);

    const bool has = view.session != nullptr;
    for (auto* b : { &playBtn, &loopBtn, &viewWave, &viewSpec, &listenStems, &listenOrig, &exportBtn })
        b->setEnabled (has);
    exportBtn.setEnabled (has && ! busy);
    const bool tracksReady = has && proc.hasLogicTracks();
    logicBtn.setEnabled (has && (! busy || tracksReady));
    logicBtn.setButtonText (tracksReady ? u8 ("↗ DRA TIL TAKT 1") : u8 ("↗ SPOR I LOGIC"));
    logicBtn.setToggleState (tracksReady, dontSendNotification);
    muteTrackBtn.setToggleState (proc.isTrackMuted(), dontSendNotification);
    playBtn.setButtonText (proc.isPreviewPlaying() ? u8 ("❚❚") : u8 ("▶"));
    playBtn.setToggleState (proc.isPreviewPlaying(), dontSendNotification);
    loopBtn.setToggleState (proc.isLoopOn(), dontSendNotification);
    viewWave.setToggleState (! view.spectrum, dontSendNotification);
    viewSpec.setToggleState (view.spectrum, dontSendNotification);
    const bool orig = proc.apvts.getRawParameterValue (ParamIDs::listen)->load() > 0.5f;
    listenStems.setToggleState (! orig, dontSendNotification);
    listenOrig.setToggleState (orig, dontSendNotification);
}

void DeltaEditor::timerCallback()
{
    const auto st = proc.getJobStatus();
    const bool changed = st.busy != lastBusy || st.text != lastStatus.text || st.error != lastStatus.error
                      || std::abs (st.progress - lastStatus.progress) > 0.002f;
    lastStatus = st;
    lastBusy = st.busy;
    if (proc.isCapturing())
    {
        const double secs = proc.getCapturedSeconds();
        lastStatus.text = secs <= 0.0 ? u8 ("● Klar til opptak: trykk play i Logic og spill gjennom sporet. Delta skiller når du stopper.")
                        : secs < 2.0  ? u8 ("● Tar opp: ") + String (secs, 1) + u8 (" s – spill litt lenger (minst 2 s) før du stopper.")
                                      : u8 ("● Tar opp: ") + String (secs, 1) + u8 (" s – stopp avspillingen i Logic for å skille.")
                                        + (proc.getPreSeparatedSeconds() > 0.0 ? u8 (" Skilt underveis: ") + String ((int) proc.getPreSeparatedSeconds()) + " s."
                                                                               : String());
        lastStatus.error.clear();
    }
    if (changed || proc.isCapturing())
    {
        updateButtons();
        content.repaint (sourcePanel);
    }

    const auto araState = std::make_tuple (proc.isAraMode(), proc.getAraRegionCount(), proc.isAraSessionCurrent());
    if (araState != lastAraState)
    {
        lastAraState = araState;
        sessionChanged();
    }

    const double pos = proc.getPlayPositionSeconds();
    const auto loop = proc.getLoop();
    const bool loopOn = proc.isLoopOn();
    if (std::abs (pos - view.position) > 1.0e-4 || loop != view.loop || loopOn != view.loopOn)
    {
        const bool onlyPlayhead = loop == view.loop && loopOn == view.loopOn;
        const double oldPos = view.position;
        view.position = pos;
        view.loop = loop;
        view.loopOn = loopOn;
        for (auto* l : lanes)
        {
            if (! l->isVisible()) continue;
            if (onlyPlayhead)
            {
                // the playhead moved: repaint where it was and where it is
                for (double t : { oldPos, pos })
                    l->repaint (l->playheadStrip (t));
            }
            else
                l->repaint (l->getLocalBounds().withTrimmedLeft (deltaui::StemLane::controlWidth));
        }
        content.repaint (footer);
        playBtn.setButtonText (proc.isPreviewPlaying() ? u8 ("❚❚") : u8 ("▶"));
        playBtn.setToggleState (proc.isPreviewPlaying(), dontSendNotification);
        loopBtn.setToggleState (loopOn, dontSendNotification);
    }
    for (auto* l : lanes)
        l->setMeter (proc.stemMeters[(size_t) l->stem].exchange (0.0f));

    // mute/solo (also from automation) change which lanes are drawn dimmed
    int audible = 0;
    for (int st = 0; st < numStems; ++st)
        audible |= (proc.apvts.getRawParameterValue (ParamIDs::mute (st))->load() > 0.5f ? 1 : 0) << st
                 | (proc.apvts.getRawParameterValue (ParamIDs::solo (st))->load() > 0.5f ? 1 : 0) << (st + numStems);
    if (audible != lastMuteSolo)
    {
        lastMuteSolo = audible;
        for (auto* l : lanes) l->repaint();
    }
}

//==============================================================================
bool DeltaEditor::isInterestedInFileDrag (const StringArray& files)
{
    if (proc.isAraMode())
        return false;
    for (auto& f : files)
        if (File (f).hasFileExtension ("wav;aif;aiff;flac;mp3;m4a;aac;caf;ogg"))
            return true;
    return false;
}

void DeltaEditor::fileDragEnter (const StringArray&, int, int) { empty.dragHover = true; empty.repaint(); }
void DeltaEditor::fileDragExit (const StringArray&)           { empty.dragHover = false; empty.repaint(); }

void DeltaEditor::filesDropped (const StringArray& files, int, int)
{
    empty.dragHover = false;
    empty.repaint();
    for (auto& f : files)
        if (File (f).hasFileExtension ("wav;aif;aiff;flac;mp3;m4a;aac;caf;ogg"))
        {
            proc.loadFile (File (f));
            break;
        }
}

void DeltaEditor::chooseFile()
{
    chooser = std::make_unique<FileChooser> (u8 ("Velg en lydfil å skille"),
                                             File::getSpecialLocation (File::userMusicDirectory),
                                             "*.wav;*.aif;*.aiff;*.flac;*.mp3;*.m4a;*.aac;*.caf;*.ogg");
    chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectFiles,
                          [this] (const FileChooser& fc)
                          {
                              if (fc.getResult().existsAsFile())
                                  proc.loadFile (fc.getResult());
                          });
}

void DeltaEditor::chooseExportFolder()
{
    PopupMenu m;
    m.addItem (1, u8 ("Eksporter stemmene …"));
    m.addItem (2, u8 ("Eksporter stemmene og miksen slik den står nå …"));
    m.showMenuAsync (PopupMenu::Options().withTargetComponent (exportBtn), [this] (int r)
    {
        if (r == 0) return;
        chooser = std::make_unique<FileChooser> (u8 ("Velg mappe for stemmene"),
                                                 File::getSpecialLocation (File::userMusicDirectory));
        chooser->launchAsync (FileBrowserComponent::openMode | FileBrowserComponent::canSelectDirectories,
                              [this, r] (const FileChooser& fc)
                              {
                                  auto dir = fc.getResult();
                                  if (dir != File() && view.session != nullptr)
                                      proc.exportStems (dir.getChildFile (File::createLegalFileName (view.session->sourceName)), r == 2);
                              });
    });
}

void DeltaEditor::showToolsMenu()
{
    PopupMenu m;
    m.addItem (1, u8 ("Vis stemmefilene i Finder"), view.session != nullptr);
    m.addItem (2, u8 ("Fjern stemmene fra denne pluginen"), view.session != nullptr);
    m.addSeparator();
    m.addItem (3, u8 ("Slett alle andre lagrede analyser …"));
    m.showMenuAsync (PopupMenu::Options().withTargetComponent (toolsBtn), [this] (int r)
    {
        if (r == 1 && view.session != nullptr)
        {
            auto f = view.session->stemFiles[vocals];
            (f.existsAsFile() ? f : view.session->dir).revealToUser();
        }
        else if (r == 2)
            proc.clearSession();
        else if (r == 3)
        {
            auto opts = MessageBoxOptions::makeOptionsOkCancel (MessageBoxIconType::WarningIcon, u8 ("Slette lagrede analyser?"),
                u8 ("Delta lagrer stemmene for hvert prosjekt i ~/Library/Application Support/SLOWHAND/Delta. "
                    "Alle unntatt den som er åpen her blir slettet. Andre Logic-prosjekter som bruker Delta må da skilles på nytt."),
                "Slett", "Avbryt", this);
            AlertWindow::showAsync (opts, [this] (int res) { if (res == 1) proc.deleteOtherSessions(); });
        }
    });
}
