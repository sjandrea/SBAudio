#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "Params.h"
#include "FxRack.h"   // numFxSlots

/*  MIDI CC → parameter mapping for Nordlys (MIDI Learn + a ready-made Roland Fantom layout).

    - One CC can drive one parameter (absolute: CC 0–127 = the parameter's full range) or several
      parameters at once (relative: the knob nudges every target by the same amount, so layers that sit
      at different values keep their difference instead of all jumping to the knob position).
    - The map is changed on the message thread only; the audio thread reads it under a try-lock and calls
      setValueNotifyingHost, so Logic sees the moves (and can record them as automation).
    - Learning: the UI arms a target, the audio thread reports the first learnable CC it sees, and a timer
      on the message thread completes the assignment.
    - The map is stored in the project and also written to a file that new Nordlys instances start from.
      With no such file (first run) the Roland Fantom layout is used, so a Fantom works without any setup.
    - "Koble til Fantom" (the wizard): Nordlys asks for knob 1–8 and slider 1–8 in turn and takes whatever CC
      each one sends, so the Fantom needs no CC set-up. Nothing changes until the last step (or cancel).
*/
namespace nordlys
{
    class MidiMap : private juce::Timer
    {
    public:
        struct Entry
        {
            int cc = -1;
            juce::StringArray ids;   // parameter IDs; more than one = relative control
        };

        explicit MidiMap (juce::AudioProcessorValueTreeState& s) : apvts (s)
        {
            if (! loadDefaultFile())
                setEntries (fantomLayout(), false);   // first run: the Fantom layout, so it works out of the box
        }

        ~MidiMap() override { stopTimer(); }

        //======================================================================
        // CCs that keep their usual meaning and can't be learned
        static bool isLearnable (int cc)
        {
            return cc >= 0 && cc < 120 && cc != 0 && cc != 32 && cc != 64        // bank select, sustain
                && cc != 6 && cc != 38 && ! (cc >= 96 && cc <= 101);           // data entry / RPN / NRPN
        }

        /** Audio thread: apply mapped CCs and catch the CC for a pending learn. */
        void process (const juce::MidiBuffer& midi)
        {
            for (const auto meta : midi)
            {
                const auto m = meta.getMessage();
                if (! m.isController()) continue;
                const int cc = m.getControllerNumber();
                const int val = m.getControllerValue();
                if (! isLearnable (cc)) continue;

                if (learning.load())
                {
                    learnedCc.store (cc);
                    learning.store (false);
                }

                const juce::SpinLock::ScopedTryLockType lock (tableLock);
                if (! lock.isLocked()) continue;
                auto& t = table[(size_t) cc];
                const int last = lastValue[(size_t) cc];
                lastValue[(size_t) cc] = val;
                if (t.num == 1)
                {
                    const float v = (float) val / 127.0f;
                    if (std::abs (t.params[0]->getValue() - v) > 1.0e-5f)
                        t.params[0]->setValueNotifyingHost (v);
                }
                else if (t.num > 1 && last >= 0 && last != val)
                {
                    const float d = (float) (val - last) / 127.0f;
                    for (int i = 0; i < t.num; ++i)
                    {
                        auto* p = t.params[(size_t) i];
                        // knob at an end stop = parameter at the same end, so the layers can be brought back in line
                        const float v = val == 0 ? 0.0f : val == 127 ? 1.0f : juce::jlimit (0.0f, 1.0f, p->getValue() + d);
                        p->setValueNotifyingHost (v);
                    }
                }
            }
        }

        //======================================================================
        // Message thread
        std::vector<Entry> getEntries() const { return entries; }

        int ccFor (const juce::String& id) const
        {
            for (auto& e : entries)
                if (e.ids.contains (id)) return e.cc;
            return -1;
        }

        void setEntries (std::vector<Entry> newEntries, bool saveAsDefault = true)
        {
            std::sort (newEntries.begin(), newEntries.end(), [] (auto& a, auto& b) { return a.cc < b.cc; });
            entries = std::move (newEntries);
            rebuild();
            if (saveAsDefault) saveDefaultFile();
            ++version;
        }

        void assign (int cc, const juce::StringArray& ids)
        {
            auto e = entries;
            for (auto& x : e)                        // a parameter follows one CC only
                for (auto& id : ids) x.ids.removeString (id);
            e.erase (std::remove_if (e.begin(), e.end(), [cc] (auto& x) { return x.cc == cc || x.ids.isEmpty(); }), e.end());
            e.push_back ({ cc, ids });
            setEntries (std::move (e));
        }

        void remove (const juce::String& id)
        {
            auto e = entries;
            for (auto& x : e) x.ids.removeString (id);
            e.erase (std::remove_if (e.begin(), e.end(), [] (auto& x) { return x.ids.isEmpty(); }), e.end());
            setEntries (std::move (e));
        }

        void clear() { setEntries ({}); }

        /** Arm MIDI Learn: the next CC that arrives is assigned to these parameters. */
        void startLearning (const juce::StringArray& ids)
        {
            wizard.clear();
            learnIds = ids;
            learnedCc.store (-1);
            learning.store (true);
            startTimerHz (20);
            ++version;
        }

        void cancelLearning()
        {
            learning.store (false);
            learnIds.clear();
            stopTimer();
            ++version;
        }

        bool isLearning() const { return learnIds.size() > 0; }
        juce::StringArray getLearnIds() const { return learnIds; }

        //======================================================================
        // "Koble til Fantom": learn all Fantom controls in one go
        struct WizardStep { juce::String control; juce::StringArray ids; };

        void startWizard()
        {
            learnIds.clear();
            wizard = fantomSteps();
            wizardPos = 0;
            wizardResult.clear();
            wizardDuplicate = false;
            stepStartMs = juce::Time::getMillisecondCounter();
            learnedCc.store (-1);
            learning.store (true);
            startTimerHz (20);
            ++version;
        }

        void wizardSkip()
        {
            if (! isWizardActive()) return;
            wizardDuplicate = false;
            advanceWizard();
        }

        void cancelWizard()
        {
            if (! isWizardActive()) return;
            wizard.clear();
            wizardResult.clear();
            learning.store (false);
            stopTimer();
            ++version;
        }

        bool isWizardActive() const          { return ! wizard.empty(); }
        int wizardIndex() const              { return wizardPos; }
        int wizardCount() const              { return (int) wizard.size(); }
        WizardStep wizardCurrent() const     { return isWizardActive() ? wizard[(size_t) wizardPos] : WizardStep {}; }
        bool wizardLastWasDuplicate() const  { return wizardDuplicate; }   // last CC was already taken by an earlier control
        int wizardLearnedCount() const       { return (int) wizardResult.size(); }

        /** Message thread: completes a pending learn / wizard step (also called by the timer). */
        void poll()
        {
            const int cc = learnedCc.exchange (-1);
            if (cc < 0) return;

            if (isWizardActive())
            {
                const bool taken = std::any_of (wizardResult.begin(), wizardResult.end(), [cc] (auto& e) { return e.cc == cc; });
                if (taken)
                {
                    // the knob that was just learned is usually still moving: ignore it for a moment. After that
                    // (or for any other used CC) tell the user, e.g. PAN/LEVEL mode where every knob sends CC 10
                    const bool stillMoving = ! wizardResult.empty() && wizardResult.back().cc == cc
                                          && juce::Time::getMillisecondCounter() - stepStartMs < 1200;
                    if (! stillMoving && ! wizardDuplicate)
                    {
                        wizardDuplicate = true;
                        ++version;
                    }
                    learning.store (true);
                    return;
                }
                wizardDuplicate = false;
                wizardResult.push_back ({ cc, wizard[(size_t) wizardPos].ids });
                advanceWizard();
                return;
            }

            const auto ids = learnIds;
            learnIds.clear();
            stopTimer();
            assign (cc, ids);
        }

        std::atomic<int> version { 0 };   // bumped when the map or learn state changes (the editor polls it)

        //======================================================================
        static constexpr const char* tag = "MIDIMAP";

        juce::ValueTree toTree() const
        {
            juce::ValueTree t (tag);
            for (auto& e : entries)
                t.appendChild (juce::ValueTree ("CC", { { "cc", e.cc }, { "ids", e.ids.joinIntoString (",") } }), nullptr);
            return t;
        }

        void fromTree (const juce::ValueTree& t, bool saveAsDefault)
        {
            std::vector<Entry> e;
            for (auto c : t)
            {
                Entry x;
                x.cc = c.getProperty ("cc", -1);
                for (auto& id : juce::StringArray::fromTokens (c.getProperty ("ids").toString(), ",", {}))
                    if (apvts.getParameter (id) != nullptr) x.ids.add (id);
                if (isLearnable (x.cc) && x.ids.size() > 0) e.push_back (x);
            }
            setEntries (std::move (e), saveAsDefault);
        }

        static inline juce::File testFile;   // tests point this at a temp file so the user's map is never touched

        static juce::File defaultFile()
        {
            if (testFile != juce::File()) return testFile;
            return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)   // ~/Library on macOS
                       .getChildFile ("Application Support").getChildFile ("SB Audio").getChildFile ("Nordlys").getChildFile ("MidiMap.xml");
        }

        /** Ready-made layout for Roland Fantom: set the Fantom's knobs 1–8 and sliders 1–8 to send these CCs
            (see the README). Knobs use the General MIDI "sound controller" numbers Roland uses by default. */
        struct FantomControl { const char* control; int cc; };
        static constexpr FantomControl fantomKnobs[8]   { { "Knott 1", 74 }, { "Knott 2", 71 }, { "Knott 3", 73 }, { "Knott 4", 72 },
                                                          { "Knott 5", 75 }, { "Knott 6", 76 }, { "Knott 7", 91 }, { "Knott 8", 94 } };
        static constexpr FantomControl fantomSliders[8] { { "Slider 1", 16 }, { "Slider 2", 17 }, { "Slider 3", 18 }, { "Slider 4", 19 },
                                                          { "Slider 5", 20 }, { "Slider 6", 21 }, { "Slider 7", 22 }, { "Slider 8", 23 } };

        /** The wizard's steps: knob 1–8, then slider 1–8, with the same targets as fantomLayout(). */
        static std::vector<WizardStep> fantomSteps()
        {
            const auto layout = fantomLayout();
            std::vector<WizardStep> steps;
            auto add = [&] (const FantomControl& c)
            {
                for (auto& e : layout)
                    if (e.cc == c.cc) steps.push_back ({ juce::String (juce::CharPointer_UTF8 (c.control)), e.ids });
            };
            for (auto& c : fantomKnobs)   add (c);
            for (auto& c : fantomSliders) add (c);
            return steps;
        }

        static std::vector<Entry> fantomLayout()
        {
            auto allLayers = [] (const char* name)
            {
                juce::StringArray ids;
                for (int l = 0; l < numLayers; ++l) ids.add (layerId (l, name));
                return ids;
            };
            std::vector<Entry> e {
                { 74, allLayers (lp::cutoff) },
                { 71, allLayers (lp::reso) },
                { 73, allLayers (lp::aA) },
                { 72, allLayers (lp::aR) },
                { 75, { ParamIDs::orbX } },
                { 76, { ParamIDs::orbY } },
                { 91, { ParamIDs::revMix } },
                { 94, { ParamIDs::dlyMix } } };
            for (int l = 0; l < numLayers; ++l) e.push_back ({ 16 + l, { layerId (l, lp::level) } });
            for (int f = 0; f < numFxSlots; ++f) e.push_back ({ 20 + f, { fxId (f, fxp::mix) } });
            return e;
        }

    private:
        struct Slot
        {
            int num = 0;
            std::array<juce::RangedAudioParameter*, 8> params {};
        };

        void rebuild()
        {
            std::array<Slot, 128> t {};
            for (auto& e : entries)
            {
                auto& s = t[(size_t) e.cc];
                for (auto& id : e.ids)
                    if (auto* p = apvts.getParameter (id); p != nullptr && s.num < (int) s.params.size())
                        s.params[(size_t) s.num++] = p;
            }
            const juce::SpinLock::ScopedLockType lock (tableLock);
            table = t;
        }

        void timerCallback() override { poll(); }

        void advanceWizard()
        {
            if (++wizardPos < (int) wizard.size())
            {
                stepStartMs = juce::Time::getMillisecondCounter();
                learnedCc.store (-1);
                learning.store (true);
                ++version;
                return;
            }
            // done: the learned controls replace the map (all skipped = keep the old map)
            auto result = std::move (wizardResult);
            wizard.clear();
            wizardResult.clear();
            learning.store (false);
            stopTimer();
            if (! result.empty()) setEntries (std::move (result));
            else ++version;
        }

        bool loadDefaultFile()
        {
            const auto f = defaultFile();
            if (! f.existsAsFile()) return false;
            if (auto xml = juce::XmlDocument::parse (f))
                fromTree (juce::ValueTree::fromXml (*xml), false);
            return true;   // an existing file wins, even an empty map ("Fjern alle koblinger")
        }

        void saveDefaultFile() const
        {
            auto f = defaultFile();
            f.getParentDirectory().createDirectory();
            if (auto xml = toTree().createXml())
                xml->writeTo (f);
        }

        juce::AudioProcessorValueTreeState& apvts;
        std::vector<Entry> entries;
        juce::StringArray learnIds;
        std::vector<WizardStep> wizard;
        std::vector<Entry> wizardResult;
        int wizardPos = 0;
        bool wizardDuplicate = false;
        juce::uint32 stepStartMs = 0;

        juce::SpinLock tableLock;
        std::array<Slot, 128> table {};
        std::array<int, 128> lastValue = [] { std::array<int, 128> a {}; a.fill (-1); return a; }();
        std::atomic<bool> learning { false };
        std::atomic<int> learnedCc { -1 };
    };
}
