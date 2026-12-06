#pragma once

namespace sbaudio
{
    /** Inline "save preset" dialog drawn over the whole editor. */
    class PresetSaveOverlay : public juce::Component
    {
    public:
        PresetSaveOverlay();
        void show (const juce::String& initialName);
        void paint (juce::Graphics&) override;
        void resized() override;
        void mouseDown (const juce::MouseEvent&) override { setVisible (false); }

        std::function<void (const juce::String&)> onSave;
        std::function<bool (const juce::String&)> exists;

    private:
        juce::Rectangle<int> box() const;
        void updateHint();
        juce::TextEditor name;
        juce::TextButton saveBtn { "LAGRE" }, cancelBtn { "AVBRYT" };
        juce::Label hint;
    };

    /** Search-as-you-type preset browser drawn over the whole editor.
        Click = load and keep browsing, double-click / Enter = load and close, Esc = close. */
    class PresetSearchOverlay : public juce::Component, private juce::ListBoxModel
    {
    public:
        explicit PresetSearchOverlay (PresetManager&);
        void show();
        void paint (juce::Graphics&) override;
        void resized() override;
        void mouseDown (const juce::MouseEvent&) override { setVisible (false); }

        /** Called after a preset has been loaded from the list. */
        std::function<void()> onPresetLoaded;

    private:
        struct Field : juce::TextEditor
        {
            std::function<bool (const juce::KeyPress&)> onKey;
            bool keyPressed (const juce::KeyPress& k) override { return (onKey && onKey (k)) || juce::TextEditor::keyPressed (k); }
        };

        int getNumRows() override { return (int) hits.size(); }
        void paintListBoxItem (int row, juce::Graphics&, int w, int h, bool selected) override;
        void listBoxItemClicked (int row, const juce::MouseEvent&) override { loadRow (row, false); }
        void listBoxItemDoubleClicked (int row, const juce::MouseEvent&) override { loadRow (row, true); }
        void returnKeyPressed (int row) override { loadRow (row, true); }

        juce::Rectangle<int> box() const;
        void updateHits();
        void loadRow (int row, bool close);

        PresetManager& presets;
        Field query;
        juce::ListBox list;
        juce::TextButton closeBtn { "LUKK" };
        juce::Label countLabel;
        std::vector<PresetManager::Entry> all, hits;
    };

    /** Preset strip:  < [preset name ▾] > [search]  LAGRE
        Call attachOverlayTo (editor) once, and keep the overlay sized to the editor
        with getOverlay().setBounds (getLocalBounds()) in the editor's resized(). */
    class PresetBar : public juce::Component, private juce::Timer
    {
    public:
        explicit PresetBar (PresetManager&);
        ~PresetBar() override;

        void attachOverlayTo (juce::Component& editor);
        PresetSaveOverlay& getOverlay() { return overlay; }
        void refresh();

        /** Called after the user loads a preset from the bar. */
        std::function<void()> onPresetLoaded;

        void resized() override;

    private:
        void timerCallback() override;
        void showMenu();
        void showSearch();

        struct SearchButton : juce::Button
        {
            SearchButton() : juce::Button ("search") {}
            void paintButton (juce::Graphics&, bool over, bool down) override;
        };

        PresetManager& presets;
        juce::TextButton prevBtn { "<" }, nextBtn { ">" }, nameBtn, saveBtn { "LAGRE" };
        SearchButton searchBtn;
        PresetSaveOverlay overlay;
        PresetSearchOverlay search;
        juce::String shown;
        bool shownFactory = false;
    };
}
