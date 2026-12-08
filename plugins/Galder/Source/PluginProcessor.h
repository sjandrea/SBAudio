#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_dsp/juce_dsp.h>
#include <sbaudio_common/sbaudio_common.h>
#include "Params.h"
#include "Dynamics.h"
#include "ToneModules.h"
#include "SpaceModules.h"
#include "PitchEngine.h"
#include "VocalAssistant.h"

class GalderProcessor : public juce::AudioProcessor,
                        private juce::AsyncUpdater,
                        private juce::ValueTree::Listener
{
public:
    GalderProcessor();
    ~GalderProcessor() override;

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
    double getTailLengthSeconds() const override { return 12.0; }

    int getNumPrograms() override;
    int getCurrentProgram() override { return currentProgram; }
    void setCurrentProgram (int) override;
    const juce::String getProgramName (int) override;
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    juce::AudioProcessorValueTreeState apvts;
    std::unique_ptr<sbaudio::PresetManager> presets;

    // ---- chain order (message thread)
    std::vector<int> getChain() const;
    void setChain (const std::vector<int>&);
    void resetChain() { setChain (galder::defaultChain()); }

    // ---- assistant (message thread)
    galder::Assistant assistant;
    void startAssistant();
    galder::Suggestion makeSuggestion() const;
    void applySuggestion (const galder::Suggestion&);
    bool canUndoAssistant() const { return undoState.isValid(); }
    void undoAssistant();
    bool hasSidechainSignal() const { return sidechainActive.load(); }

    /** Sets a parameter (plain value) as one host gesture. */
    void setParamPlain (const juce::String& id, float plain);

    // ---- metering (written by the audio thread)
    std::atomic<float> inPeakDb { -100.0f }, outPeakDb { -100.0f }, inRmsDb { -100.0f }, outRmsDb { -100.0f };
    std::atomic<float> lufsShort { -100.0f }, lufsMomentary { -100.0f };
    sbaudio::AnalyzerRing inRing, outRing;
    std::atomic<bool> sidechainActive { false };
    double getRate() const { return sr; }
    int getCurrentLatency() const { return currentLatency.load(); }

    // The DSP modules (public for meters/displays in the editor and for the tests)
    galder::PitchStage pitch;
    galder::BreathControl breath;
    galder::DePlosive plosive;
    galder::Gate gate;
    galder::LevelRider level;
    galder::Stabilizer stabilizer;
    galder::DynamicEq eq;
    galder::Compressor comp1, comp2;
    galder::DeEsser deesser;
    galder::SerialCompressor serial;
    galder::Saturation saturation;
    galder::Unmask unmask;
    galder::Dimension dimension;
    galder::Delay delay;
    galder::Reverb reverb;
    galder::Limiter limiter;

    bool isModuleOn (int m) const { return pOn[(size_t) m]->load() > 0.5f; }

private:
    void handleAsyncUpdate() override;
    void valueTreeRedirected (juce::ValueTree&) override { readChainFromState(); }
    void valueTreePropertyChanged (juce::ValueTree&, const juce::Identifier& id) override { if (id == chainId) readChainFromState(); }
    void readChainFromState();
    void processChunk (juce::AudioBuffer<float>&, int start, int n);
    int baseLatency() const { return limiter.getLatency() + saturation.getLatency(); }

    float v (const char* id) const noexcept;
    bool b (const char* id) const noexcept { return v (id) > 0.5f; }
    int ip (const char* id) const noexcept { return (int) std::lround (v (id)); }
    float vf (const char* fmt, int n, const char* suffix) const noexcept;   // e.g. vf ("eq%d_%s", 3, "freq")

    static inline const juce::Identifier chainId { "chain" };

    double sr = 48000.0;
    int maxBlock = 512;
    int currentProgram = 0;
    std::atomic<int> currentLatency { 0 };
    bool pitchActive = false;
    float switchFade = 1.0f;

    std::array<std::atomic<int>, galder::numModules> chain {};
    std::atomic<int> chainLength { 0 };

    std::array<std::atomic<float>*, galder::numModules> pOn {};
    std::vector<std::pair<const char*, std::atomic<float>*>> pmap;   // sorted by id (strcmp), no allocation on lookup

    // per-module crossfade when switched on/off (modules without their own fade)
    std::array<galder::Fader, galder::numModules> modFade;
    juce::AudioBuffer<float> tmp, dryBuf, scMono, captureBuf;
    std::array<galder::DelayLine, 2> dryDelay;
    juce::SmoothedValue<float, juce::ValueSmoothingTypes::Multiplicative> inGainS, outGainS;
    juce::SmoothedValue<float> mixS, widthS;

    // loudness (K-weighted)
    std::array<galder::Biquad, 2> kShelf, kHp;
    std::array<float, 30> lufsBlocks {};
    int lufsBlockPos = 0, lufsCount = 0;
    double lufsAcc = 0.0;
    int lufsSamples = 0;

    juce::ValueTree undoState;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GalderProcessor)
};
