#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include <sbaudio_common/sbaudio_common.h>
#include "PluginProcessor.h"

// Galder user interface components (displays and pages). Built from the parameter table in Params.h.
namespace galderui
{
    using APVTS = juce::AudioProcessorValueTreeState;

    juce::Colour accent();
    juce::Colour accent2();

    //==========================================================================
    /** FFT spectrum of an AnalyzerRing, smoothed, at log-spaced points (message thread). */
    class Spectrum
    {
    public:
        static constexpr int numPoints = 220;
        void update (const sbaudio::AnalyzerRing&, double sr);
        float dbAt (int i) const { return db[(size_t) i]; }
        static float freqAt (int i) { return 20.0f * std::pow (1000.0f, (float) i / (float) (numPoints - 1)); }

    private:
        static constexpr int order = 12, size = 1 << order;
        juce::dsp::FFT fft { order };
        std::vector<float> buf = std::vector<float> ((size_t) size * 2, 0.0f), win;
        std::array<float, numPoints> db = [] { std::array<float, numPoints> a {}; a.fill (-120.0f); return a; }();
    };

    /** Frequency axis helpers (20 Hz .. 20 kHz, log). */
    float freqToX (float hz, juce::Rectangle<float> r);
    float xToFreq (float x, juce::Rectangle<float> r);
    void drawFreqGrid (juce::Graphics&, juce::Rectangle<float> r, float dbTop, float dbBottom, float dbStep);

    //==========================================================================
    /** Spectrum (in/out) with the EQ curve – used on the overview page. */
    class OverviewDisplay : public juce::Component
    {
    public:
        explicit OverviewDisplay (GalderProcessor& p) : proc (p) {}
        void refresh();
        void paint (juce::Graphics&) override;

    private:
        GalderProcessor& proc;
        Spectrum in, out;
    };

    //==========================================================================
    /** Interactive EQ: spectrum behind, response curve, draggable band nodes. */
    class EqGraph : public juce::Component
    {
    public:
        EqGraph (GalderProcessor& p);
        void refresh();
        void paint (juce::Graphics&) override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override;
        void mouseDoubleClick (const juce::MouseEvent&) override;
        void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

        int selected = 0;
        std::function<void (int)> onSelect;

    private:
        juce::Rectangle<float> plot() const { return getLocalBounds().toFloat().reduced (10.0f, 8.0f); }
        galder::EqBandParams band (int b) const;
        juce::Point<float> nodePos (int b) const;
        int hit (juce::Point<float>) const;
        juce::RangedAudioParameter* param (int b, const char* suffix) const;

        GalderProcessor& proc;
        Spectrum out;
        int dragging = -1;
        static constexpr float dbRange = 18.0f;
    };

    //==========================================================================
    /** Scrolling gain-reduction history with the current value. */
    class GrHistory : public juce::Component
    {
    public:
        GrHistory (std::function<float()> src, juce::String title, float rangeDb = 18.0f, bool bipolar = false)
            : source (std::move (src)), name (std::move (title)), range (rangeDb), twoSided (bipolar) {}
        void refresh (bool active);
        void paint (juce::Graphics&) override;

    private:
        std::function<float()> source;
        juce::String name;
        float range;
        bool twoSided;
        std::array<float, 240> hist {};
        int write = 0;
        bool on = true;
    };

    /** Pitch trace: detected (dim) vs corrected (bright) on a note grid, with scale notes highlighted. */
    class PitchDisplay : public juce::Component
    {
    public:
        explicit PitchDisplay (GalderProcessor& p) : proc (p) {}
        void refresh();
        void paint (juce::Graphics&) override;

    private:
        GalderProcessor& proc;
        struct Pt { float in = 0, out = 0; bool voiced = false; };
        std::array<Pt, 300> hist {};
        int write = 0;
        float centre = 60.0f;
    };

    /** Bars per band (stabilizer reductions or unmask lifts) over the output spectrum. */
    class BandBars : public juce::Component
    {
    public:
        BandBars (GalderProcessor& p, bool unmaskMode) : proc (p), unmask (unmaskMode) {}
        void refresh();
        void paint (juce::Graphics&) override;

    private:
        GalderProcessor& proc;
        bool unmask;
        Spectrum out;
        std::vector<float> shown;
    };

    /** Transfer curve of the saturation (mode + drive) and the measured heat. */
    class SatCurve : public juce::Component
    {
    public:
        explicit SatCurve (GalderProcessor& p) : proc (p) {}
        void refresh();
        void paint (juce::Graphics&) override;

    private:
        GalderProcessor& proc;
        int mode = -1; float drive = -1, heat = 0;
    };

    //==========================================================================
    /** Knobs / boxes / toggles for a list of parameters, flowed into rows. */
    class ControlGrid : public juce::Component
    {
    public:
        ControlGrid (GalderProcessor&, const juce::StringArray& ids, juce::Colour colour, bool compact = false);
        void resized() override;
        int preferredHeight (int width) const;

    private:
        struct Item { juce::String id; std::unique_ptr<juce::Component> comp; galder::Kind kind; };
        juce::Point<int> itemSize (galder::Kind) const;
        GalderProcessor& proc;
        bool compact;
        std::vector<Item> items;
        std::vector<std::unique_ptr<APVTS::SliderAttachment>> sAtt;
        std::vector<std::unique_ptr<APVTS::ComboBoxAttachment>> cAtt;
        std::vector<std::unique_ptr<APVTS::ButtonAttachment>> bAtt;
        std::vector<std::unique_ptr<juce::Label>> labels;
    };

    //==========================================================================
    /** Left column: Overview, Assistant and the chain (click = show, dot = on/off, drag = move). */
    class ModuleList : public juce::Component
    {
    public:
        static constexpr int pageOverview = -2, pageAssistant = -1;

        explicit ModuleList (GalderProcessor& p) : proc (p) {}
        void paint (juce::Graphics&) override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override;
        void mouseMove (const juce::MouseEvent&) override;
        void mouseExit (const juce::MouseEvent&) override { hover = -99; repaint(); }

        int selected = pageOverview;
        std::function<void (int)> onSelect;

    private:
        std::vector<int> rows() const;    // page ids in display order
        juce::Rectangle<int> rowBounds (int index) const;
        int rowAt (int y) const;
        juce::Rectangle<int> dotBounds (int index) const { return rowBounds (index).withWidth (26); }

        GalderProcessor& proc;
        int dragRow = -1, dragTarget = -1, hover = -99;
        bool dragged = false;
    };

    //==========================================================================
    /** Common page base. */
    class Page : public juce::Component
    {
    public:
        virtual void refresh() {}
    };

    class OverviewPage : public Page
    {
    public:
        explicit OverviewPage (GalderProcessor&);
        void refresh() override;
        void resized() override;
        void paint (juce::Graphics&) override;

    private:
        GalderProcessor& proc;
        OverviewDisplay display;
        struct Macro { std::unique_ptr<sbaudio::Knob> knob; std::unique_ptr<APVTS::SliderAttachment> att; int module; juce::String id; };
        std::vector<Macro> macros;
        juce::Rectangle<int> pitchBox, knobsBox;
    };

    class AssistantPage : public Page, private juce::AudioProcessorValueTreeState::Listener
    {
    public:
        explicit AssistantPage (GalderProcessor&);
        ~AssistantPage() override;
        void refresh() override;
        void resized() override;
        void paint (juce::Graphics&) override;

    private:
        void parameterChanged (const juce::String&, float) override { needsSuggestion = true; }
        void updateSuggestion();

        GalderProcessor& proc;
        juce::ComboBox style, space;
        sbaudio::Knob intensity { "INTENSITET" };
        std::unique_ptr<APVTS::ComboBoxAttachment> styleAtt, spaceAtt;
        std::unique_ptr<APVTS::SliderAttachment> intAtt;
        juce::TextButton listen { "LYTT" }, finish { "FERDIG" }, apply { "BRUK FORSLAG" }, undo { "ANGRE" };
        juce::Label status;
        juce::TextEditor notes;
        galder::Suggestion suggestion;
        galder::AnalysisResult result;
        bool haveResult = false;
        std::atomic<bool> needsSuggestion { false };
        galder::Assistant::State lastState = galder::Assistant::State::Idle;
        juce::Rectangle<int> controlsBox, resultBox, notesBox, progressBox;
    };

    /** Generic module page: header, optional display, control grid. */
    class ModulePage : public Page
    {
    public:
        ModulePage (GalderProcessor&, int module);
        void refresh() override;
        void resized() override;
        void paint (juce::Graphics&) override;

    private:
        GalderProcessor& proc;
        int module;
        juce::TextButton power;
        std::unique_ptr<APVTS::ButtonAttachment> powerAtt;
        std::unique_ptr<juce::Component> display;
        std::function<void()> refreshDisplay;
        std::unique_ptr<ControlGrid> grid;
        juce::Label extra;   // e.g. delay time, sidechain status
        juce::Rectangle<int> headerBox;
    };

    class EqPage : public Page
    {
    public:
        explicit EqPage (GalderProcessor&);
        void refresh() override;
        void resized() override;
        void paint (juce::Graphics&) override;

    private:
        void selectBand (int b);
        GalderProcessor& proc;
        juce::TextButton power;
        std::unique_ptr<APVTS::ButtonAttachment> powerAtt;
        EqGraph graph;
        juce::OwnedArray<juce::TextButton> bandButtons;
        std::unique_ptr<ControlGrid> grid;
        juce::Rectangle<int> headerBox;
    };

    class HarmonyPage : public Page
    {
    public:
        explicit HarmonyPage (GalderProcessor&);
        void refresh() override;
        void resized() override;
        void paint (juce::Graphics&) override;

    private:
        GalderProcessor& proc;
        juce::TextButton power;
        std::unique_ptr<APVTS::ButtonAttachment> powerAtt;
        std::unique_ptr<ControlGrid> global;
        std::array<std::unique_ptr<ControlGrid>, 4> voices;
        juce::Label keyInfo;
        juce::Rectangle<int> headerBox;
        std::array<juce::Rectangle<int>, 4> voiceBoxes;
    };
}
