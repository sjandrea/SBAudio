#pragma once

#include "Params.h"
#include <juce_dsp/juce_dsp.h>

/*  Vocal Assistant: listens to a stretch of the vocal (and the music on the sidechain, if any),
    analyses it and designs a processing chain for the chosen style, intensity and space.

    analyse() is pure (also used by the tests); suggest() turns an analysis into parameter values
    and plain-language notes, so style/intensity can be changed afterwards without listening again.
*/
namespace galder
{
    struct Resonance { float hz = 0.0f, excessDb = 0.0f; };

    struct AnalysisResult
    {
        bool valid = false;
        double sampleRate = 48000.0;
        float activeSeconds = 0.0f, totalSeconds = 0.0f;

        // level
        float medianDb = -100.0f, loudDb = -100.0f, quietDb = -100.0f, peakDb = -100.0f, noiseDb = -100.0f;
        float dynRangeDb = 0.0f, crestDb = 0.0f;

        // pitch
        float voicedRatio = 0.0f, lowMidi = 0.0f, highMidi = 0.0f, medianMidi = 0.0f, tuningCents = 0.0f;
        int key = 0, scale = Major; float keyConfidence = 0.0f;   // 0..1
        float keyShare = 0.0f;                                    // share of sung notes inside the key
        std::array<float, 12> pitchClasses {};

        // tone (1/3-octave bands relative to 1 kHz)
        static constexpr int numBands = 31;
        std::array<float, numBands> bandHz {}, bandDb {};
        std::vector<Resonance> resonances;
        float rumbleDb = -60.0f;

        // events
        float sibilanceDb = -40.0f, sibilanceHz = 6500.0f, sibilantShare = 0.0f;
        float plosivesPerMin = 0.0f, breathsPerMin = 0.0f;

        // sidechain
        bool hasMusic = false; float musicDb = -100.0f; float vocalToMusicDb = 0.0f;
    };

    struct Suggestion
    {
        std::vector<std::pair<juce::String, float>> values;   // param id -> plain value
        juce::StringArray notes;                              // human-readable reasons (Norwegian)
    };

    juce::String voiceTypeName (float medianMidi);
    juce::String midiName (float midi);

    AnalysisResult analyse (const float* vocal, int n, const float* music, double sampleRate);
    Suggestion suggest (const AnalysisResult&, int style, float intensity01, int space);

    //==========================================================================
    /** Capture (audio thread) + background analysis. */
    class Assistant : private juce::Thread
    {
    public:
        enum class State { Idle, Listening, Analysing, Done };

        Assistant() : juce::Thread ("Galder assistant") {}
        ~Assistant() override { stopThread (2000); }

        /** Message thread: start listening (allocates the capture buffers). */
        void startListening (double sampleRate, float maxSeconds = 60.0f, float targetActiveSeconds = 15.0f);
        /** Message thread: stop listening early and analyse what was captured. */
        void finishNow();
        void cancel();

        /** Audio thread: vocal (mono) and optional music (mono, may be nullptr). */
        void capture (const float* vocal, const float* music, int n) noexcept;

        State getState() const noexcept { return state.load(); }
        float getProgress() const noexcept;
        float getActiveSeconds() const noexcept { return (float) activeSamples.load() / (float) juce::jmax (1.0, sr); }

        AnalysisResult getResult() const { const juce::ScopedLock l (lock); return result; }
        bool hasResult() const { const juce::ScopedLock l (lock); return result.valid; }

    private:
        void run() override;

        juce::CriticalSection lock;
        AnalysisResult result;
        std::vector<float> vocalBuf, musicBuf;
        std::atomic<int> writePos { 0 };
        std::atomic<int64_t> activeSamples { 0 };
        std::atomic<bool> musicSeen { false };
        std::atomic<State> state { State::Idle };
        std::atomic<bool> analyseRequested { false }, capturing { false };
        double sr = 48000.0;
        int64_t targetActive = 0;
    };
}
