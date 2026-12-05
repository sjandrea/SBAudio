#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <sbaudio_common/sbaudio_common.h>
#include "Modules.h"
#include <map>
#include <set>

namespace renske
{
    /** One suggestion from the assistant: a sentence and the parameter values it would set. */
    struct Suggestion
    {
        juce::String text;
        std::vector<std::pair<juce::String, float>> values;
    };
}

class RenskeProcessor : public juce::AudioProcessor, private juce::AsyncUpdater
{
public:
    RenskeProcessor();
    ~RenskeProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.2; }

    int getNumPrograms() override;
    int getCurrentProgram() override { return currentProgram; }
    void setCurrentProgram (int) override;
    const juce::String getProgramName (int) override;
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    //==========================================================================
    juce::AudioProcessorValueTreeState apvts;
    std::unique_ptr<sbaudio::PresetManager> presets;
    renske::Shared shared;

    std::atomic<float> meterIn { 0.0f }, meterOut { 0.0f };   // peak since last GUI read
    std::atomic<bool> sidechainActive { false };

    // noise profile
    void startLearn()  { shared.learnCommand = 1; }
    void finishLearn() { shared.learnCommand = 2; }
    void cancelLearn() { shared.learnCommand = 3; }
    bool hasNoiseProfile() const { return profileAvailable.load(); }

    /** "Learn away" a sound from a marked area of the spectrogram (message thread): the frames
        numbered from..to (Shared::colsId) and the band loHz..hiHz become the De-noise profile
        (add = combine with the profile there already is). Turns De-noise on with the learned profile.
        Returns the seconds learned, 0 if those frames are no longer stored. */
    double learnFromSelection (std::int64_t from, std::int64_t to, float loHz, float hiHz, bool add);

    // assistant
    static constexpr float analysisSeconds = 10.0f;
    void startAnalysis();
    void stopAnalysis() { shared.analyse = 0; }
    bool isAnalysing() const { return shared.analyse.load() != 0; }
    float analysisProgress() const { return juce::jlimit (0.0f, 1.0f, shared.anSeconds.load() / analysisSeconds); }
    std::vector<renske::Suggestion> makeSuggestions() const;
    void applySuggestions (const std::vector<renske::Suggestion>&);

    int getTotalLatency() const { return latencyNow.load(); }
    bool isLowLatency() const { return lowActive.load(); }

    /** Monitoring: listen only to what one module removes (index from Shared::Module, -1 = off).
        Not saved and not automatable: the editor resets it when it closes. */
    std::atomic<int> soloModule { -1 };
    static bool isSpectral (int module) { return module >= renske::Shared::mBleed; }   // De-bleed .. Publikum

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    renske::Settings readSettings() const;
    // StringRef lookup: no String is built (and nothing is allocated) on the audio thread
    float p (const char* id) const { return apvts.getRawParameterValue (id)->load(); }
    void setParam (const juce::String& id, float plainValue);

    void handleAsyncUpdate() override { setLatencySamples (latencyNow.load()); }
    void applyPathChange();
    static renske::Settings onlyModule (const renske::Settings&, int module);

    renske::ClickStage clickStage, clickStageLow;
    renske::DelayLine soloAlign;                 // input delayed by the click stage (solo of its modules)
    juce::AudioBuffer<float> scratch;            // analysis copy / solo "before"
    std::atomic<int> latencyNow { 0 };
    std::atomic<bool> lowActive { false };
    int soloActive = -1;
    float pathGain = 1.0f;                       // short fade when low latency or solo changes
    renske::HumStage humStage;
    renske::PlosiveStage plosiveStage;
    renske::SpectralStage spectral;
    renske::DelayLine dryDelay;
    juce::AudioBuffer<float> dry;
    juce::SmoothedValue<float> outGain, mixGain, deltaGain;
    int latency = 0;
    double sr = 44100.0;


    // noise profile handover (message thread <-> audio thread)
    juce::SpinLock profileLock;
    std::vector<float> savedProfile;      // last learned profile (dB not used: linear power per bin)
    std::vector<float> pendingProfile;    // from setStateInformation, applied on the audio thread
    std::atomic<bool> pendingProfileFlag { false };
    std::atomic<bool> profileAvailable { false };
    int seenProfileVersion = 0;

    int currentProgram = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (RenskeProcessor)
};
