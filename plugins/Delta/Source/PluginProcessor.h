#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <sbaudio_common/sbaudio_common.h>
#include "RoformerDsp.h"
#include "Session.h"
#include "AraSupport.h"

// NB: parameter IDs must never change once the plugin is in use (Logic projects/automation).
//   <stem>_level, <stem>_pan, <stem>_mute, <stem>_solo   for stem in vocals, backing, drums, bass, guitar, piano, other
//   output, listen
namespace ParamIDs
{
    inline juce::String level (int stem) { return juce::String (delta::stemInfo (stem).key) + "_level"; }
    inline juce::String pan   (int stem) { return juce::String (delta::stemInfo (stem).key) + "_pan"; }
    inline juce::String mute  (int stem) { return juce::String (delta::stemInfo (stem).key) + "_mute"; }
    inline juce::String solo  (int stem) { return juce::String (delta::stemInfo (stem).key) + "_solo"; }
    inline constexpr const char* output = "output";
    inline constexpr const char* listen = "listen";   // 0 = stems, 1 = original input
}

class DeltaProcessor : public juce::AudioProcessor
                     #if JucePlugin_Enable_ARA
                      , public juce::AudioProcessorARAExtension
                     #endif
{
public:
    DeltaProcessor();
    ~DeltaProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override;
    int getCurrentProgram() override { return currentProgram; }
    void setCurrentProgram (int) override;
    const juce::String getProgramName (int) override;
    void changeProgramName (int, const juce::String&) override {}

    void updateTrackProperties (const TrackProperties&) override;   // the Logic track's name (for file names)

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    //==========================================================================
    // Message-thread API used by the editor.

    struct JobStatus
    {
        bool busy = false;
        float progress = 0.0f;
        juce::String text, error;
    };
    JobStatus getJobStatus() const;
    void cancelJob();

    /** Recording from the host timeline (like Melodyne's "transfer"). */
    void startCapture();
    void stopCapture (bool separateNow);
    void cancelCapture();                              // stop without keeping anything
    /** Delta arms the recording by itself when it is inserted without stems (outside ARA). */
    bool isAutoCapture() const noexcept { return autoCapture.load(); }
    bool isCapturing() const noexcept { return captureArmed.load(); }
    double getCapturedSeconds() const noexcept { return capturedSeconds.load(); }
    double getPreSeparatedSeconds() const noexcept { return preSeparatedSeconds.load(); }   // already separated while recording
    bool hasPendingSource() const;
    juce::String getPendingSourceName() const;

    void loadFile (const juce::File&);
    void separate();                                   // pending source -> new session

    delta::RenderSettings getRenderSettings() const;
    void setRenderSettings (const delta::RenderSettings&); // re-renders the current session if needed

    std::shared_ptr<const delta::Session> getSession() const;
    void clearSession();
    void deleteOtherSessions();
    void exportStems (const juce::File& folder, bool includeMix);

    // stems on their own tracks in Logic: files padded to start at bar 1, dragged in all at once
    void prepareLogicTracks();                         // async; status line says when ready
    juce::StringArray getLogicTrackFiles() const;      // empty until prepared for the current stems
    bool hasLogicTracks() const;                       // same, without touching the disk (for the UI)
    void setStatus (const juce::String& text, float progress);
    void setTrackMuted (bool);                         // Delta's own track silent (the original muted)
    bool isTrackMuted() const noexcept { return trackMuted.load(); }

    /** ARA (Logic, …): the regions on the track are read directly and separated automatically. */
    bool isAraMode() const noexcept;
    int getAraRegionCount() const noexcept { return araRegionCount.load(); }
    bool isAraSessionCurrent() const;                  // the stems match the track's regions as they are now

    // Preview transport (used when the host is stopped)
    void setPreviewPlaying (bool);
    bool isPreviewPlaying() const noexcept { return previewPlaying.load(); }
    void seek (double seconds);                         // session time
    void setLoop (double startSec, double endSec, bool enabled);
    bool isLoopOn() const noexcept { return loopOn.load(); }
    juce::Range<double> getLoop() const;
    double getPlayPositionSeconds() const;             // session time (follows the host when it plays)
    bool isHostPlaying() const noexcept { return hostPlaying.load(); }
    double getHostSampleRate() const noexcept { return hostRate.load(); }

    std::array<std::atomic<float>, delta::numStems> stemMeters;   // peak since last read (GUI resets)

    juce::AudioProcessorValueTreeState apvts;
    std::unique_ptr<sbaudio::PresetManager> presets;

    // for tests
    void setNetworkForTesting (std::shared_ptr<delta::StemNetwork>);
    void setMaskNetworkForTesting (std::shared_ptr<delta::MaskNetwork>);
    bool waitForIdle (int timeoutMs);
    std::function<void()> onSessionChanged;            // called on the message thread

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

    //==========================================================================
    class Worker : public juce::Thread
    {
    public:
        Worker() : juce::Thread ("Delta worker") {}
        ~Worker() override { stopThread (60000); }
        void add (std::function<void()> job);
        void run() override;
        bool idle() const;
        std::atomic<bool> cancel { false };
    private:
        juce::CriticalSection lock;
        std::deque<std::function<void()>> jobs;
        juce::WaitableEvent wake;
        std::atomic<bool> running { false };
    };

    struct Source
    {
        juce::AudioBuffer<float> audio;
        double sampleRate = 44100.0;
        juce::String name;
        juce::int64 timelineStart = 0;
        bool fromCapture = false;
        juce::int64 araKey = 0;
    };

    // capture: audio thread -> ring -> capture thread -> growing buffer
    class CaptureThread : public juce::Thread
    {
    public:
        explicit CaptureThread (DeltaProcessor& p) : juce::Thread ("Delta capture"), owner (p) {}
        void run() override;
        DeltaProcessor& owner;
    };
    void drainCapture();

    // separating while recording (RoFormer): every chunk that has been wholly recorded is
    // separated at once, so only the last few are left when Logic stops
    struct PreSeparation
    {
        std::shared_ptr<delta::MaskNetwork> net;
        delta::MaskedPrefix prefix;
        int overlaps = 2;
        double rate = 44100.0;
        juce::int64 capStart = -1;
        std::vector<float> mixL, mixR;   // the recording at 44.1 kHz, as far as it is final
    };
    class PreSeparator : public juce::Thread
    {
    public:
        explicit PreSeparator (DeltaProcessor& p) : juce::Thread ("Delta pre-separation"), owner (p) {}
        void run() override;
        DeltaProcessor& owner;
        std::atomic<bool> discard { false };
    };
    void startPreSeparation();
    std::unique_ptr<PreSeparation> takePreSeparation();   // stops the thread (after its current chunk)

    // ARA: watch the track's regions on the message thread and separate when they change
    struct AraWatcher : public juce::Timer
    {
        explicit AraWatcher (DeltaProcessor& p) : owner (p) {}
        void timerCallback() override { owner.araTick(); }
        DeltaProcessor& owner;
    };
    void araTick();
    void autoCaptureTick();
    bool startAraSeparation (bool force);
    bool renderOriginalAra (juce::AudioBuffer<float>&);
    bool araRegionsUnchanged() const noexcept;

    void setError (const juce::String&);
    bool jobProgress (float lo, float hi, float p);
    std::shared_ptr<delta::StemNetwork> acquireNetwork (juce::String& error);
    std::shared_ptr<delta::MaskNetwork> acquireMaskNetwork (bool showStatus = true);

    void runSeparation (std::shared_ptr<Source>, delta::RenderSettings);
    bool renderSession (delta::Session& session, int newVersion, const delta::RenderSettings&, float lo, float hi);
    void installSession (std::shared_ptr<delta::Session>);
    void loadSessionAsync (const juce::String& id);
    static bool saveAnalysis (const delta::Analysis&, const juce::File&);
    static std::shared_ptr<delta::Analysis> loadAnalysis (const juce::File&);

    //==========================================================================
    Worker worker;
    std::shared_ptr<delta::StemNetwork> testNetwork;
    std::shared_ptr<delta::MaskNetwork> testMaskNetwork;

    mutable juce::CriticalSection statusLock;
    JobStatus status;

    mutable juce::CriticalSection sessionHolderLock;
    std::shared_ptr<delta::Session> session;          // message/worker threads
    juce::SpinLock audioSessionLock;
    delta::Session* audioSession = nullptr;           // audio thread (under audioSessionLock)

    mutable juce::CriticalSection sourceLock;
    std::shared_ptr<Source> pendingSource;

    // capture
    std::atomic<bool> captureArmed { false };
    std::atomic<double> capturedSeconds { 0.0 };
    juce::AbstractFifo captureFifo { 1 << 21 };
    std::vector<float> captureRingL, captureRingR;
    struct CaptureEvent { juce::int64 pos; int n; };
    juce::AbstractFifo eventFifo { 8192 };
    std::vector<CaptureEvent> events;
    std::atomic<bool> captureOverflow { false };
    juce::CriticalSection captureLock;
    std::vector<float> capL, capR;
    juce::int64 capStart = -1;
    double capRate = 44100.0;
    CaptureThread captureThread { *this };
    PreSeparator preSeparator { *this };
    juce::CriticalSection preLock;
    std::unique_ptr<PreSeparation> pre;                // owned by preSeparator while it runs
    std::atomic<double> preSeparatedSeconds { 0.0 };
    std::atomic<bool> transportStoppedWhileCapturing { false };
    std::atomic<double> lastBlockMs { 0.0 };   // when the host last called processBlock (capture watchdog)
    bool wasPlaying = false;

    // transport
    std::atomic<bool> hostPlaying { false }, previewPlaying { false }, loopOn { false };
    std::atomic<double> previewPos { 0.0 }, displayPos { 0.0 }, loopStart { 0.0 }, loopEnd { 0.0 };
    std::atomic<double> hostRate { 44100.0 };

    // audio-thread scratch
    static constexpr int subBlock = 512;
    std::vector<int> scratchL, scratchR;
    juce::AudioBuffer<float> mixBuf, inCopy;
    std::array<juce::SmoothedValue<float>, delta::numStems> gainL, gainR;
    juce::SmoothedValue<float> outGain, muteGain { 1.0f };
    std::atomic<bool> trackMuted { false };
    struct LogicTracks { juce::String sessionId; int version = 0; juce::StringArray files; };
    LogicTracks logicTracks;
    juce::CriticalSection logicTracksLock;
    juce::String trackName;
    juce::CriticalSection trackNameLock;
    void renderBlock (juce::AudioBuffer<float>&);
    std::array<std::atomic<float>*, delta::numStems> pLevel {}, pPan {}, pMute {}, pSolo {};
    std::atomic<float>* pOutput = nullptr;
    std::atomic<float>* pListen = nullptr;

    // automatic capture when inserted
    static constexpr double minAutoSeconds = 2.0;
    double createdAt = 0.0;
    bool autoCaptureDecided = false, stateHadSession = false;
    std::atomic<bool> autoCapture { false };

    // ARA state
    AraWatcher araWatcher { *this };
    std::atomic<juce::int64> araKey { 0 };            // fingerprint of the regions right now
    std::atomic<juce::int64> failedAraKey { 0 };
    std::atomic<int> araKeyGeneration { -1 };          // document edit generation araKey was computed at
    std::atomic<int> araRegionCount { 0 };
    juce::int64 lastAraKey = 0;
    double araKeySince = 0.0;
   #if JucePlugin_Enable_ARA
    std::vector<std::unique_ptr<juce::ARAAudioSourceReader>> araReaders;   // created/destroyed on the message thread
   #endif

    int currentProgram = 0;
    struct AsyncNotifier : public juce::AsyncUpdater
    {
        std::function<void()> fn;
        void handleAsyncUpdate() override { if (fn) fn(); }
    } sessionNotifier, transportNotifier;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DeltaProcessor)
};
