#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include <sbaudio_common/sbaudio_common.h>
#include "PluginProcessor.h"
#include "Ui.h"

// Layout: top bar (title + presets) · left: Overview, Assistant and the chain · right: the selected page
// · bottom: input/output, mix, width, meters and loudness.
class GalderEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit GalderEditor (GalderProcessor&);
    ~GalderEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    static constexpr int designW = 1240, designH = 800;

    /** Shows a page: ModuleList::pageOverview, pageAssistant or a module id. */
    void showPage (int page);
    /** Runs one display update without the timer (tests / screenshot). */
    void refreshDisplays() { timerCallback(); }

private:
    struct Content : public juce::Component
    {
        explicit Content (GalderEditor& e) : owner (e) {}
        void paint (juce::Graphics& g) override { owner.paintContent (g); }
        GalderEditor& owner;
    };

    void timerCallback() override;
    void paintContent (juce::Graphics&);
    void layoutContent();

    GalderProcessor& proc;
    sbaudio::LookAndFeel lnf;
    Content content { *this };

    sbaudio::PresetBar presetBar;
    galderui::ModuleList moduleList;
    std::map<int, std::unique_ptr<galderui::Page>> pages;
    galderui::Page* current = nullptr;
    int currentPage = galderui::ModuleList::pageOverview;

    sbaudio::Knob inGain { "INNGANG" }, outGain { "UTGANG" }, mix { "MIKS" }, width { "BREDDE" };
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>> atts;
    juce::TooltipWindow tooltips { this, 700 };

    juce::Rectangle<int> pageArea, bottomBar, inMeter, outMeter, loudBox;
    float inShown = -100.0f, outShown = -100.0f, inHold = -100.0f, outHold = -100.0f;
    int holdFrames = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GalderEditor)
};
