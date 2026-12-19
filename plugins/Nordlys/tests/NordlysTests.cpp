// Nordlys tests: MIDI map (first-run Fantom layout, saved map wins) and the "Koble til Fantom" wizard.
// Built and run by scripts/build.sh; any failed check fails the build. Never touches the user's MidiMap.xml.

#include "PluginProcessor.h"
#include "PluginEditor.h"

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter();
using juce::String;

namespace
{
    int failures = 0, checks = 0;

    void check (bool ok, const char* what, const juce::String& detail = {})
    {
        ++checks;
        if (! ok) ++failures;
        printf ("  [%s] %s  %s\n", ok ? " OK " : "FEIL", what, detail.toRawUTF8());
    }

    juce::MidiBuffer cc (int number, int value)
    {
        juce::MidiBuffer b;
        b.addEvent (juce::MidiMessage::controllerEvent (1, number, value), 0);
        return b;
    }

    std::unique_ptr<NordlysProcessor> makeProc()
    {
        return std::unique_ptr<NordlysProcessor> (static_cast<NordlysProcessor*> (createPluginFilter()));
    }

    // a control is moved: a few CC values, then the message thread picks it up
    void move (nordlys::MidiMap& m, int number)
    {
        for (int v : { 60, 61, 62 }) m.process (cc (number, v));
        m.poll();
    }
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI init;
    const auto tmp = juce::File::createTempFile ("NordlysMidiMap.xml");
    nordlys::MidiMap::testFile = tmp;
    tmp.deleteFile();

    printf ("\n== Standardoppsett\n");
    {
        auto p = makeProc();
        const auto e = p->midiMap.getEntries();
        check (e.size() == nordlys::MidiMap::fantomLayout().size(), "uten lagret fil: Fantom-oppsettet er på", String (e.size()) + " koblinger");
        check (p->midiMap.ccFor (ParamIDs::orbX) == 75, "knott 5 (CC 75) styrer Orb X");
        check (! tmp.existsAsFile(), "standardoppsettet skrives ikke til fil før brukeren endrer noe");

        p->midiMap.process (cc (75, 127));
        check (p->apvts.getParameter (ParamIDs::orbX)->getValue() > 0.99f, "CC 75 = 127 flytter Orb X helt ut");

        p->midiMap.clear();
    }
    {
        auto p = makeProc();
        check (p->midiMap.getEntries().empty(), "«Fjern alle koblinger» huskes (lagret tom fil vinner)");
    }

    printf ("\n== Koble til Fantom\n");
    {
        auto p = makeProc();
        auto& m = p->midiMap;
        m.setEntries ({ { 5, { ParamIDs::revMix } } });
        const int n = (int) nordlys::MidiMap::fantomSteps().size();
        check (n == 16, "veiviseren har 16 steg (8 knotter + 8 slidere)", String (n));

        m.startWizard();
        check (m.isWizardActive() && m.wizardIndex() == 0, "veiviseren starter på steg 1", m.wizardCurrent().control);

        move (m, 30);                                   // knob 1
        check (m.wizardIndex() == 1, "første kontroll lært, går videre");
        move (m, 30);                                   // knob 1 still moving: ignored, no warning yet
        check (m.wizardIndex() == 1 && ! m.wizardLastWasDuplicate(), "samme knott som beveger seg videre ignoreres");
        move (m, 31);                                   // knob 2
        move (m, 30);                                   // knob 1 again (already used) → warning
        check (m.wizardIndex() == 2 && m.wizardLastWasDuplicate(), "en brukt kontroll gir advarsel og hopper ikke videre");
        m.wizardSkip();                                 // skip knob 3
        check (m.wizardIndex() == 3 && ! m.wizardLastWasDuplicate(), "Hopp over går til neste steg");
        check (m.ccFor (ParamIDs::revMix) == 5, "gamle koblinger gjelder til veiviseren er ferdig");

        for (int i = 3; i < n; ++i) move (m, 40 + i);
        check (! m.isWizardActive(), "veiviseren avsluttes etter siste steg");
        const auto steps = nordlys::MidiMap::fantomSteps();
        check (m.ccFor (steps[0].ids[0]) == 30 && m.ccFor (steps[1].ids[0]) == 31, "knott 1 og 2 fikk CC-ene de sendte");
        check (m.ccFor (steps[2].ids[0]) == -1, "hoppet over kontroll har ingen kobling");
        check (m.ccFor (ParamIDs::revMix) == 40 + 6, "knott 7 → reverb mix (gammel kobling erstattet)");
        check ((int) m.getEntries().size() == n - 1, "15 koblinger etter ett hopp over", String (m.getEntries().size()));

        // the learned map drives the parameters
        m.process (cc (31, 0));
        m.process (cc (31, 127));
        check (p->apvts.getParameter (steps[1].ids[0])->getValue() > 0.99f, "lært knott styrer parameteren");
    }
    {
        auto p = makeProc();
        check ((int) p->midiMap.getEntries().size() == 15, "det lærte oppsettet lagres for nye instanser");
        auto& m = p->midiMap;
        m.startWizard();
        move (m, 90);
        m.cancelWizard();
        check (! m.isWizardActive() && (int) m.getEntries().size() == 15, "Avbryt beholder det gamle oppsettet");
        m.startWizard();
        for (int i = 0; i < 16; ++i) m.wizardSkip();
        check ((int) m.getEntries().size() == 15, "alt hoppet over = gamle oppsettet beholdes");
    }

    // NordlysTests snapshot <file.png>: picture of the wizard (step 3, after a warning) for checking the layout
    if (argc > 2 && juce::String (argv[1]) == "snapshot")
    {
        auto p = makeProc();
        auto& m = p->midiMap;
        std::unique_ptr<juce::AudioProcessorEditor> ed (p->createEditor());
        ed->setSize (NordlysEditor::designW, NordlysEditor::designH);
        m.startWizard();
        move (m, 30); move (m, 31);
        juce::MessageManager::getInstance()->runDispatchLoopUntil (300);
        juce::File out (juce::File::getCurrentWorkingDirectory().getChildFile (argv[2]));
        out.deleteFile();
        juce::FileOutputStream os (out);
        juce::PNGImageFormat().writeImageToStream (ed->createComponentSnapshot (ed->getLocalBounds()), os);
        m.cancelWizard();
    }

    tmp.deleteFile();
    printf ("\n%d av %d sjekker OK\n", checks - failures, checks);
    return failures == 0 ? 0 : 1;
}
