#include "Ui.h"

using namespace juce;
namespace col = sbaudio::colours;
using sbaudio::uiFont;
using namespace galder;

namespace galderui
{
    namespace
    {
        String u8 (const char* s) { return String (CharPointer_UTF8 (s)); }

        /** "Stemme 2 nivå" -> "NIVÅ", "Bånd 3 frekvens" -> "FREKVENS". */
        String caption (const ParamSpec& s)
        {
            auto n = s.name;
            for (auto* pre : { "Stemme ", "Bånd " })
                if (n.startsWith (u8 (pre)))
                    n = n.fromFirstOccurrenceOf (u8 (pre), false, false).fromFirstOccurrenceOf (" ", false, false);
            return n.toUpperCase();
        }

        void styleToggle (TextButton& b, Colour c)
        {
            b.setClickingTogglesState (true);
            b.setColour (TextButton::buttonOnColourId, c);
            b.setColour (TextButton::textColourOnId, col::bg);
        }

        float moduleMeter (GalderProcessor& p, int m)
        {
            switch (m)
            {
                case ModBreath:   return p.breath.grDb.load();
                case ModPlosive:  return p.plosive.grDb.load();
                case ModGate:     return p.gate.grDb.load();
                case ModLevel:    return -std::abs (p.level.grDb.load());
                case ModStabilizer: { float mx = 0; for (auto& r : p.stabilizer.reduction) mx = std::max (mx, r.load()); return -mx; }
                case ModComp1:    return p.comp1.grDb.load();
                case ModComp2:    return p.comp2.grDb.load();
                case ModDeEss:    return p.deesser.grDb.load();
                case ModSerial:   return p.serial.grDb.load();
                case ModSaturation: return -p.saturation.heat.load() * 20.0f;
                case ModUnmask:   { float mx = 0; for (auto& r : p.unmask.lift) mx = std::max (mx, r.load()); return -mx; }
                case ModLimiter:  return p.limiter.grDb.load();
                default:          return 0.0f;
            }
        }

        void drawHeader (Graphics& g, Rectangle<int> box, int module)
        {
            auto r = box.toFloat();
            sbaudio::drawPanel (g, r);
            auto t = r.reduced (16.0f, 10.0f);
            const auto& info = moduleInfo (module);
            g.setColour (accent());
            g.setFont (uiFont (19.0f, true));
            g.drawText (u8 (info.name), t.removeFromTop (24.0f), Justification::centredLeft);
            g.setColour (col::textDim);
            g.setFont (uiFont (9.5f, true));
            g.drawText (info.shortName, Rectangle<float> (t.getX() + GlyphArrangement::getStringWidth (uiFont (19.0f, true), u8 (info.name)) + 10.0f,
                                                         r.getY() + 14.0f, 120.0f, 14.0f), Justification::centredLeft);
            g.setColour (col::text.withAlpha (0.85f));
            g.setFont (uiFont (11.5f));
            g.drawFittedText (u8 (info.about), t.toNearestInt().withTrimmedRight (110), Justification::topLeft, 2);
        }

        void setupPower (TextButton& power, std::unique_ptr<APVTS::ButtonAttachment>& att, GalderProcessor& proc, int module, Component& owner)
        {
            power.setButtonText (u8 ("PÅ"));
            styleToggle (power, accent());
            power.setTooltip (u8 ("Slår modulen av og på (ikonet i kjeden til venstre gjør det samme)."));
            owner.addAndMakeVisible (power);
            att = std::make_unique<APVTS::ButtonAttachment> (proc.apvts, onId (module), power);
        }
    }

    //==========================================================================
    ControlGrid::ControlGrid (GalderProcessor& p, const StringArray& ids, Colour colour, bool isCompact) : proc (p), compact (isCompact)
    {
        for (auto& id : ids)
        {
            const auto* s = findSpec (id);
            if (s == nullptr) continue;
            Item it; it.id = id; it.kind = s->kind;
            if (s->kind == Kind::Float)
            {
                auto k = std::make_unique<sbaudio::Knob> (caption (*s));
                k->slider.setColour (Slider::rotarySliderFillColourId, colour);
                k->slider.setTooltip (s->tip);
                if (s->min < 0.0f && s->max > 0.0f) k->slider.getProperties().set ("bipolar", true);
                sAtt.push_back (std::make_unique<APVTS::SliderAttachment> (proc.apvts, id, k->slider));
                if (auto* prm = proc.apvts.getParameter (id))
                    k->slider.setDoubleClickReturnValue (true, prm->convertFrom0to1 (prm->getDefaultValue()));
                it.comp = std::move (k);
            }
            else if (s->kind == Kind::Choice)
            {
                auto c = std::make_unique<ComboBox>();
                c->addItemList (s->choices, 1);
                c->setTooltip (s->tip);
                cAtt.push_back (std::make_unique<APVTS::ComboBoxAttachment> (proc.apvts, id, *c));
                auto l = std::make_unique<Label> (String(), caption (*s));
                l->setFont (uiFont (10.0f, true));
                l->setColour (Label::textColourId, col::textDim);
                l->setJustificationType (Justification::centred);
                l->attachToComponent (c.get(), false);
                addAndMakeVisible (*l);
                labels.push_back (std::move (l));
                it.comp = std::move (c);
            }
            else
            {
                auto b = std::make_unique<TextButton> (caption (*s));
                styleToggle (*b, colour);
                b->setTooltip (s->tip);
                bAtt.push_back (std::make_unique<APVTS::ButtonAttachment> (proc.apvts, id, *b));
                it.comp = std::move (b);
            }
            addAndMakeVisible (*it.comp);
            items.push_back (std::move (it));
        }
    }

    Point<int> ControlGrid::itemSize (Kind k) const
    {
        if (compact) return k == Kind::Float ? Point<int> (76, 86) : (k == Kind::Choice ? Point<int> (130, 86) : Point<int> (100, 86));
        return k == Kind::Float ? Point<int> (92, 108) : (k == Kind::Choice ? Point<int> (150, 108) : Point<int> (112, 108));
    }

    int ControlGrid::preferredHeight (int width) const
    {
        int x = 0, rowsUsed = 1;
        for (auto& it : items)
        {
            const auto sz = itemSize (it.kind);
            if (x + sz.x > width && x > 0) { x = 0; ++rowsUsed; }
            x += sz.x + 8;
        }
        return items.empty() ? 0 : rowsUsed * (itemSize (Kind::Float).y + 8);
    }

    void ControlGrid::resized()
    {
        // flow into rows, then centre each row
        std::vector<std::vector<size_t>> rowsIdx (1);
        int x = 0;
        for (size_t i = 0; i < items.size(); ++i)
        {
            const auto sz = itemSize (items[i].kind);
            if (x + sz.x > getWidth() && x > 0) { rowsIdx.emplace_back(); x = 0; }
            rowsIdx.back().push_back (i);
            x += sz.x + 8;
        }
        int y = 0;
        for (auto& row : rowsIdx)
        {
            int w = 0;
            for (auto i : row) w += itemSize (items[i].kind).x + 8;
            int cx = jmax (0, (getWidth() - (w - 8)) / 2);
            for (auto i : row)
            {
                const auto sz = itemSize (items[i].kind);
                auto cell = Rectangle<int> (cx, y, sz.x, sz.y);
                if (items[i].kind == Kind::Float) items[i].comp->setBounds (cell);
                else if (items[i].kind == Kind::Choice) items[i].comp->setBounds (cell.withSizeKeepingCentre (sz.x, 28).translated (0, 6));
                else items[i].comp->setBounds (cell.withSizeKeepingCentre (sz.x - 8, 30).translated (0, 6));
                cx += sz.x + 8;
            }
            y += itemSize (Kind::Float).y + 8;
        }
    }

    //==========================================================================
    std::vector<int> ModuleList::rows() const
    {
        std::vector<int> r { pageOverview, pageAssistant };
        for (auto m : proc.getChain())
        {
            r.push_back (m);
            if (m == ModPitch) r.push_back (ModHarmony);
        }
        r.push_back (ModLimiter);
        return r;
    }

    Rectangle<int> ModuleList::rowBounds (int index) const
    {
        if (index < 2) return { 8, 8 + index * 40, getWidth() - 16, 34 };
        const int top = 8 + 2 * 40 + 26;
        const int h = jmin (29, (getHeight() - top - 8) / jmax (1, (int) rows().size() - 2));
        return { 8, top + (index - 2) * h, getWidth() - 16, h - 2 };
    }

    int ModuleList::rowAt (int y) const
    {
        const auto r = rows();
        for (int i = 0; i < (int) r.size(); ++i)
            if (y >= rowBounds (i).getY() - 1 && y < rowBounds (i).getBottom() + 2) return i;
        return -1;
    }

    void ModuleList::paint (Graphics& g)
    {
        sbaudio::drawPanel (g, getLocalBounds().toFloat());
        const auto r = rows();
        for (int i = 0; i < (int) r.size(); ++i)
        {
            const int page = r[(size_t) i];
            auto b = rowBounds (i).toFloat();
            const bool sel = page == selected;
            if (i < 2)
            {
                g.setColour (sel ? accent() : col::panelEdge.withAlpha (hover == i ? 0.9f : 0.55f));
                g.fillRoundedRectangle (b, 6.0f);
                g.setColour (sel ? col::bg : col::text);
                g.setFont (uiFont (12.5f, true));
                g.drawText (page == pageOverview ? u8 ("OVERSIKT") : u8 ("✦  ASSISTENT"), b, Justification::centred);
                continue;
            }
            if (i == 2)
            {
                g.setColour (col::textDim);
                g.setFont (uiFont (9.5f, true));
                g.drawText (u8 ("KJEDE  ·  dra for å flytte"), Rectangle<float> (b.getX() + 4.0f, b.getY() - 20.0f, b.getWidth(), 14.0f), Justification::centredLeft);
            }
            const bool on = proc.isModuleOn (page);
            if (sel || hover == i)
            {
                g.setColour (sel ? accent().withAlpha (0.20f) : col::panelEdge.withAlpha (0.5f));
                g.fillRoundedRectangle (b, 4.0f);
            }
            if (dragged && i == dragRow) { g.setColour (accent().withAlpha (0.35f)); g.drawRoundedRectangle (b, 4.0f, 1.0f); }

            // power dot
            auto dot = dotBounds (i).toFloat().withSizeKeepingCentre (11.0f, 11.0f);
            g.setColour (on ? accent() : col::panelEdge);
            g.fillEllipse (dot);
            if (on) { g.setColour (accent().withAlpha (0.3f)); g.drawEllipse (dot.expanded (2.5f), 1.2f); }

            const bool child = page == ModHarmony;
            g.setColour (on ? col::text : col::textDim);
            g.setFont (uiFont (12.0f, sel));
            g.drawText ((child ? u8 ("↳ ") : String()) + u8 (moduleInfo (page).name), b.withTrimmedLeft (28.0f + (child ? 6.0f : 0.0f)).withTrimmedRight (40.0f),
                        Justification::centredLeft);

            // activity meter
            const float m = on ? moduleMeter (proc, page) : 0.0f;
            if (m < -0.1f)
            {
                auto bar = b.removeFromRight (36.0f).reduced (2.0f, b.getHeight() * 0.36f);
                g.setColour (col::well);
                g.fillRoundedRectangle (bar, 2.0f);
                g.setColour (accent2());
                g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * jlimit (0.0f, 1.0f, -m / 12.0f)), 2.0f);
            }
        }
        if (dragged && dragTarget >= 0)
        {
            const auto b = rowBounds (dragTarget);
            g.setColour (accent());
            g.fillRect (b.getX(), b.getY() - 2, b.getWidth(), 2);
        }
    }

    void ModuleList::mouseMove (const MouseEvent& e)
    {
        const int h = rowAt (e.y);
        if (h != hover) { hover = h; repaint(); }
    }

    void ModuleList::mouseDown (const MouseEvent& e)
    {
        dragged = false;
        dragRow = rowAt (e.y);
        dragTarget = -1;
        if (dragRow < 0) return;
        const int page = rows()[(size_t) dragRow];
        if (dragRow >= 2 && dotBounds (dragRow).contains (e.getPosition()))
        {
            proc.setParamPlain (onId (page), proc.isModuleOn (page) ? 0.0f : 1.0f);
            dragRow = -1;
            repaint();
        }
    }

    void ModuleList::mouseDrag (const MouseEvent& e)
    {
        if (dragRow < 2 || e.getDistanceFromDragStart() < 5) return;
        const int page = rows()[(size_t) dragRow];
        if (! isReorderable (page)) return;
        dragged = true;
        const auto r = rows();
        int t = rowAt (e.y);
        if (e.y > rowBounds ((int) r.size() - 1).getBottom()) t = (int) r.size() - 1;
        dragTarget = jlimit (2, (int) r.size() - 1, t < 0 ? (e.y < rowBounds (2).getY() ? 2 : (int) r.size() - 1) : t);
        if (e.y > rowBounds (dragTarget).getCentreY() && dragTarget < (int) r.size() - 1) ++dragTarget;
        repaint();
    }

    void ModuleList::mouseUp (const MouseEvent& e)
    {
        const auto r = rows();
        if (dragged && dragRow >= 2 && dragTarget >= 2)
        {
            const int moving = r[(size_t) dragRow];
            int before = r[(size_t) dragTarget];     // insert before this page
            if (before == ModHarmony) before = -1;    // after Pitch+Harmony -> the next chain entry
            auto chain = proc.getChain();
            int beforeIdx = (int) chain.size();
            if (before >= 0 && before != ModLimiter)
                beforeIdx = (int) (std::find (chain.begin(), chain.end(), before) - chain.begin());
            else if (before == -1)
                beforeIdx = (int) (std::find (chain.begin(), chain.end(), (int) ModPitch) - chain.begin()) + 1;
            const int from = (int) (std::find (chain.begin(), chain.end(), moving) - chain.begin());
            if (from < (int) chain.size())
            {
                chain.erase (chain.begin() + from);
                if (beforeIdx > from) --beforeIdx;
                chain.insert (chain.begin() + jlimit (0, (int) chain.size(), beforeIdx), moving);
                proc.setChain (chain);
            }
        }
        else if (! dragged && dragRow >= 0 && rowAt (e.y) == dragRow)
        {
            selected = r[(size_t) dragRow];
            if (onSelect) onSelect (selected);
        }
        dragged = false; dragRow = -1; dragTarget = -1;
        repaint();
    }

    //==========================================================================
    OverviewPage::OverviewPage (GalderProcessor& p) : proc (p), display (p)
    {
        addAndMakeVisible (display);
        const std::tuple<const char*, const char*, int> defs[] = {
            { "pt_amount", "KORREKSJON", ModPitch }, { "st_amount", "STABILISERING", ModStabilizer }, { "sc_amount", "KOMPRESJON", ModSerial },
            { "ds_amount", "DE-ESS", ModDeEss }, { "sa_drive", "METNING", ModSaturation }, { "sa_air", "LUFT", ModSaturation },
            { "hm_level", "HARMONI", ModHarmony }, { "dm_amount", "DIMENSJON", ModDimension }, { "dl_mix", "DELAY", ModDelay },
            { "rv_mix", "REVERB", ModReverb } };
        for (auto& [id, name, mod] : defs)
        {
            Macro m;
            m.knob = std::make_unique<sbaudio::Knob> (u8 (name));
            m.module = mod; m.id = id;
            m.att = std::make_unique<APVTS::SliderAttachment> (proc.apvts, id, m.knob->slider);
            if (const auto* s = findSpec (id)) m.knob->slider.setTooltip (s->tip + u8 ("\nModulen slås på automatisk når du vrir."));
            m.knob->slider.setColour (Slider::rotarySliderFillColourId, accent());
            const int module = mod;
            m.knob->slider.onDragStart = [this, module] { if (! proc.isModuleOn (module)) proc.setParamPlain (onId (module), 1.0f); };
            addAndMakeVisible (*m.knob);
            macros.push_back (std::move (m));
        }
    }

    void OverviewPage::refresh()
    {
        display.refresh();
        for (auto& m : macros) m.knob->setAlpha (proc.isModuleOn (m.module) ? 1.0f : 0.45f);
        repaint (pitchBox);
    }

    void OverviewPage::resized()
    {
        auto r = getLocalBounds();
        display.setBounds (r.removeFromTop ((int) (r.getHeight() * 0.48f)));
        r.removeFromTop (10);
        pitchBox = r.removeFromLeft (190);
        r.removeFromLeft (10);
        knobsBox = r;
        auto k = r.reduced (10, 12);
        k.removeFromTop (18);
        const int perRow = 5, w = k.getWidth() / perRow, h = jmin (118, k.getHeight() / 2);
        for (size_t i = 0; i < macros.size(); ++i)
        {
            const int row = (int) i / perRow, c = (int) i % perRow;
            macros[i].knob->setBounds (Rectangle<int> (k.getX() + c * w, k.getY() + row * (h + 4), w, h).withSizeKeepingCentre (jmin (w, 100), h));
        }
    }

    void OverviewPage::paint (Graphics& g)
    {
        sbaudio::drawPanel (g, knobsBox.toFloat());
        g.setColour (accent());
        g.setFont (uiFont (11.0f, true));
        g.drawText (u8 ("HOVEDKONTROLLER"), knobsBox.reduced (14, 10).removeFromTop (16), Justification::centredLeft);

        sbaudio::drawPanel (g, pitchBox.toFloat());
        auto r = pitchBox.reduced (14, 12);
        g.setColour (accent());
        g.setFont (uiFont (11.0f, true));
        g.drawText (u8 ("TONE"), r.removeFromTop (16), Justification::centredLeft);
        const bool pitchOn = proc.isModuleOn (ModPitch) || proc.isModuleOn (ModHarmony);
        const bool voiced = proc.pitch.dispVoiced.load() && pitchOn;
        const float m = proc.pitch.dispMidiIn.load();
        g.setColour (voiced ? col::text : col::textDim);
        g.setFont (uiFont (34.0f, true));
        g.drawText (voiced ? midiName (m) : String ("--"), r.removeFromTop (54), Justification::centred);
        g.setFont (uiFont (12.0f));
        if (voiced)
        {
            const int cents = roundToInt ((m - std::round (m)) * 100.0f);
            g.setColour (std::abs (cents) < 15 ? accent() : accent2());
            g.drawText ((cents >= 0 ? "+" : "") + String (cents) + " cent", r.removeFromTop (18), Justification::centred);
        }
        else
        {
            g.setColour (col::textDim);
            g.drawText (pitchOn ? u8 ("venter på sang") : u8 ("Tonehøyde er av"), r.removeFromTop (18), Justification::centred);
        }
        r.removeFromTop (8);
        const int key = roundToInt (proc.apvts.getRawParameterValue ("pt_key")->load());
        const int sc = roundToInt (proc.apvts.getRawParameterValue ("pt_scale")->load());
        g.setColour (col::textDim);
        g.setFont (uiFont (11.0f));
        g.drawText (u8 ("Toneart"), r.removeFromTop (16), Justification::centred);
        g.setColour (col::text);
        g.setFont (uiFont (13.0f, true));
        g.drawText (sc == Chromatic ? scaleNames()[sc] : keyNames()[key] + " " + scaleNames()[sc].toLowerCase(), r.removeFromTop (20), Justification::centred);
        r.removeFromTop (8);
        g.setColour (col::textDim);
        g.setFont (uiFont (11.0f));
        g.drawText ("LUFS (kort)", r.removeFromTop (16), Justification::centred);
        g.setColour (col::text);
        g.setFont (uiFont (15.0f, true));
        const float lufs = proc.lufsShort.load();
        g.drawText (lufs > -70.0f ? String (lufs, 1) : String ("-"), r.removeFromTop (20), Justification::centred);
    }

    //==========================================================================
    AssistantPage::AssistantPage (GalderProcessor& p) : proc (p)
    {
        style.addItemList (styleNames(), 1);
        space.addItemList (spaceNames(), 1);
        styleAtt = std::make_unique<APVTS::ComboBoxAttachment> (proc.apvts, "as_style", style);
        spaceAtt = std::make_unique<APVTS::ComboBoxAttachment> (proc.apvts, "as_space", space);
        intAtt = std::make_unique<APVTS::SliderAttachment> (proc.apvts, "as_intensity", intensity.slider);
        intensity.slider.setColour (Slider::rotarySliderFillColourId, accent());
        style.setTooltip (findSpec ("as_style")->tip);
        space.setTooltip (findSpec ("as_space")->tip);
        intensity.slider.setTooltip (findSpec ("as_intensity")->tip);
        for (auto* c : std::initializer_list<Component*> { &style, &space, &intensity, &listen, &finish, &apply, &undo, &status, &notes })
            addAndMakeVisible (c);

        for (auto* b : { &listen, &apply })
        {
            b->setColour (TextButton::buttonColourId, accent());
            b->setColour (TextButton::textColourOffId, col::bg);
        }
        listen.setTooltip (u8 ("Start lytting, og spill av vokalen i Logic. Assistenten trenger ca. 15 sekunder sang."));
        finish.setTooltip (u8 ("Analyser det som er hørt så langt."));
        apply.setTooltip (u8 ("Setter alle modulene etter forslaget. Du kan angre."));
        undo.setTooltip (u8 ("Går tilbake til innstillingene før forslaget ble brukt."));

        listen.onClick = [this] { proc.startAssistant(); };
        finish.onClick = [this] { proc.assistant.finishNow(); };
        apply.onClick = [this] { proc.applySuggestion (suggestion); };
        undo.onClick = [this] { proc.undoAssistant(); };

        status.setFont (uiFont (12.0f));
        status.setColour (Label::textColourId, col::text);
        status.setJustificationType (Justification::topLeft);

        notes.setMultiLine (true, true);
        notes.setReadOnly (true);
        notes.setScrollbarsShown (true);
        notes.setCaretVisible (false);
        notes.setFont (uiFont (12.5f));
        notes.setColour (TextEditor::backgroundColourId, col::well);
        notes.setColour (TextEditor::outlineColourId, col::panelEdge);
        notes.setColour (TextEditor::textColourId, col::text);

        for (auto* id : { "as_style", "as_intensity", "as_space" }) proc.apvts.addParameterListener (id, this);

        if (proc.assistant.hasResult())
        {
            result = proc.assistant.getResult();
            haveResult = true;
            updateSuggestion();
        }
    }

    AssistantPage::~AssistantPage()
    {
        for (auto* id : { "as_style", "as_intensity", "as_space" }) proc.apvts.removeParameterListener (id, this);
    }

    void AssistantPage::updateSuggestion()
    {
        suggestion = proc.makeSuggestion();
        String t;
        for (auto& n : suggestion.notes) t << String (CharPointer_UTF8 ("•  ")) << n << "\n\n";
        notes.setText (t, false);
        repaint();
    }

    void AssistantPage::refresh()
    {
        using S = Assistant::State;
        const auto st = proc.assistant.getState();
        if (st == S::Done && lastState != S::Done)
        {
            result = proc.assistant.getResult();
            haveResult = result.valid;
            updateSuggestion();
        }
        if (needsSuggestion.exchange (false) && haveResult) updateSuggestion();
        lastState = st;

        String s;
        switch (st)
        {
            case S::Idle:      s = haveResult ? u8 ("Analysen er klar. Endre stil, intensitet eller rom – forslaget oppdateres. Trykk BRUK FORSLAG.")
                                              : u8 ("Trykk LYTT og spill av vokalen. Assistenten lytter til ca. 15 sekunder sang, analyserer og lager en kjede for stilen du har valgt."); break;
            case S::Listening: s = u8 ("Lytter … spill av vokalen. ") + String (proc.assistant.getActiveSeconds(), 1) + u8 (" s sang hørt.")
                                   + (proc.hasSidechainSignal() ? u8 ("\nMusikk på sidekjeden blir også analysert.") : String()); break;
            case S::Analysing: s = u8 ("Analyserer …"); break;
            case S::Done:      s = u8 ("Ferdig! Se forslaget til høyre. Endre stil, intensitet eller rom – forslaget oppdateres."); break;
        }
        status.setText (s, dontSendNotification);
        listen.setButtonText (st == S::Listening ? u8 ("LYTTER …") : u8 ("LYTT"));
        listen.setEnabled (st != S::Listening && st != S::Analysing);
        finish.setEnabled (st == S::Listening);
        apply.setEnabled (haveResult);
        undo.setEnabled (proc.canUndoAssistant());
        repaint (progressBox);
        repaint (resultBox);
    }

    void AssistantPage::resized()
    {
        auto r = getLocalBounds();
        controlsBox = r.removeFromLeft (300);
        r.removeFromLeft (10);
        resultBox = r.removeFromTop (190);
        r.removeFromTop (10);
        notesBox = r;

        auto c = controlsBox.reduced (16, 14);
        c.removeFromTop (24);
        auto row = [&] (int h) { auto x = c.removeFromTop (h); c.removeFromTop (8); return x; };
        row (14); style.setBounds (row (28));
        row (14); space.setBounds (row (28));
        intensity.setBounds (row (110).withSizeKeepingCentre (110, 110));
        auto br = row (36);
        listen.setBounds (br.removeFromLeft (br.getWidth() / 2 - 4));
        br.removeFromLeft (8);
        finish.setBounds (br);
        progressBox = row (12);
        status.setBounds (c);

        auto n = notesBox.reduced (14, 12);
        n.removeFromTop (22);
        auto btns = n.removeFromBottom (36);
        n.removeFromBottom (8);
        notes.setBounds (n);
        undo.setBounds (btns.removeFromRight (110));
        btns.removeFromRight (8);
        apply.setBounds (btns.removeFromRight (180));
    }

    void AssistantPage::paint (Graphics& g)
    {
        sbaudio::drawPanel (g, controlsBox.toFloat());
        sbaudio::drawPanel (g, resultBox.toFloat());
        sbaudio::drawPanel (g, notesBox.toFloat());

        auto c = controlsBox.reduced (16, 14);
        g.setColour (accent());
        g.setFont (uiFont (13.0f, true));
        g.drawText (u8 ("VOKALASSISTENT"), c.removeFromTop (20), Justification::centredLeft);
        g.setColour (col::textDim);
        g.setFont (uiFont (10.0f, true));
        g.drawText ("STIL", style.getBounds().translated (0, -16).withHeight (14), Justification::centredLeft);
        g.drawText ("ROM", space.getBounds().translated (0, -16).withHeight (14), Justification::centredLeft);

        // progress
        g.setColour (col::well);
        g.fillRoundedRectangle (progressBox.toFloat(), 4.0f);
        g.setColour (accent());
        g.fillRoundedRectangle (progressBox.toFloat().withWidth (progressBox.getWidth() * proc.assistant.getProgress()), 4.0f);

        // results
        auto r = resultBox.reduced (16, 12);
        g.setColour (accent());
        g.setFont (uiFont (13.0f, true));
        g.drawText ("ANALYSE", r.removeFromTop (20), Justification::centredLeft);
        if (! haveResult)
        {
            g.setColour (col::textDim);
            g.setFont (uiFont (12.0f));
            g.drawText (u8 ("Ingen analyse ennå."), r, Justification::centred);
        }
        else
        {
            const auto& a = result;
            auto line = [&] (Rectangle<int>& column, const String& k, const String& v)
            {
                auto l = column.removeFromTop (22);
                g.setColour (col::textDim); g.setFont (uiFont (11.5f));
                g.drawText (k, l.removeFromLeft (110), Justification::centredLeft);
                g.setColour (col::text); g.setFont (uiFont (12.5f, true));
                g.drawText (v, l, Justification::centredLeft);
            };
            auto left = r.removeFromLeft (r.getWidth() / 2), right = r;
            r.removeFromTop (4);
            line (left, "Stemme", a.medianMidi > 0 ? voiceTypeName (a.medianMidi) + "  (" + midiName (a.lowMidi) + u8 ("–") + midiName (a.highMidi) + ")" : String ("-"));
            line (left, "Toneart", a.medianMidi > 0 ? keyNames()[a.key] + " " + scaleNames()[a.scale].toLowerCase()
                                                       + "  (" + String (roundToInt (a.keyConfidence * 100.0f)) + " %)" : String ("-"));
            line (left, "Intonasjon", a.medianMidi > 0 ? String (roundToInt (a.tuningCents)) + u8 (" cent i snitt") : String ("-"));
            line (left, u8 ("Nivå"), String (a.medianDb, 1) + " dB RMS, topp " + String (a.peakDb, 1) + " dB");
            line (left, "Dynamikk", String (a.dynRangeDb, 0) + " dB, crest " + String (a.crestDb, 0) + " dB");
            line (right, u8 ("Støygulv"), String (a.noiseDb, 0) + " dB");
            line (right, "S-lyder", String (a.sibilanceHz / 1000.0f, 1) + " kHz, " + (a.sibilanceDb > -6.0f ? u8 ("kraftige") : (a.sibilanceDb > -14.0f ? u8 ("moderate") : u8 ("svake"))));
            line (right, "Pust / smell", String (roundToInt (a.breathsPerMin)) + " / " + String (roundToInt (a.plosivesPerMin)) + u8 (" per min"));
            line (right, "Resonans", a.resonances.empty() ? u8 ("ingen tydelige") : String (roundToInt (a.resonances.front().hz)) + " Hz (+" + String (a.resonances.front().excessDb, 1) + " dB)");
            line (right, "Musikk (SC)", a.hasMusic ? u8 ("ja, vokal ") + String (a.vocalToMusicDb, 1) + " dB mot musikk" : u8 ("nei"));
        }

        auto n = notesBox.reduced (14, 12);
        g.setColour (accent());
        g.setFont (uiFont (13.0f, true));
        g.drawText ("FORSLAG", n.removeFromTop (20), Justification::centredLeft);
        g.setColour (col::textDim);
        g.setFont (uiFont (10.5f));
        g.drawText (styleNames()[style.getSelectedItemIndex()] + u8 (" · intensitet ") + String (roundToInt (intensity.slider.getValue())) + " % · rom: "
                        + spaceNames()[space.getSelectedItemIndex()].toLowerCase(),
                    notesBox.reduced (14, 12).removeFromTop (20), Justification::centredRight);
    }

    //==========================================================================
    ModulePage::ModulePage (GalderProcessor& p, int m) : proc (p), module (m)
    {
        setupPower (power, powerAtt, proc, module, *this);

        StringArray ids;
        for (auto& s : paramSpecs())
            if (s.module == module && ! s.id.endsWith ("_on")) ids.add (s.id);
        if (module == ModLimiter) ids.addArray ({ "out_gain", "width", "mix" });
        grid = std::make_unique<ControlGrid> (proc, ids, accent());
        addAndMakeVisible (*grid);

        auto gr = [this] (std::function<float()> f, const char* title, float range = 18.0f, bool bip = false)
        {
            auto h = std::make_unique<GrHistory> (std::move (f), u8 (title), range, bip);
            auto* raw = h.get();
            refreshDisplay = [this, raw] { raw->refresh (proc.isModuleOn (module)); };
            display = std::move (h);
        };
        switch (module)
        {
            case ModPitch:
            {
                auto d = std::make_unique<PitchDisplay> (proc); auto* raw = d.get();
                refreshDisplay = [raw] { raw->refresh(); }; display = std::move (d); break;
            }
            case ModBreath:  gr ([this] { return proc.breath.grDb.load(); }, "DEMPING AV PUST"); break;
            case ModPlosive: gr ([this] { return proc.plosive.grDb.load(); }, "DEMPING AV SMELL"); break;
            case ModGate:    gr ([this] { return proc.gate.grDb.load(); }, "GATE", 40.0f); break;
            case ModLevel:   gr ([this] { return proc.level.grDb.load(); }, "NIVÅENDRING", 12.0f, true); break;
            case ModComp1:   gr ([this] { return proc.comp1.grDb.load(); }, "GAIN REDUCTION"); break;
            case ModComp2:   gr ([this] { return proc.comp2.grDb.load(); }, "GAIN REDUCTION"); break;
            case ModDeEss:   gr ([this] { return proc.deesser.grDb.load(); }, "DEMPING AV S-LYDER"); break;
            case ModSerial:  gr ([this] { return proc.serial.grDb.load(); }, "GAIN REDUCTION (ALLE TRE TRINN)", 24.0f); break;
            case ModLimiter: gr ([this] { return proc.limiter.grDb.load(); }, "LIMITER", 12.0f); break;
            case ModStabilizer:
            case ModUnmask:
            {
                auto d = std::make_unique<BandBars> (proc, module == ModUnmask); auto* raw = d.get();
                refreshDisplay = [raw] { raw->refresh(); }; display = std::move (d); break;
            }
            case ModSaturation:
            {
                auto d = std::make_unique<SatCurve> (proc); auto* raw = d.get();
                refreshDisplay = [raw] { raw->refresh(); }; display = std::move (d); break;
            }
            default: break;
        }
        if (display) addAndMakeVisible (*display);

        extra.setFont (uiFont (12.0f));
        extra.setColour (Label::textColourId, col::textDim);
        extra.setJustificationType (Justification::centred);
        addAndMakeVisible (extra);
    }

    void ModulePage::refresh()
    {
        if (refreshDisplay) refreshDisplay();
        grid->setAlpha (proc.isModuleOn (module) ? 1.0f : 0.6f);
        if (module == ModDelay)
        {
            const bool sync = proc.apvts.getRawParameterValue ("dl_sync")->load() > 0.5f;
            const int note = roundToInt (proc.apvts.getRawParameterValue ("dl_note")->load());
            extra.setText (sync ? u8 ("Synk: ") + noteNames()[note] + u8 (" følger tempoet i Logic. Automatiser KAST på enkeltord for «delay throws».")
                                : u8 ("Fri tid. Automatiser KAST på enkeltord for «delay throws»."), dontSendNotification);
        }
        else if (module == ModReverb)
            extra.setText (u8 ("Automatiser KAST på enkeltord – med BARE KAST på får bare de ordene klang."), dontSendNotification);
        else if (module == ModLimiter)
            extra.setText ("LUFS kort: " + String (proc.lufsShort.load(), 1) + u8 ("   ·   latens: ") + String (proc.getCurrentLatency()) + " samples ("
                               + String (proc.getCurrentLatency() * 1000.0 / proc.getRate(), 1) + " ms)", dontSendNotification);
        else if (module == ModPitch)
            extra.setText (u8 ("Tonehøyde og Harmoni gir ") + String (proc.pitch.getLatency() * 1000.0 / proc.getRate(), 0)
                               + u8 (" ms latens (kompenseres automatisk i Logic). Tips: la assistenten finne tonearten."), dontSendNotification);
        else if (module == ModUnmask)
            extra.setText (proc.hasSidechainSignal() ? u8 ("Musikk på sidekjeden: OK") : u8 ("Ingen musikk på sidekjeden ennå."), dontSendNotification);
    }

    void ModulePage::resized()
    {
        auto r = getLocalBounds();
        headerBox = r.removeFromTop (70);
        power.setBounds (headerBox.reduced (16, 20).removeFromRight (80));
        r.removeFromTop (10);
        const int gh = grid->preferredHeight (r.getWidth() - 20);
        if (display != nullptr)
        {
            const int dh = jmax (150, r.getHeight() - gh - 40);
            display->setBounds (r.removeFromTop (dh));
            r.removeFromTop (8);
        }
        extra.setBounds (r.removeFromBottom (20));
        grid->setBounds (r.reduced (10, 4).withHeight (jmin (r.getHeight() - 8, gh)).withY (r.getY() + jmax (4, (r.getHeight() - gh) / 2)));
    }

    void ModulePage::paint (Graphics& g)
    {
        drawHeader (g, headerBox, module);
    }

    //==========================================================================
    EqPage::EqPage (GalderProcessor& p) : proc (p), graph (p)
    {
        setupPower (power, powerAtt, proc, ModEq, *this);
        addAndMakeVisible (graph);
        graph.onSelect = [this] (int b) { selectBand (b); };
        for (int b = 0; b < numEqBands; ++b)
        {
            auto* btn = bandButtons.add (new TextButton (String (b + 1)));
            btn->setClickingTogglesState (false);
            btn->setColour (TextButton::buttonOnColourId, accent());
            btn->setColour (TextButton::textColourOnId, col::bg);
            btn->onClick = [this, b] { selectBand (b); };
            addAndMakeVisible (btn);
        }
        selectBand (0);
    }

    void EqPage::selectBand (int b)
    {
        graph.selected = b;
        for (int i = 0; i < bandButtons.size(); ++i) bandButtons[i]->setToggleState (i == b, dontSendNotification);
        StringArray ids;
        for (auto* s : { "on", "type", "freq", "gain", "q", "slope", "dyn", "thresh", "range" })
            ids.add ("eq" + String (b + 1) + "_" + s);
        grid = std::make_unique<ControlGrid> (proc, ids, accent(), true);
        addAndMakeVisible (*grid);
        resized();
        graph.repaint();
    }

    void EqPage::refresh()
    {
        graph.refresh();
        for (int b = 0; b < bandButtons.size(); ++b)
            bandButtons[b]->setAlpha (proc.apvts.getRawParameterValue ("eq" + String (b + 1) + "_on")->load() > 0.5f ? 1.0f : 0.5f);
    }

    void EqPage::resized()
    {
        auto r = getLocalBounds();
        headerBox = r.removeFromTop (70);
        power.setBounds (headerBox.reduced (16, 20).removeFromRight (80));
        r.removeFromTop (10);
        auto bottom = r.removeFromBottom (100);
        r.removeFromBottom (6);
        auto buttons = r.removeFromBottom (28);
        r.removeFromBottom (6);
        graph.setBounds (r);
        const int bw = 44;
        auto br = buttons.withSizeKeepingCentre (bw * numEqBands + 6 * (numEqBands - 1), 28);
        for (auto* b : bandButtons) { b->setBounds (br.removeFromLeft (bw)); br.removeFromLeft (6); }
        if (grid) grid->setBounds (bottom.reduced (4, 6));
    }

    void EqPage::paint (Graphics& g) { drawHeader (g, headerBox, ModEq); }

    //==========================================================================
    HarmonyPage::HarmonyPage (GalderProcessor& p) : proc (p)
    {
        setupPower (power, powerAtt, proc, ModHarmony, *this);
        global = std::make_unique<ControlGrid> (proc, StringArray { "pt_key", "pt_scale", "hm_level", "hm_human" }, accent());
        addAndMakeVisible (*global);
        for (int v = 0; v < 4; ++v)
        {
            StringArray ids;
            for (auto* s : { "on", "int", "gain", "pan", "formant" }) ids.add ("hm" + String (v + 1) + "_" + s);
            voices[(size_t) v] = std::make_unique<ControlGrid> (proc, ids, v % 2 == 0 ? accent() : accent2(), true);
            addAndMakeVisible (*voices[(size_t) v]);
        }
        keyInfo.setFont (uiFont (11.5f));
        keyInfo.setColour (Label::textColourId, col::textDim);
        keyInfo.setJustificationType (Justification::centred);
        addAndMakeVisible (keyInfo);
    }

    void HarmonyPage::refresh()
    {
        const int sc = roundToInt (proc.apvts.getRawParameterValue ("pt_scale")->load());
        keyInfo.setText (sc == Chromatic ? u8 ("Skala er kromatisk: intervallene blir faste halvtoner. Velg toneart og skala (eller la assistenten finne dem) for harmonier som følger tonearten.")
                                         : u8 ("Harmoniene følger tonearten diatonisk – en ters blir stor eller liten etter hvor i skalaen du synger."),
                         dontSendNotification);
        for (auto& v : voices) v->setAlpha (proc.isModuleOn (ModHarmony) ? 1.0f : 0.6f);
    }

    void HarmonyPage::resized()
    {
        auto r = getLocalBounds();
        headerBox = r.removeFromTop (70);
        power.setBounds (headerBox.reduced (16, 20).removeFromRight (80));
        r.removeFromTop (10);
        global->setBounds (r.removeFromTop (116).reduced (10, 0));
        keyInfo.setBounds (r.removeFromTop (22));
        r.removeFromTop (6);
        const int h = (r.getHeight() - 18) / 4;
        for (int v = 0; v < 4; ++v)
        {
            voiceBoxes[(size_t) v] = Rectangle<int> (r.getX(), r.getY() + v * (h + 6), r.getWidth(), h);
            auto inner = voiceBoxes[(size_t) v].withTrimmedLeft (110).reduced (6, 2);
            voices[(size_t) v]->setBounds (inner.withSizeKeepingCentre (inner.getWidth(), jmin (inner.getHeight(), 94)));
        }
    }

    void HarmonyPage::paint (Graphics& g)
    {
        drawHeader (g, headerBox, ModHarmony);
        for (int v = 0; v < 4; ++v)
        {
            sbaudio::drawPanel (g, voiceBoxes[(size_t) v].toFloat());
            g.setColour (v % 2 == 0 ? accent() : accent2());
            g.setFont (uiFont (11.0f, true));
            g.setFont (uiFont (14.0f, true));
            g.drawText ("STEMME " + String (v + 1), voiceBoxes[(size_t) v].withWidth (110).reduced (14, 0), Justification::centredLeft);
        }
    }
}
