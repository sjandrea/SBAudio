#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include <sbaudio_common/sbaudio_common.h>
#include "PluginProcessor.h"

namespace deltaui
{
    /** What every lane needs to draw itself (owned by the editor, refreshed by its timer). */
    struct ViewState
    {
        std::shared_ptr<const delta::Session> session;
        std::array<juce::Image, delta::numStems> spectra;
        double position = 0.0;       // seconds (session time)
        juce::Range<double> loop;
        bool loopOn = false;
        bool spectrum = false;
        double duration() const { return session != nullptr ? (double) session->length / session->sampleRate : 0.0; }
    };

    /** A button that can also be dragged: drags 'files' (when not empty) out of the plugin,
        e.g. into Logic's track area. */
    class DragOutButton : public juce::TextButton
    {
    public:
        std::function<juce::StringArray()> files;
        /** Called when an external drag ends: 'dropped' is false when the mouse came back over
            the plugin window (the drag was given up). */
        std::function<void (bool dropped)> onDragEnded;

        /** True once after a drag: the click that may follow it is not a real click. */
        bool consumeDrag() { const bool d = dragStarted; dragStarted = false; return d; }

        void mouseDown (const juce::MouseEvent& e) override { dragStarted = false; juce::TextButton::mouseDown (e); }
        void mouseDrag (const juce::MouseEvent& e) override
        {
            if (! dragStarted && e.getDistanceFromDragStart() > 6 && files != nullptr)
            {
                auto f = files();
                if (! f.isEmpty())
                {
                    dragStarted = true;
                    juce::Component::SafePointer<DragOutButton> safe (this);
                    juce::DragAndDropContainer::performExternalDragDropOfFiles (f, false, this, [safe]
                    {
                        if (safe == nullptr) return;
                        auto* top = safe->getTopLevelComponent();
                        const bool back = top != nullptr && top->getScreenBounds().contains (juce::Desktop::getMousePosition());
                        if (safe->onDragEnded) safe->onDragEnded (! back);
                    });
                    return;
                }
            }
            juce::TextButton::mouseDrag (e);
        }

    private:
        bool dragStarted = false;
    };

    class StemLane : public juce::Component
    {
    public:
        StemLane (DeltaProcessor&, ViewState&, int stem);
        void paint (juce::Graphics&) override;
        void resized() override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override;
        void mouseMove (const juce::MouseEvent&) override;

        void setMeter (float peak);
        /** x centres (lane coordinates) of: mute, solo, level, pan, drag – for the column captions. */
        std::array<int, 5> columns() const;
        juce::Rectangle<int> playheadStrip (double seconds) const;   // area to repaint for the playhead
        static constexpr int controlWidth = 430;
        std::function<void (double seconds)> onSeek;
        std::function<void (double a, double b)> onLoop;

        const int stem;

    private:
        juce::Rectangle<int> controlArea() const { return getLocalBounds().removeFromLeft (controlWidth); }
        juce::Rectangle<int> waveArea() const { return getLocalBounds().withTrimmedLeft (controlWidth + 8).reduced (0, 3); }
        juce::Rectangle<int> dragHandle() const;
        double xToSeconds (int x) const;
        bool hasAudio() const;

        DeltaProcessor& proc;
        ViewState& view;
        juce::TextButton muteBtn { "M" }, soloBtn { "S" };
        juce::Slider level { juce::Slider::LinearHorizontal, juce::Slider::NoTextBox };
        juce::Slider pan { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::NoTextBox };
        juce::Label levelText;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> levelAtt, panAtt;
        std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> muteAtt, soloAtt;
        float meter = 0.0f;
        int dragStartX = -1;
        bool draggingLoop = false, draggingFile = false;
    };

    /** Big drop zone / instructions when there is nothing to show yet. */
    class EmptyState : public juce::Component
    {
    public:
        void paint (juce::Graphics&) override;
        bool dragHover = false, araMode = false;
        juce::String sourceText;
    };
}

class DeltaEditor : public juce::AudioProcessorEditor,
                   #if JucePlugin_Enable_ARA
                    public juce::AudioProcessorEditorARAExtension,
                   #endif
                    public juce::FileDragAndDropTarget,
                    private juce::Timer
{
public:
    explicit DeltaEditor (DeltaProcessor&);
    ~DeltaEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void fileDragEnter (const juce::StringArray&, int, int) override;
    void fileDragExit (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray&, int, int) override;

    static constexpr int designW = 1180, designH = 740;

private:
    struct Content : public juce::Component
    {
        explicit Content (DeltaEditor& e) : owner (e) {}
        void paint (juce::Graphics& g) override { owner.paintContent (g); }
        DeltaEditor& owner;
    };

    void timerCallback() override;
    void paintContent (juce::Graphics&);
    void layoutContent();
    void sessionChanged();
    void updateButtons();
    void pushSettings();
    void chooseFile();
    void chooseExportFolder();
    void showToolsMenu();
    void buildSpectra();

    DeltaProcessor& proc;
    sbaudio::LookAndFeel lnf;
    Content content { *this };
    deltaui::ViewState view;

    sbaudio::PresetBar presetBar;
    juce::TextButton captureBtn, openBtn, separateBtn { "SKILL" }, cancelBtn { "AVBRYT" }, toolsBtn { "..." };
    juce::ComboBox qualityBox, refineBox;
    juce::ToggleButton splitToggle;
    juce::OwnedArray<juce::TextButton> instrumentBtns;   // one per Stem except backing (index = stem)
    int instruments = delta::allInstruments;
    juce::Slider leadWidth { juce::Slider::LinearHorizontal, juce::Slider::NoTextBox };
    juce::TextButton playBtn, loopBtn { "LOOP" }, viewWave, viewSpec { "SPEKTRUM" },
                     listenStems { "STEMMER" }, listenOrig { "ORIGINAL" }, exportBtn, muteTrackBtn;
    deltaui::DragOutButton logicBtn;
    juce::Slider outputSlider { juce::Slider::LinearHorizontal, juce::Slider::NoTextBox };
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> outputAtt;
    std::unique_ptr<juce::ParameterAttachment> listenAtt;

    juce::OwnedArray<deltaui::StemLane> lanes;
    deltaui::EmptyState empty;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::TooltipWindow tooltips { this, 700 };

    juce::Rectangle<int> sourcePanel, lanePanel, footer;
    DeltaProcessor::JobStatus lastStatus;
    juce::String sourceLine;
    bool lastBusy = false;
    int lastMuteSolo = -1;
    std::tuple<bool, int, bool> lastAraState { false, -1, false };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DeltaEditor)
};
