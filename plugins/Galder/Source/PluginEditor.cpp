#include "PluginEditor.h"

using namespace juce;
namespace col = sbaudio::colours;
using sbaudio::uiFont;
using namespace galder;
using galderui::ModuleList;

GalderEditor::GalderEditor (GalderProcessor& p)
    : AudioProcessorEditor (&p), proc (p), presetBar (*p.presets), moduleList (p)
{
    setLookAndFeel (&lnf);
    // button labels in full text colour (the dimmed default was hard to read on Galder's dark panels)
    lnf.setColour (juce::TextButton::textColourOffId, col::text);
    lnf.setColour (juce::ComboBox::textColourId, col::text);
    addAndMakeVisible (content);

    content.addAndMakeVisible (presetBar);
    content.addAndMakeVisible (moduleList);
    moduleList.onSelect = [this] (int page) { showPage (page); };

    const std::pair<sbaudio::Knob*, const char*> knobs[] = { { &inGain, "in_gain" }, { &outGain, "out_gain" }, { &mix, "mix" }, { &width, "width" } };
    for (auto& [k, id] : knobs)
    {
        content.addAndMakeVisible (k);
        atts.push_back (std::make_unique<AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, id, k->slider));
        if (auto* prm = proc.apvts.getParameter (id))
            k->slider.setDoubleClickReturnValue (true, prm->convertFrom0to1 (prm->getDefaultValue()));
        if (const auto* s = findSpec (id)) k->slider.setTooltip (s->tip);
        k->slider.setColour (Slider::rotarySliderFillColourId, galderui::accent());
    }
    inGain.slider.getProperties().set ("bipolar", true);
    outGain.slider.getProperties().set ("bipolar", true);

    presetBar.attachOverlayTo (content);   // after the other children so the overlay is on top

    setResizable (true, true);
    setResizeLimits (designW * 6 / 10, designH * 6 / 10, designW * 2, designH * 2);
    getConstrainer()->setFixedAspectRatio ((double) designW / (double) designH);
    setSize (designW, designH);
    showPage (ModuleList::pageOverview);
    startTimerHz (30);
}

GalderEditor::~GalderEditor()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

void GalderEditor::showPage (int page)
{
    auto it = pages.find (page);
    if (it == pages.end())
    {
        std::unique_ptr<galderui::Page> pg;
        if (page == ModuleList::pageOverview)       pg = std::make_unique<galderui::OverviewPage> (proc);
        else if (page == ModuleList::pageAssistant) pg = std::make_unique<galderui::AssistantPage> (proc);
        else if (page == ModEq)                     pg = std::make_unique<galderui::EqPage> (proc);
        else if (page == ModHarmony)                pg = std::make_unique<galderui::HarmonyPage> (proc);
        else                                        pg = std::make_unique<galderui::ModulePage> (proc, page);
        content.addChildComponent (*pg);
        it = pages.emplace (page, std::move (pg)).first;
    }
    if (current != nullptr) current->setVisible (false);
    current = it->second.get();
    currentPage = page;
    current->setBounds (pageArea);
    current->setVisible (true);
    presetBar.getOverlay().toFront (false);
    moduleList.selected = page;
    moduleList.repaint();
}

void GalderEditor::paint (Graphics& g) { g.fillAll (col::bg); }

void GalderEditor::resized()
{
    const float s = (float) getWidth() / (float) designW;
    content.setBounds (0, 0, designW, designH);
    content.setTransform (AffineTransform::scale (s));
    layoutContent();
}

void GalderEditor::layoutContent()
{
    presetBar.setBounds (designW - 8 - 500, 9, 500, 28);
    presetBar.getOverlay().setBounds (content.getLocalBounds());

    auto r = content.getLocalBounds().withTrimmedTop (52).reduced (10, 0).withTrimmedBottom (10);
    moduleList.setBounds (r.removeFromLeft (230));
    r.removeFromLeft (10);
    bottomBar = r.removeFromBottom (96);
    r.removeFromBottom (10);
    pageArea = r;
    if (current != nullptr) current->setBounds (pageArea);

    auto b = bottomBar.reduced (14, 6);
    inMeter = b.removeFromLeft (34);
    b.removeFromLeft (10);
    outMeter = b.removeFromRight (34);
    b.removeFromRight (10);
    loudBox = b.removeFromRight (210);
    const int kw = 92;
    for (auto* k : { &inGain, &outGain, &mix, &width })
    {
        k->setBounds (b.removeFromLeft (kw).withSizeKeepingCentre (kw, 86));
        b.removeFromLeft (8);
    }
}

void GalderEditor::paintContent (Graphics& g)
{
    const auto full = content.getLocalBounds().toFloat();
    sbaudio::drawBackground (g, full);
    sbaudio::drawTopBar (g, full.withHeight (46.0f));
    sbaudio::drawBrandTitle (g, { 14.0f, 0.0f, 360.0f, 46.0f }, "Galder", "VOCAL", galderui::accent());

    sbaudio::drawPanel (g, bottomBar.toFloat());

    auto meter = [&] (Rectangle<int> rr, float db, float hold, const char* label)
    {
        auto r = rr.toFloat();
        auto lab = r.removeFromBottom (14.0f);
        sbaudio::drawWell (g, r, 3.0f);
        auto inner = r.reduced (5.0f, 4.0f);
        const float norm = jlimit (0.0f, 1.0f, (db + 60.0f) / 60.0f);
        auto fill = inner.withTrimmedTop (inner.getHeight() * (1.0f - norm));
        g.setGradientFill (ColourGradient (galderui::accent2(), inner.getX(), inner.getY(), galderui::accent().withAlpha (0.8f), inner.getX(), inner.getBottom(), false));
        g.fillRect (fill);
        const float hy = inner.getY() + inner.getHeight() * (1.0f - jlimit (0.0f, 1.0f, (hold + 60.0f) / 60.0f));
        g.setColour (hold > -0.5f ? Colours::red : col::text);
        g.fillRect (inner.getX(), hy, inner.getWidth(), 1.5f);
        g.setColour (col::textDim);
        g.setFont (uiFont (9.0f, true));
        g.drawText (label, lab, Justification::centred);
    };
    meter (inMeter, inShown, inHold, "INN");
    meter (outMeter, outShown, outHold, "UT");

    auto lb = loudBox.toFloat().reduced (6.0f, 8.0f);
    const float st = proc.lufsShort.load(), mo = proc.lufsMomentary.load();
    g.setColour (col::textDim);
    g.setFont (uiFont (10.0f, true));
    g.drawText ("LUFS  M / S", lb.removeFromTop (14.0f), Justification::centredLeft);
    g.setColour (col::text);
    g.setFont (uiFont (22.0f, true));
    g.drawText ((mo > -70.0f ? String (mo, 1) : String ("-")) + " / " + (st > -70.0f ? String (st, 1) : String ("-")),
                lb.removeFromTop (30.0f), Justification::centredLeft);
    g.setColour (col::textDim);
    g.setFont (uiFont (10.0f));
    const int lat = proc.getCurrentLatency();
    g.drawText (String (CharPointer_UTF8 ("Latens ")) + String (lat * 1000.0 / jmax (1.0, proc.getRate()), 1) + " ms"
                    + (proc.hasSidechainSignal() ? String (CharPointer_UTF8 ("  ·  sidekjede aktiv")) : String()),
                lb.removeFromTop (16.0f), Justification::centredLeft);
}

void GalderEditor::timerCallback()
{
    auto smooth = [] (float& shown, float target) { shown = target > shown ? target : shown + 0.25f * (target - shown); };
    smooth (inShown, proc.inPeakDb.load());
    smooth (outShown, proc.outPeakDb.load());
    if (++holdFrames > 45) { inHold = inShown; outHold = outShown; holdFrames = 0; }
    inHold = std::max (inHold, inShown); outHold = std::max (outHold, outShown);

    if (current != nullptr) current->refresh();
    moduleList.repaint();
    content.repaint (bottomBar);
}
