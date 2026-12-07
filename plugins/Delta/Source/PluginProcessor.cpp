#include "PluginProcessor.h"
#include <future>
#include "PluginEditor.h"
#include "FactoryPresets.h"
#include "CoreMLNetwork.h"
#include <mutex>

using namespace juce;
using namespace delta;

namespace
{
    // Raw stems and the source are stored as 24-bit FLAC with headroom (they can exceed 0 dBFS).
    constexpr float rawScale = 0.25f;
    constexpr double maxCaptureSeconds = 20.0 * 60.0;

    String dbText (float v, int)  { return v <= -59.95f ? String ("-inf") : String (v, 1) + " dB"; }
    String panText (float v, int)
    {
        const int p = roundToInt (v);
        return p == 0 ? String ("C") : p < 0 ? "L" + String (-p) : "R" + String (p);
    }

    /** One network for all plugin instances; Core ML predictions are serialised. */
    class SharedNetwork final : public StemNetwork
    {
    public:
        explicit SharedNetwork (std::unique_ptr<StemNetwork> n) : inner (std::move (n)) {}
        int getSegmentLength() const override { return inner->getSegmentLength(); }
        bool run (const float* mix, const float* spec, float* freq, float* time, String& error) override
        {
            std::lock_guard<std::mutex> l (m);
            return inner->run (mix, spec, freq, time, error);
        }
    private:
        std::mutex m;
        std::unique_ptr<StemNetwork> inner;
    };

    class SharedMaskNetwork final : public MaskNetwork
    {
    public:
        explicit SharedMaskNetwork (std::unique_ptr<MaskNetwork> n) : inner (std::move (n)) {}
        int getChunkLength() const override { return inner->getChunkLength(); }
        bool run (const float* spec, float* mask, String& error) override
        {
            std::lock_guard<std::mutex> l (m);
            return inner->run (spec, mask, error);
        }
    private:
        std::mutex m;
        std::unique_ptr<MaskNetwork> inner;
    };

    std::mutex sharedNetworkLock;
    std::weak_ptr<StemNetwork> sharedNetwork;
    std::weak_ptr<MaskNetwork> sharedMaskNetwork;
    bool maskNetworkFailed = false;   // e.g. macOS 14: don't retry for every separation

    float levelGain (float db) { return db <= -59.95f ? 0.0f : Decibels::decibelsToGain (db); }
}

//==============================================================================
AudioProcessorValueTreeState::ParameterLayout DeltaProcessor::createLayout()
{
    std::vector<std::unique_ptr<RangedAudioParameter>> ps;
    using A = AudioParameterFloatAttributes;
    for (int s = 0; s < numStems; ++s)
    {
        const String name = u8 (stemInfo (s).name);
        NormalisableRange<float> lr (-60.0f, 12.0f, 0.1f);
        lr.setSkewForCentre (-6.0f);
        ps.push_back (std::make_unique<AudioParameterFloat> (ParameterID { ParamIDs::level (s), 1 }, name + " Level", lr, 0.0f,
                                                             A().withLabel ("dB").withStringFromValueFunction (dbText)));
        ps.push_back (std::make_unique<AudioParameterFloat> (ParameterID { ParamIDs::pan (s), 1 }, name + " Pan",
                                                             NormalisableRange<float> (-100.0f, 100.0f, 1.0f), 0.0f,
                                                             A().withStringFromValueFunction (panText)));
        ps.push_back (std::make_unique<AudioParameterBool> (ParameterID { ParamIDs::mute (s), 1 }, name + " Mute", false));
        ps.push_back (std::make_unique<AudioParameterBool> (ParameterID { ParamIDs::solo (s), 1 }, name + " Solo", false));
    }
    ps.push_back (std::make_unique<AudioParameterFloat> (ParameterID { ParamIDs::output, 1 }, "Output",
                                                         NormalisableRange<float> (-24.0f, 12.0f, 0.1f), 0.0f,
                                                         A().withLabel ("dB").withStringFromValueFunction (dbText)));
    ps.push_back (std::make_unique<AudioParameterChoice> (ParameterID { ParamIDs::listen, 1 }, "Listen",
                                                          StringArray { "Stems", "Original" }, 0));
    return { ps.begin(), ps.end() };
}

DeltaProcessor::DeltaProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", AudioChannelSet::stereo(), true)
                          .withOutput ("Output", AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "Delta", createLayout())
{
    sbaudio::setTheme (sbaudio::themes::delta());
    for (auto& m : stemMeters) m = 0.0f;
    for (int s = 0; s < numStems; ++s)
    {
        pLevel[(size_t) s] = apvts.getRawParameterValue (ParamIDs::level (s));
        pPan[(size_t) s]   = apvts.getRawParameterValue (ParamIDs::pan (s));
        pMute[(size_t) s]  = apvts.getRawParameterValue (ParamIDs::mute (s));
        pSolo[(size_t) s]  = apvts.getRawParameterValue (ParamIDs::solo (s));
    }
    pOutput = apvts.getRawParameterValue (ParamIDs::output);
    pListen = apvts.getRawParameterValue (ParamIDs::listen);

    presets = std::make_unique<sbaudio::PresetManager> (apvts, "Delta", ".deltapreset", factoryPresets(),
                                                        Array<Identifier> { "session", "quality", "refine", "split", "leadWidth", "instruments", "trackMuted" });

    captureRingL.resize ((size_t) captureFifo.getTotalSize());
    captureRingR.resize ((size_t) captureFifo.getTotalSize());
    events.resize ((size_t) eventFifo.getTotalSize());

    sessionNotifier.fn = [this] { if (onSessionChanged) onSessionChanged(); };
    createdAt = Time::getMillisecondCounterHiRes();
    araWatcher.startTimerHz (20);   // ARA region watching + automatic capture
    transportNotifier.fn = [this]
    {
        // Logic stopped: separate what was recorded. Very short takes (an accidental play/stop)
        // keep the recording armed, so the next pass simply continues on the timeline.
        if (transportStoppedWhileCapturing.exchange (false) && captureArmed.load() && capturedSeconds.load() >= minAutoSeconds)
            stopCapture (true);
    };

    worker.startThread (Thread::Priority::normal);
}

DeltaProcessor::~DeltaProcessor()
{
    araWatcher.stopTimer();
    worker.cancel = true;
    captureArmed = false;
    captureThread.stopThread (2000);
    preSeparator.stopThread (60000);
    worker.stopThread (60000);
    {
        SpinLock::ScopedLockType l (audioSessionLock);
        audioSession = nullptr;
    }
}

bool DeltaProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto in = layouts.getMainInputChannelSet(), out = layouts.getMainOutputChannelSet();
    return in == out && (out == AudioChannelSet::mono() || out == AudioChannelSet::stereo());
}

void DeltaProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    hostRate = sampleRate;
    capRate = sampleRate;
    scratchL.assign (subBlock * 8 + 16, 0);
    scratchR.assign (subBlock * 8 + 16, 0);
    mixBuf.setSize (2, subBlock);
    for (int s = 0; s < numStems; ++s)
    {
        gainL[(size_t) s].reset (sampleRate, 0.03);
        gainR[(size_t) s].reset (sampleRate, 0.03);
    }
    outGain.reset (sampleRate, 0.03);
    muteGain.reset (sampleRate, 0.02);
    muteGain.setCurrentAndTargetValue (trackMuted.load() ? 0.0f : 1.0f);
   #if JucePlugin_Enable_ARA
    prepareToPlayForARA (sampleRate, samplesPerBlock, getMainBusNumOutputChannels(), getProcessingPrecision());
   #endif
}

void DeltaProcessor::releaseResources()
{
   #if JucePlugin_Enable_ARA
    releaseResourcesForARA();
   #endif
}

//==============================================================================
void DeltaProcessor::processBlock (AudioBuffer<float>& buffer, MidiBuffer&)
{
    renderBlock (buffer);

    // "mute the original track": once the stems are on their own tracks in Logic, Delta's own
    // track goes silent (capture above still records from the input)
    muteGain.setTargetValue (trackMuted.load() ? 0.0f : 1.0f);
    if (muteGain.isSmoothing())
        muteGain.applyGain (buffer, buffer.getNumSamples());
    else if (muteGain.getTargetValue() == 0.0f)
        buffer.clear();
}

void DeltaProcessor::renderBlock (AudioBuffer<float>& buffer)
{
    ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    const int numCh = jmin (2, buffer.getNumChannels());
    if (n <= 0 || numCh <= 0)
        return;

    bool playing = false;
    int64 pos = 0;
    if (auto* ph = getPlayHead())
        if (auto info = ph->getPosition())
        {
            playing = info->getIsPlaying();
            if (auto t = info->getTimeInSamples())       pos = *t;
            else if (auto sec = info->getTimeInSeconds()) pos = (int64) std::llround (*sec * getSampleRate());
        }
    if (playing && ! wasPlaying)
        previewPlaying = false;
    hostPlaying = playing;
    lastBlockMs = Time::getMillisecondCounterHiRes();

    // --- capture from the timeline ---
    if (captureArmed.load())
    {
        if (playing)
        {
            const float* l = buffer.getReadPointer (0);
            const float* r = buffer.getReadPointer (numCh - 1);
            // offline bounce (faster than real time): nothing has to be in time here, so wait for
            // the capture thread rather than lose blocks
            if (isNonRealtime())
                for (int k = 0; k < 5000 && (eventFifo.getFreeSpace() < 1 || captureFifo.getFreeSpace() < n); ++k)
                    Thread::sleep (1);
            if (eventFifo.getFreeSpace() >= 1 && captureFifo.getFreeSpace() >= n)
            {
                int s1, n1, s2, n2;
                captureFifo.prepareToWrite (n, s1, n1, s2, n2);
                std::copy (l, l + n1, captureRingL.begin() + s1);
                std::copy (r, r + n1, captureRingR.begin() + s1);
                std::copy (l + n1, l + n1 + n2, captureRingL.begin() + s2);
                std::copy (r + n1, r + n1 + n2, captureRingR.begin() + s2);
                captureFifo.finishedWrite (n1 + n2);

                eventFifo.prepareToWrite (1, s1, n1, s2, n2);
                events[(size_t) (n1 > 0 ? s1 : s2)] = { pos, n };
                eventFifo.finishedWrite (1);
            }
            else
            {
                captureOverflow = true;
            }
        }
        else if (wasPlaying)
        {
            transportStoppedWhileCapturing = true;
            transportNotifier.triggerAsyncUpdate();
        }
    }
    wasPlaying = playing;

    // --- stem playback ---
    // In ARA mode the host does not send the regions to the input: Delta plays them itself
    // (originals until the stems match the regions, then the stems). Otherwise the input passes through.
    const bool ara = isAraMode();
    SpinLock::ScopedTryLockType lock (audioSessionLock);
    Session* s = lock.isLocked() ? audioSession : nullptr;
    if (ara && s != nullptr && (s->araKey == 0 || s->araKey != araKey.load() || ! araRegionsUnchanged()))
        s = nullptr;   // stems are from an older version of the track's regions (or the host is editing them)
    if (s == nullptr || s->length <= 0)
    {
        displayPos = previewPos.load();
        if (ara) renderOriginalAra (buffer);
        return;
    }

    const bool original = pListen->load() > 0.5f;
    const double ratio = s->sampleRate / getSampleRate();
    const bool preview = ! playing && previewPlaying.load();

    if (! playing && ! preview)
    {
        displayPos = previewPos.load();
        if (ara) buffer.clear();
        return; // stopped: let the input through (live monitoring)
    }
    if (playing && original)
    {
        displayPos = (double) pos * ratio - (double) s->timelineStart;
        if (ara) renderOriginalAra (buffer);
        return; // A/B against the real track
    }

    // mixer targets
    bool anySolo = false;
    for (int st = 0; st < numStems; ++st)
        anySolo = anySolo || pSolo[(size_t) st]->load() > 0.5f;
    for (int st = 0; st < numStems; ++st)
    {
        float g = levelGain (pLevel[(size_t) st]->load());
        if (pMute[(size_t) st]->load() > 0.5f || (anySolo && pSolo[(size_t) st]->load() < 0.5f))
            g = 0.0f;
        float gl = g, gr = g;
        if (original) gl = gr = 1.0f;   // preview "Original": all stems at unity
        else
        {
            const float p = pPan[(size_t) st]->load() / 100.0f;
            gl *= p > 0.0f ? 1.0f - p : 1.0f;
            gr *= p < 0.0f ? 1.0f + p : 1.0f;
        }
        gainL[(size_t) st].setTargetValue (gl);
        gainR[(size_t) st].setTargetValue (gr);
    }
    outGain.setTargetValue (Decibels::decibelsToGain (pOutput->load()));

    double cur = playing ? (double) pos * ratio - (double) s->timelineStart : previewPos.load();
    const double ls = loopStart.load(), le = loopEnd.load();
    const bool loop = preview && loopOn.load() && le - ls > 0.05 * s->sampleRate;
    const double len = (double) s->length;

    std::array<float, numStems> peaks {};
    for (int done = 0; done < n;)
    {
        int m = jmin (subBlock, n - done);
        m = jmax (1, jmin (m, (int) ((double) (scratchL.size() - 4) / jmax (1.0, ratio))));
        if (loop)
        {
            if (cur >= le || cur < ls) cur = ls + std::fmod (jmax (0.0, cur - ls), le - ls);
            m = jmin (m, jmax (1, (int) std::ceil ((le - cur) / ratio)));
        }
        if (! playing && cur >= len)
        {
            previewPlaying = false;
            cur = 0.0;
            buffer.clear (done, n - done);
            break;
        }

        // positions in this sub-block: cur + i * ratio
        const bool exact = std::abs (ratio - 1.0) < 1.0e-9 && cur == std::floor (cur);
        const int64 i0 = (int64) std::floor (cur);
        const int count = exact ? m : (int) (std::floor (cur + (m - 1) * ratio) - (double) i0) + 2;
        const int64 a = jlimit<int64> (0, s->length, i0), b = jlimit<int64> (0, s->length, i0 + count);

        mixBuf.clear();
        float* ml = mixBuf.getWritePointer (0);
        float* mr = mixBuf.getWritePointer (1);

        for (int st = 0; st < numStems; ++st)
        {
            auto& gl = gainL[(size_t) st];
            auto& gr = gainR[(size_t) st];
            auto* rd = s->readers[(size_t) st].get();
            if (rd == nullptr || (! gl.isSmoothing() && ! gr.isSmoothing() && gl.getTargetValue() == 0.0f && gr.getTargetValue() == 0.0f) || b <= a)
            {
                gl.skip (m);
                gr.skip (m);
                continue;
            }

            std::fill (scratchL.begin(), scratchL.begin() + count, 0);
            std::fill (scratchR.begin(), scratchR.begin() + count, 0);
            int* dst[2] = { scratchL.data(), scratchR.data() };
            rd->readSamples (dst, rd->numChannels > 1 ? 2 : 1, (int) (a - i0), a, (int) (b - a));
            if (rd->numChannels < 2)
                std::copy (scratchL.begin(), scratchL.begin() + count, scratchR.begin());

            const bool fp = rd->usesFloatingPointData;
            auto sample = [fp] (int v) { float f; if (fp) std::memcpy (&f, &v, sizeof (f)); else f = (float) v * (1.0f / 2147483648.0f); return f; };

            float pk = 0.0f;
            for (int i = 0; i < m; ++i)
            {
                float l, r;
                if (exact)
                {
                    l = sample (scratchL[(size_t) i]);
                    r = sample (scratchR[(size_t) i]);
                }
                else
                {
                    const double p = cur + i * ratio - (double) i0;
                    const int k = (int) p;
                    const float f = (float) (p - k);
                    l = sample (scratchL[(size_t) k]) + f * (sample (scratchL[(size_t) k + 1]) - sample (scratchL[(size_t) k]));
                    r = sample (scratchR[(size_t) k]) + f * (sample (scratchR[(size_t) k + 1]) - sample (scratchR[(size_t) k]));
                }
                l *= gl.getNextValue();
                r *= gr.getNextValue();
                ml[i] += l;
                mr[i] += r;
                pk = jmax (pk, std::abs (l), std::abs (r));
            }
            peaks[(size_t) st] = jmax (peaks[(size_t) st], pk);
        }

        for (int i = 0; i < m; ++i)
        {
            const double p = cur + i * ratio;
            const bool inside = p >= 0.0 && p < len;
            const float g = outGain.getNextValue();
            if (inside)
            {
                if (numCh == 1)
                    buffer.setSample (0, done + i, 0.5f * (ml[i] + mr[i]) * g);
                else
                {
                    buffer.setSample (0, done + i, ml[i] * g);
                    buffer.setSample (1, done + i, mr[i] * g);
                }
            }
            else if (! playing || ara)
            {
                for (int c = 0; c < numCh; ++c)
                    buffer.setSample (c, done + i, 0.0f);
            }
            // host playing outside the separated range: the track's own audio passes through
        }

        cur += m * ratio;
        done += m;
    }

    if (preview)
        previewPos = cur;
    displayPos = cur;
    for (int st = 0; st < numStems; ++st)
        if (peaks[(size_t) st] > stemMeters[(size_t) st].load())
            stemMeters[(size_t) st] = peaks[(size_t) st];
}

//==============================================================================
// Worker

void DeltaProcessor::Worker::add (std::function<void()> job)
{
    {
        const ScopedLock sl (lock);
        jobs.push_back (std::move (job));
    }
    wake.signal();
}

bool DeltaProcessor::Worker::idle() const
{
    const ScopedLock sl (lock);
    return jobs.empty() && ! running.load();
}

void DeltaProcessor::Worker::run()
{
    while (! threadShouldExit())
    {
        std::function<void()> job;
        {
            const ScopedLock sl (lock);
            if (! jobs.empty())
            {
                job = std::move (jobs.front());
                jobs.pop_front();
                running = true;
            }
        }
        if (job)
        {
            cancel = false;
            job();
            running = false;
        }
        else
        {
            wake.wait (200);
        }
    }
}

bool DeltaProcessor::waitForIdle (int timeoutMs)
{
    const auto end = Time::getMillisecondCounter() + (uint32) timeoutMs;
    while (Time::getMillisecondCounter() < end)
    {
        if (worker.idle())
            return true;
        Thread::sleep (20);
    }
    return worker.idle();
}

DeltaProcessor::JobStatus DeltaProcessor::getJobStatus() const
{
    const ScopedLock sl (statusLock);
    auto s = status;
    s.busy = ! worker.idle();
    return s;
}

void DeltaProcessor::setStatus (const String& text, float progress)
{
    const ScopedLock sl (statusLock);
    status.text = text;
    status.progress = progress;
    status.error.clear();
}

void DeltaProcessor::setError (const String& e)
{
    const ScopedLock sl (statusLock);
    status.error = e;
    status.text.clear();
    status.progress = 0.0f;
}

bool DeltaProcessor::jobProgress (float lo, float hi, float p)
{
    {
        const ScopedLock sl (statusLock);
        status.progress = lo + (hi - lo) * jlimit (0.0f, 1.0f, p);
    }
    return ! worker.cancel.load() && ! worker.threadShouldExit();
}

void DeltaProcessor::cancelJob() { worker.cancel = true; }

void DeltaProcessor::setNetworkForTesting (std::shared_ptr<StemNetwork> n) { testNetwork = std::move (n); }
void DeltaProcessor::setMaskNetworkForTesting (std::shared_ptr<MaskNetwork> n) { testMaskNetwork = std::move (n); }

std::shared_ptr<MaskNetwork> DeltaProcessor::acquireMaskNetwork (bool showStatus)
{
    if (testMaskNetwork != nullptr || testNetwork != nullptr)
        return testMaskNetwork;

    std::lock_guard<std::mutex> l (sharedNetworkLock);
    if (auto existing = sharedMaskNetwork.lock())
        return existing;
    if (maskNetworkFailed)
        return nullptr;

    const auto pkg = findBundledMaskModel();
    if (! pkg.isDirectory())
        return nullptr;
    String error;
    auto loaded = loadCoreMLMaskNetwork (pkg, error, [this, showStatus] (const String& t) { if (showStatus) setStatus (t, 0.02f); });
    if (loaded == nullptr)
    {
        DBG ("Delta: RoFormer unavailable, using Demucs: " << error);
        maskNetworkFailed = true;
        return nullptr;
    }
    std::shared_ptr<MaskNetwork> net = std::make_shared<SharedMaskNetwork> (std::move (loaded));
    sharedMaskNetwork = net;
    return net;
}

std::shared_ptr<StemNetwork> DeltaProcessor::acquireNetwork (String& error)
{
    if (testNetwork != nullptr)
        return testNetwork;

    std::lock_guard<std::mutex> l (sharedNetworkLock);
    if (auto existing = sharedNetwork.lock())
        return existing;

    auto loaded = loadCoreMLNetwork (findBundledModel(), error, [this] (const String& t) { setStatus (t, 0.02f); });
    if (loaded == nullptr)
        return nullptr;
    std::shared_ptr<StemNetwork> net = std::make_shared<SharedNetwork> (std::move (loaded));
    sharedNetwork = net;
    return net;
}

//==============================================================================
// Sources

bool DeltaProcessor::hasPendingSource() const
{
    const ScopedLock sl (sourceLock);
    return pendingSource != nullptr;
}

String DeltaProcessor::getPendingSourceName() const
{
    const ScopedLock sl (sourceLock);
    return pendingSource != nullptr ? pendingSource->name : String();
}

void DeltaProcessor::startCapture()
{
    if (captureArmed.load())
        return;
    {
        const ScopedLock sl (captureLock);
        capL.clear(); capR.clear();
        capL.shrink_to_fit(); capR.shrink_to_fit();
        capStart = -1;
        capRate = getSampleRate() > 0 ? getSampleRate() : 44100.0;
    }
    captureFifo.reset();
    eventFifo.reset();
    captureOverflow = false;
    capturedSeconds = 0.0;
    transportStoppedWhileCapturing = false;
    captureArmed = true;
    captureThread.startThread();
    startPreSeparation();
    setStatus (u8 ("Opptak: start avspilling i Logic og spill gjennom delen du vil skille."), 0.0f);
}

void DeltaProcessor::CaptureThread::run()
{
    while (! threadShouldExit())
    {
        owner.drainCapture();
        if (! owner.captureArmed.load())
            break;
        wait (10);
    }
    owner.drainCapture();
}

void DeltaProcessor::drainCapture()
{
    while (eventFifo.getNumReady() > 0)
    {
        int s1, n1, s2, n2;
        eventFifo.prepareToRead (1, s1, n1, s2, n2);
        const auto ev = events[(size_t) (n1 > 0 ? s1 : s2)];
        eventFifo.finishedRead (1);

        if (captureFifo.getNumReady() < ev.n)
            break; // cannot happen: samples are written before the event

        captureFifo.prepareToRead (ev.n, s1, n1, s2, n2);
        const ScopedLock sl (captureLock);
        if (capStart < 0)
            capStart = ev.pos;
        if (ev.pos < capStart)
        {
            const size_t extra = (size_t) (capStart - ev.pos);
            if ((double) (capL.size() + extra) < maxCaptureSeconds * capRate)
            {
                capL.insert (capL.begin(), extra, 0.0f);
                capR.insert (capR.begin(), extra, 0.0f);
                capStart = ev.pos;
            }
        }
        const int64 idx = ev.pos - capStart;
        if (idx >= 0 && (double) (idx + ev.n) < maxCaptureSeconds * capRate)
        {
            if ((size_t) (idx + ev.n) > capL.size())
            {
                capL.resize ((size_t) (idx + ev.n), 0.0f);
                capR.resize ((size_t) (idx + ev.n), 0.0f);
            }
            std::copy (captureRingL.begin() + s1, captureRingL.begin() + s1 + n1, capL.begin() + idx);
            std::copy (captureRingR.begin() + s1, captureRingR.begin() + s1 + n1, capR.begin() + idx);
            std::copy (captureRingL.begin() + s2, captureRingL.begin() + s2 + n2, capL.begin() + idx + n1);
            std::copy (captureRingR.begin() + s2, captureRingR.begin() + s2 + n2, capR.begin() + idx + n1);
        }
        captureFifo.finishedRead (n1 + n2);
        capturedSeconds = (double) capL.size() / capRate;
    }
}

void DeltaProcessor::startPreSeparation()
{
    preSeparator.signalThreadShouldExit();
    preSeparator.waitForThreadToExit (30000);
    auto st = std::make_unique<PreSeparation>();
    st->overlaps = getRenderSettings().maskOverlaps();
    st->rate = capRate;
    {
        const ScopedLock sl (preLock);
        pre = std::move (st);
    }
    preSeparatedSeconds = 0.0;
    preSeparator.discard = false;
    preSeparator.startThread (Thread::Priority::low);
}

std::unique_ptr<DeltaProcessor::PreSeparation> DeltaProcessor::takePreSeparation()
{
    preSeparator.signalThreadShouldExit();
    preSeparator.waitForThreadToExit (60000);
    const ScopedLock sl (preLock);
    return std::move (pre);
}

void DeltaProcessor::PreSeparator::run()
{
    auto& o = owner;
    std::unique_ptr<PreSeparation> st;
    {
        const ScopedLock sl (o.preLock);
        st = std::move (o.pre);
    }
    if (st == nullptr)
        return;
    auto finish = [&]
    {
        if (discard.load())
            return;
        const ScopedLock sl (o.preLock);
        if (o.pre == nullptr)
            o.pre = std::move (st);
    };

    // only with the RoFormer (macOS 15+); Demucs separates afterwards as before.
    // Loading the model here also saves that time when Logic stops.
    st->net = o.acquireMaskNetwork (false);
    if (st->net == nullptr)
        return finish();

    const bool identity = Resampler::isIdentity (st->rate, modelSampleRate);
    std::unique_ptr<Resampler> rs;
    if (! identity)
        rs = std::make_unique<Resampler> (st->rate, modelSampleRate);
    std::vector<float> rawL, rawR;
    String err;

    while (! threadShouldExit())
    {
        // 1. the part of the recording that can no longer change its 44.1 kHz version
        int64 k0 = (int64) st->mixL.size(), k1 = k0, from = 0, have = 0;
        {
            const ScopedLock sl (o.captureLock);
            if (o.capStart >= 0 && st->capStart >= 0 && o.capStart != st->capStart)
            {
                // the recording grew backwards (played from an earlier point): start over
                st->prefix.clear();
                st->mixL.clear(); st->mixR.clear();
                k0 = k1 = 0;
            }
            st->capStart = o.capStart;
            have = (int64) o.capL.size();
            k1 = identity ? have : rs->safeOutputs (have);
            if (k1 > k0 && o.capStart >= 0)
            {
                from = identity ? k0 : jmax<int64> (0, rs->firstInput (k0));
                const int64 to = identity ? k1 : jmin (have, rs->lastInput (k1 - 1) + 1);
                rawL.assign (o.capL.begin() + from, o.capL.begin() + to);
                rawR.assign (o.capR.begin() + from, o.capR.begin() + to);
            }
            else
            {
                k1 = k0;
            }
        }
        if (k1 > k0)
        {
            st->mixL.resize ((size_t) k1);
            st->mixR.resize ((size_t) k1);
            if (identity)
            {
                std::copy (rawL.begin(), rawL.end(), st->mixL.begin() + k0);
                std::copy (rawR.begin(), rawR.end(), st->mixR.begin() + k0);
            }
            else
            {
                const float* x[2] = { rawL.data(), rawR.data() };
                float* y[2] = { st->mixL.data() + k0, st->mixR.data() + k0 };
                rs->process (x, 2, from, have, k0, (int) (k1 - k0), y);
            }
        }

        // 2. every chunk that lies wholly inside it
        const bool ok = extendMaskedPrefix (*st->net, st->prefix, st->overlaps, (int64) st->mixL.size(),
            [&] (int64 start, int n, float* l, float* r)
            {
                std::copy (st->mixL.begin() + start, st->mixL.begin() + start + n, l);
                std::copy (st->mixR.begin() + start, st->mixR.begin() + start + n, r);
            },
            [&]
            {
                // called before each chunk: show how far the separation has come
                o.preSeparatedSeconds = (double) jmax<int64> (0, st->prefix.covered() - st->prefix.step) / modelSampleRate;
                return threadShouldExit();
            }, err);
        if (! ok)
        {
            DBG ("Delta: separating while recording stopped: " << err);
            st->prefix.clear();
            break;
        }
        wait (250);
    }
    finish();
}

void DeltaProcessor::stopCapture (bool separateNow)
{
    if (! captureArmed.exchange (false))
        return;
    autoCapture = false;
    captureThread.stopThread (2000);
    drainCapture();
    preSeparator.signalThreadShouldExit();   // finishes its chunk; the separation job takes what it has

    auto src = std::make_shared<Source>();
    {
        const ScopedLock sl (captureLock);
        if (capL.empty())
        {
            setStatus (u8 ("Ingenting ble tatt opp – start avspillingen i Logic mens opptaket står på."), 0.0f);
            return;
        }
        src->audio.setSize (2, (int) capL.size());
        src->audio.copyFrom (0, 0, capL.data(), (int) capL.size());
        src->audio.copyFrom (1, 0, capR.data(), (int) capR.size());
        src->sampleRate = capRate;
        src->timelineStart = capStart;
        src->fromCapture = true;
        {
            const ScopedLock tl (trackNameLock);   // e.g. "Akustisk gitar 29.11 13.01" (Logic's track name)
            src->name = (trackName.trim().isNotEmpty() ? trackName.trim() : u8 ("Opptak")) + " "
                      + Time::getCurrentTime().formatted ("%d.%m %H.%M");
        }
        capL.clear(); capR.clear();
        capL.shrink_to_fit(); capR.shrink_to_fit();
    }
    {
        const ScopedLock sl (sourceLock);
        pendingSource = src;
    }
    setStatus (captureOverflow.load() ? u8 ("Opptaket mistet noen blokker – prøv igjen hvis det hakker.")
                                      : u8 ("Opptak klart (") + String (src->audio.getNumSamples() / src->sampleRate, 1) + " s).", 0.0f);
    sessionNotifier.triggerAsyncUpdate();
    if (separateNow)
        separate();
}

void DeltaProcessor::loadFile (const File& file)
{
    if (captureArmed.load() && capturedSeconds.load() <= 0.0)
        cancelCapture();   // a file instead of the (not yet started) automatic recording
    const double targetRate = getSampleRate() > 0 ? getSampleRate() : 44100.0;
    worker.add ([this, file, targetRate]
    {
        setStatus (u8 ("Leser ") + file.getFileName() + u8 (" …"), 0.0f);
        auto reader = openReader (file);
        if (reader == nullptr || reader->lengthInSamples <= 0)
        {
            setError (u8 ("Kunne ikke lese filen. Bruk WAV, AIFF, FLAC, MP3 eller M4A."));
            return;
        }
        if ((double) reader->lengthInSamples / reader->sampleRate > maxCaptureSeconds)
        {
            setError (u8 ("Filen er lengre enn 20 minutter."));
            return;
        }
        auto src = std::make_shared<Source>();
        AudioBuffer<float> raw (2, (int) reader->lengthInSamples);
        reader->read (&raw, 0, (int) reader->lengthInSamples, 0, true, true);
        if (reader->numChannels == 1)
            raw.copyFrom (1, 0, raw, 0, 0, raw.getNumSamples());
        src->audio = resample (raw, reader->sampleRate, targetRate);
        src->sampleRate = targetRate;
        src->name = file.getFileNameWithoutExtension();
        src->timelineStart = 0;
        {
            const ScopedLock sl (sourceLock);
            pendingSource = src;
        }
        setStatus (u8 ("Fil klar: ") + src->name + " (" + String (src->audio.getNumSamples() / targetRate, 1) + " s).", 0.0f);
        sessionNotifier.triggerAsyncUpdate();
    });
}

void DeltaProcessor::separate()
{
    if (isAraMode())
    {
        startAraSeparation (true);
        return;
    }
    std::shared_ptr<Source> src;
    {
        const ScopedLock sl (sourceLock);
        src = pendingSource;
    }
    const auto settings = getRenderSettings();
    if (src == nullptr)
    {
        // SKILL PÅ NYTT: separate the current session's own recording again (e.g. with the new
        // model or another quality). The old analysis is kept until the user deletes it.
        auto current = getSession();
        if (current == nullptr || ! current->sourceFile().existsAsFile())
        {
            setError (u8 ("Ingen lyd å skille. Ta opp fra sporet eller åpne en fil først."));
            return;
        }
        worker.add ([this, current, settings]
        {
            setStatus (u8 ("Leser opptaket …"), 0.0f);
            auto reader = openReader (current->sourceFile());
            if (reader == nullptr)
                return setError (u8 ("Kunne ikke lese kilden til analysen."));
            auto again = std::make_shared<Source>();
            again->audio.setSize (2, (int) reader->lengthInSamples);
            reader->read (&again->audio, 0, again->audio.getNumSamples(), 0, true, true);
            again->audio.applyGain (1.0f / rawScale);
            again->sampleRate = current->sampleRate;
            again->name = current->sourceName;
            again->timelineStart = current->timelineStart;
            again->fromCapture = current->fromCapture;
            again->araKey = current->araKey;
            runSeparation (again, settings);
        });
        return;
    }
    worker.add ([this, src, settings] { runSeparation (src, settings); });
}

//==============================================================================
// Separation and rendering

void DeltaProcessor::runSeparation (std::shared_ptr<Source> src, RenderSettings settings)
{
    const auto t0 = Time::getMillisecondCounterHiRes();
    // chunks separated while Logic was playing (only used where their input is exactly the same)
    std::unique_ptr<PreSeparation> early;
    if (src->fromCapture && src->araKey == 0)
        early = takePreSeparation();
    preSeparatedSeconds = 0.0;

    auto s = std::make_shared<Session>();
    s->id = Session::newId();
    s->dir = Session::rootDirectory().getChildFile (s->id);
    s->sourceName = src->name;
    s->sampleRate = src->sampleRate;
    s->length = src->audio.getNumSamples();
    s->timelineStart = src->timelineStart;
    s->fromCapture = src->fromCapture;
    s->araKey = src->araKey;
    s->settings = settings;

    if (! s->dir.createDirectory())
    {
        setError (u8 ("Kunne ikke lage mappen ") + s->dir.getFullPathName());
        return;
    }

    // the source is written while the model runs
    std::future<bool> sourceWritten = std::async (std::launch::async, [s, src]
    {
        auto w = createWriter (s->sourceFile(), s->sampleRate, true);
        AudioBuffer<float> scaled (src->audio);
        scaled.applyGain (rawScale);
        return w != nullptr && w->writeFromAudioSampleBuffer (scaled, 0, scaled.getNumSamples());
    });
    auto sourceOk = [&] { return sourceWritten.valid() ? sourceWritten.get() : true; };
    auto fail = [&] (const String& e)
    {
        sourceOk();
        s->dir.deleteRecursively();
        if (worker.cancel.load()) setStatus (u8 ("Avbrutt."), 0.0f);
        else setError (e);
    };

    String err;
    setStatus (u8 ("Laster modellen …"), 0.02f);
    // BS-RoFormer SW where available (macOS 15+), Demucs htdemucs_6s otherwise
    auto maskNet = acquireMaskNetwork();
    std::shared_ptr<StemNetwork> net;
    if (maskNet == nullptr)
    {
        net = acquireNetwork (err);
        if (net == nullptr)
            return fail (err);
    }
    s->model = maskNet != nullptr ? "roformer" : "demucs";

    setStatus (maskNet != nullptr ? u8 ("Skiller stemmer (BS-RoFormer) …") : u8 ("Skiller stemmer (Demucs) …"), 0.04f);
    std::array<AudioBuffer<float>, numModelSources> outs;
    {
        auto mix44 = resample (src->audio, s->sampleRate, modelSampleRate);
        const String what = maskNet != nullptr ? u8 ("Skiller stemmer (BS-RoFormer)") : u8 ("Skiller stemmer (Demucs)");
        double lastEta = 0.0, tFirst = 0.0;
        float pFirst = -1.0f;
        auto progress = [this, what, &lastEta, &tFirst, &pFirst] (float p)
        {
            // remaining time, from the pace since the first chunk done here (earlier ones may
            // have been separated while recording)
            const double now = Time::getMillisecondCounterHiRes() / 1000.0;
            if (pFirst < 0.0f) { pFirst = p; tFirst = now; }
            const double el = now - tFirst;
            if (p - pFirst > 0.04f && p < 1.0f && el - lastEta > 1.0)
            {
                lastEta = el;
                const int left = (int) std::ceil (el / (p - pFirst) * (1.0 - p));
                const String eta = left >= 60 ? String (left / 60) + " min " + String (left % 60) + " s" : String (left) + " s";
                const ScopedLock sl (statusLock);
                status.text = what + u8 (" – ca. ") + eta + u8 (" igjen");
            }
            return jobProgress (0.04f, 0.86f, p);
        };
        int reused = 0;
        const bool ok = maskNet != nullptr
                          ? delta::separateMasked (*maskNet, mix44, outs, settings.maskOverlaps(), progress, err,
                                                   early != nullptr ? &early->prefix : nullptr, &reused)
                          : delta::separate (*net, mix44, outs, settings.separation(), progress, err);
        early.reset();
        if (reused > 0)
            DBG ("Delta: " << reused << " chunks separated while recording");
        if (! ok)
            return fail (u8 ("Skillingen feilet: ") + err);
    }

    setStatus (u8 ("Lagrer stemmene …"), 0.86f);
    for (int m = 0; m < numModelSources; ++m)
    {
        auto back = resample (outs[(size_t) m], modelSampleRate, s->sampleRate);
        outs[(size_t) m] = {};
        AudioBuffer<float> exact (2, (int) s->length);
        exact.clear();
        for (int c = 0; c < 2; ++c)
            exact.copyFrom (c, 0, back, c, 0, jmin ((int) s->length, back.getNumSamples()));
        exact.applyGain (rawScale);
        auto w = createWriter (s->rawFile (m), s->sampleRate, true);
        if (w == nullptr || ! w->writeFromAudioSampleBuffer (exact, 0, exact.getNumSamples()))
            return fail (u8 ("Kunne ikke skrive stemmefilene."));
    }

    if (! sourceOk())
        return fail (u8 ("Kunne ikke skrive kildefilen."));
    if (! renderSession (*s, 1, settings, 0.88f, 1.0f))
        return fail (u8 ("Etterbehandlingen feilet."));

    {
        const ScopedLock sl (sourceLock);
        if (pendingSource == src)
            pendingSource = nullptr;
    }
    installSession (s);
    const double secs = (Time::getMillisecondCounterHiRes() - t0) / 1000.0;
    setStatus (u8 ("Ferdig på ") + String (secs, 1) + " s.", 1.0f);
}

bool DeltaProcessor::renderSession (Session& s, int newVersion, const RenderSettings& settings, float lo, float hi)
{
    setStatus (u8 ("Etterbehandler (forfining, analyse) …"), lo);
    std::vector<std::unique_ptr<PaddedReader>> in;
    in.push_back (std::make_unique<PaddedReader> (openReader (s.sourceFile())));
    for (int m = 0; m < numModelSources; ++m)
        in.push_back (std::make_unique<PaddedReader> (openReader (s.rawFile (m))));
    for (auto& r : in)
        if (! r->isValid())
            return false;

    auto vdir = s.versionDir (newVersion);
    vdir.deleteRecursively();
    vdir.createDirectory();

    Session probe;  // file names for the new version
    probe.sourceName = s.sourceName;
    std::array<std::unique_ptr<AudioFormatWriter>, numStems> writers;
    for (int st = 0; st < numStems; ++st)
    {
        if (! settings.hasStem (st))
            continue;   // not in the song (or no lead/backing split): no file
        auto f = vdir.getChildFile (probe.stemFileName (st));
        f.deleteFile();
        auto os = std::make_unique<FileOutputStream> (f);
        if (! os->openedOk())
            return false;
        WavAudioFormat wav;
        writers[(size_t) st].reset (wav.createWriterFor (os.get(), s.sampleRate, 2, 32, {}, 0)); // float: no clipping
        if (writers[(size_t) st] == nullptr)
            return false;
        os.release();
    }

    Refiner refiner (s.sampleRate, s.length, settings.refineOptions());
    const bool ok = refiner.run (
        [&] (int which, int64 start, int n, float* l, float* r)
        {
            in[(size_t) which]->read (start, n, l, r);
            FloatVectorOperations::multiply (l, 1.0f / rawScale, n);
            FloatVectorOperations::multiply (r, 1.0f / rawScale, n);
        },
        [&] (const float* const* const* stems, int n)
        {
            for (int st = 0; st < numStems; ++st)
                if (writers[(size_t) st] != nullptr && ! writers[(size_t) st]->writeFromFloatArrays (stems[st], 2, n))
                    return false;
            return true;
        },
        [&] (float p) { return jobProgress (lo, hi, p); });

    for (auto& w : writers) w.reset();
    if (! ok)
    {
        vdir.deleteRecursively();
        return false;
    }

    auto analysis = std::make_shared<Analysis> (refiner.analysis);
    saveAnalysis (*analysis, vdir.getChildFile ("analysis.bin"));
    s.analysis = analysis;
    s.version = newVersion;
    s.settings = settings;
    s.openStems();
    s.saveInfo();
    return true;
}

void DeltaProcessor::installSession (std::shared_ptr<Session> s)
{
    std::shared_ptr<Session> old;
    {
        const ScopedLock sl (sessionHolderLock);
        old = session;
        session = s;
    }
    {
        SpinLock::ScopedLockType l (audioSessionLock);
        audioSession = s.get();
    }
    if (s != nullptr && (old == nullptr || old->id != s->id))
    {
        previewPos = 0.0;
        loopOn = false;
    }
    if (old != nullptr && s != nullptr && old->id == s->id && old->version != s->version
        && ! old->isVersionInUse (old->version))
        old->versionDir (old->version).deleteRecursively(); // still mapped: macOS keeps the data until unmapped
    // ARA: stems for an older version of the track's regions are replaced, not kept around (0.7 GB per song)
    if (old != nullptr && s != nullptr && old->id != s->id && old->araKey != 0 && s->araKey != 0
        && ! old->anyVersionInUse())
        old->dir.deleteRecursively();
    sessionNotifier.triggerAsyncUpdate();
}

std::shared_ptr<const Session> DeltaProcessor::getSession() const
{
    const ScopedLock sl (sessionHolderLock);
    return session;
}

void DeltaProcessor::clearSession()
{
    failedAraKey = araKey.load();   // ARA: don't separate again by itself until the regions change
    worker.add ([this] { installSession (nullptr); setStatus ({}, 0.0f); });
}

void DeltaProcessor::deleteOtherSessions()
{
    worker.add ([this]
    {
        const auto cur = getSession();
        int removed = 0;
        for (auto& d : Session::rootDirectory().findChildFiles (File::findDirectories, false))
            if (cur == nullptr || d.getFileName() != cur->id)
                if (d.deleteRecursively()) ++removed;
        setStatus (u8 ("Slettet ") + String (removed) + u8 (" lagrede analyser."), 0.0f);
    });
}

RenderSettings DeltaProcessor::getRenderSettings() const
{
    RenderSettings r;
    const auto& st = apvts.state;
    r.quality = (int) st.getProperty ("quality", 0);   // Rask = the RoFormer's own setting (2 overlaps)
    r.refine = (int) st.getProperty ("refine", 1);
    r.splitVocals = (bool) st.getProperty ("split", false);
    r.leadWidth = (float) (double) st.getProperty ("leadWidth", 0.5);
    r.instruments = (int) st.getProperty ("instruments", allInstruments);
    if ((r.instruments & allInstruments) == 0) r.instruments = allInstruments;
    return r;
}

void DeltaProcessor::setRenderSettings (const RenderSettings& r)
{
    auto& st = apvts.state;
    st.setProperty ("quality", r.quality, nullptr);
    st.setProperty ("refine", r.refine, nullptr);
    st.setProperty ("split", r.splitVocals, nullptr);
    st.setProperty ("leadWidth", r.leadWidth, nullptr);
    st.setProperty ("instruments", r.instruments, nullptr);

    auto cur = getSession();
    if (cur == nullptr || cur->settings.sameRender (r) || ! cur->hasRaw())
        return;

    worker.add ([this, r]
    {
        auto base = getSession();
        if (base == nullptr || base->settings.sameRender (r))
            return;
        auto s = std::make_shared<Session>();
        s->id = base->id;
        s->dir = base->dir;
        s->sourceName = base->sourceName;
        s->sampleRate = base->sampleRate;
        s->length = base->length;
        s->timelineStart = base->timelineStart;
        s->fromCapture = base->fromCapture;
        s->araKey = base->araKey;
        s->model = base->model;
        auto settings = r;
        settings.quality = base->settings.quality; // quality applies to the next separation
        if (renderSession (*s, base->nextVersion(), settings, 0.0f, 1.0f))
        {
            installSession (s);
            setStatus (u8 ("Oppdatert."), 1.0f);
        }
        else if (worker.cancel.load()) setStatus (u8 ("Avbrutt."), 0.0f);
        else setError (u8 ("Kunne ikke etterbehandle på nytt."));
    });
}

void DeltaProcessor::loadSessionAsync (const String& id)
{
    worker.add ([this, id]
    {
        setStatus (u8 ("Henter lagrede stemmer …"), 0.0f);
        auto info = Session::loadInfo (id);
        if (info == nullptr)
        {
            setError (u8 ("Fant ikke de lagrede stemmene for dette prosjektet (slettet?). Trykk ● FANG OPP og spill sporet på nytt."));
            return;
        }
        std::shared_ptr<Session> s (info.release());
        s->analysis = loadAnalysis (s->versionDir (s->version).getChildFile ("analysis.bin"));
        if (s->analysis == nullptr || ! s->openStems())
        {
            if (! s->hasRaw() || ! renderSession (*s, s->nextVersion(), s->settings, 0.0f, 1.0f))
            {
                setError (u8 ("De lagrede stemmene er ufullstendige. Trykk ● FANG OPP og spill sporet på nytt."));
                return;
            }
        }
        installSession (s);
        setStatus ({}, 0.0f);
    });
}

bool DeltaProcessor::saveAnalysis (const Analysis& a, const File& f)
{
    MemoryOutputStream o;
    o.writeInt (0x444c5441); // 'DLTA'
    o.writeInt (1);
    o.writeInt (Analysis::numBuckets);
    o.writeInt (Analysis::numBands);
    for (int s = 0; s < numStems; ++s)
    {
        o.write (a.peakMin[(size_t) s].data(), sizeof (float) * (size_t) Analysis::numBuckets);
        o.write (a.peakMax[(size_t) s].data(), sizeof (float) * (size_t) Analysis::numBuckets);
        o.write (a.spectro[(size_t) s].data(), a.spectro[(size_t) s].size());
        o.writeFloat (a.rmsDb[(size_t) s]);
        o.writeBool (a.present[(size_t) s]);
    }
    o.writeFloat (a.bpm);
    o.writeInt (a.key);
    o.writeFloat (a.keyConfidence);
    return f.replaceWithData (o.getData(), o.getDataSize());
}

std::shared_ptr<Analysis> DeltaProcessor::loadAnalysis (const File& f)
{
    MemoryBlock mb;
    if (! f.loadFileAsData (mb))
        return nullptr;
    MemoryInputStream in (mb, false);
    if (in.readInt() != 0x444c5441 || in.readInt() != 1 || in.readInt() != Analysis::numBuckets || in.readInt() != Analysis::numBands)
        return nullptr;
    auto a = std::make_shared<Analysis>();
    for (int s = 0; s < numStems; ++s)
    {
        a->peakMin[(size_t) s].resize (Analysis::numBuckets);
        a->peakMax[(size_t) s].resize (Analysis::numBuckets);
        a->spectro[(size_t) s].resize ((size_t) Analysis::numBuckets * Analysis::numBands);
        in.read (a->peakMin[(size_t) s].data(), (int) (sizeof (float) * Analysis::numBuckets));
        in.read (a->peakMax[(size_t) s].data(), (int) (sizeof (float) * Analysis::numBuckets));
        in.read (a->spectro[(size_t) s].data(), (int) a->spectro[(size_t) s].size());
        a->rmsDb[(size_t) s] = in.readFloat();
        a->present[(size_t) s] = in.readBool();
    }
    a->bpm = in.readFloat();
    a->key = in.readInt();
    a->keyConfidence = in.readFloat();
    return in.isExhausted() || in.getNumBytesRemaining() == 0 ? a : nullptr;
}

//==============================================================================
// Stems on their own tracks in Logic

void DeltaProcessor::setTrackMuted (bool m)
{
    JUCE_ASSERT_MESSAGE_THREAD
    trackMuted = m;
    apvts.state.setProperty ("trackMuted", m, nullptr);   // saved with the project
}

StringArray DeltaProcessor::getLogicTrackFiles() const
{
    const ScopedLock sl (logicTracksLock);
    auto s = getSession();
    if (s == nullptr || logicTracks.sessionId != s->id || logicTracks.version != s->version)
        return {};
    for (auto& f : logicTracks.files)
        if (! File (f).existsAsFile())
            return {};
    return logicTracks.files;
}

bool DeltaProcessor::hasLogicTracks() const
{
    const ScopedLock sl (logicTracksLock);
    auto s = getSession();
    return s != nullptr && logicTracks.sessionId == s->id && logicTracks.version == s->version && ! logicTracks.files.isEmpty();
}

void DeltaProcessor::prepareLogicTracks()
{
    auto s = getSession();
    if (s == nullptr)
        return;
    worker.add ([this, s]
    {
        setStatus (u8 ("Lager spor for Logic …"), 0.0f);
        // Each file starts at the project start (bar 1): silence up to where the recording began,
        // so all of them land in the right place when dropped at bar 1.
        const int64 pad = jmax<int64> (0, s->timelineStart), skip = jmax<int64> (0, -s->timelineStart);
        const auto dir = s->versionDir (s->version).getChildFile ("Logic");
        StringArray files;
        static constexpr int order[] = { vocals, backing, drums, bass, guitar, piano, other };
        int done = 0;
        for (int st : order)
        {
            auto* rd = s->readers[(size_t) st].get();
            if (rd == nullptr || ! s->stemFiles[(size_t) st].existsAsFile()
                || (s->analysis != nullptr && ! s->analysis->present[(size_t) st]))
                continue;
            dir.createDirectory();
            const auto dst = dir.getChildFile (s->stemFileName (st));
            dst.deleteFile();
            auto* os = dst.createOutputStream().release();
            WavAudioFormat wav;
            // BWF time stamp = the project start (01:00:00:00 in a new Logic project): if a region
            // is dropped a little off, Edit > Move > To Recorded Position puts it exactly at bar 1.
            const auto bwf = WavAudioFormat::createBWAVMetadata (s->sourceName + " - " + u8 (stemInfo (st).name), "SLOWHAND Delta",
                                                                 s->id, Time::getCurrentTime(),
                                                                 (int64) std::llround (3600.0 * s->sampleRate), {});
            std::unique_ptr<AudioFormatWriter> w (os != nullptr ? wav.createWriterFor (os, s->sampleRate, 2, 32, bwf, 0) : nullptr);
            if (w == nullptr)
            {
                delete os;
                return setError (u8 ("Kunne ikke skrive ") + dst.getFullPathName());
            }
            constexpr int B = 65536;
            AudioBuffer<float> buf (2, B);
            buf.clear();
            for (int64 p = 0; p < pad; p += B)
                w->writeFromAudioSampleBuffer (buf, 0, (int) jmin<int64> (B, pad - p));
            for (int64 p = skip; p < s->length; p += B)
            {
                const int nn = (int) jmin<int64> (B, s->length - p);
                rd->read (&buf, 0, nn, p, true, true);
                w->writeFromAudioSampleBuffer (buf, 0, nn);
                if (worker.cancel.load())
                    return setStatus (u8 ("Avbrutt."), 0.0f);
            }
            w.reset();
            files.add (dst.getFullPathName());
            jobProgress (0.0f, 1.0f, (float) ++done / (float) numStems);
        }
        {
            const ScopedLock sl (logicTracksLock);
            logicTracks = { s->id, s->version, files };
        }
        setStatus (u8 ("Klart: dra «↗ DRA TIL TAKT 1» inn på tidslinjen og slipp nøyaktig på takt 1 (velg «Create new tracks»)."), 1.0f);
    });
}

void DeltaProcessor::exportStems (const File& folder, bool includeMix)
{
    auto s = getSession();
    if (s == nullptr)
        return;

    // Snapshot of the mixer for the mix file.
    std::array<float, numStems> gl {}, gr {};
    bool anySolo = false;
    for (int st = 0; st < numStems; ++st) anySolo = anySolo || pSolo[(size_t) st]->load() > 0.5f;
    for (int st = 0; st < numStems; ++st)
    {
        float g = levelGain (pLevel[(size_t) st]->load());
        if (pMute[(size_t) st]->load() > 0.5f || (anySolo && pSolo[(size_t) st]->load() < 0.5f)) g = 0.0f;
        const float p = pPan[(size_t) st]->load() / 100.0f;
        gl[(size_t) st] = g * (p > 0.0f ? 1.0f - p : 1.0f);
        gr[(size_t) st] = g * (p < 0.0f ? 1.0f + p : 1.0f);
    }
    const float out = Decibels::decibelsToGain (pOutput->load());

    worker.add ([this, s, folder, includeMix, gl, gr, out]
    {
        folder.createDirectory();
        int written = 0;
        for (int st = 0; st < numStems; ++st)
        {
            if (! s->stemFiles[(size_t) st].existsAsFile() || (s->analysis != nullptr && ! s->analysis->present[(size_t) st]))
                continue;
            auto dst = folder.getChildFile (s->stemFileName (st));
            dst.deleteFile();
            if (s->stemFiles[(size_t) st].copyFileTo (dst)) ++written;
            jobProgress (0.0f, 0.5f, (float) st / (float) numStems);
        }

        if (includeMix)
        {
            setStatus (u8 ("Lager miks …"), 0.5f);
            auto f = folder.getChildFile (File::createLegalFileName (s->sourceName) + " - Miks.wav");
            f.deleteFile();
            auto os = std::make_unique<FileOutputStream> (f);
            WavAudioFormat wav;
            std::unique_ptr<AudioFormatWriter> w (os->openedOk() ? wav.createWriterFor (os.get(), s->sampleRate, 2, 32, {}, 0) : nullptr); // float: no clipping
            if (w != nullptr)
            {
                os.release();
                constexpr int B = 65536;
                AudioBuffer<float> acc (2, B), tmp (2, B);
                for (int64 p = 0; p < s->length; p += B)
                {
                    const int nn = (int) jmin<int64> (B, s->length - p);
                    acc.clear();
                    for (int st = 0; st < numStems; ++st)
                    {
                        auto* rd = s->readers[(size_t) st].get();
                        if (rd == nullptr || (gl[(size_t) st] == 0.0f && gr[(size_t) st] == 0.0f)) continue;
                        rd->read (&tmp, 0, nn, p, true, true);
                        acc.addFrom (0, 0, tmp, 0, 0, nn, gl[(size_t) st] * out);
                        acc.addFrom (1, 0, tmp, 1, 0, nn, gr[(size_t) st] * out);
                    }
                    w->writeFromAudioSampleBuffer (acc, 0, nn);
                    if (! jobProgress (0.5f, 1.0f, (float) p / (float) s->length)) break;
                }
                ++written;
            }
        }
        setStatus (u8 ("Eksporterte ") + String (written) + u8 (" filer til ") + folder.getFullPathName(), 1.0f);
    });
}


//==============================================================================
// ARA

bool DeltaProcessor::isAraMode() const noexcept
{
   #if JucePlugin_Enable_ARA
    return isBoundToARA();
   #else
    return false;
   #endif
}

bool DeltaProcessor::isAraSessionCurrent() const
{
    auto s = getSession();
    return s != nullptr && s->araKey != 0 && s->araKey == araKey.load();
}

bool DeltaProcessor::araRegionsUnchanged() const noexcept
{
   #if JucePlugin_Enable_ARA
    if (auto* r = getPlaybackRenderer<AraPlaybackRenderer>())
        return r->getEditGeneration() == araKeyGeneration.load();
   #endif
    return true;
}

bool DeltaProcessor::renderOriginalAra (AudioBuffer<float>& buffer)
{
   #if JucePlugin_Enable_ARA
    if (processBlockForARA (buffer, isRealtime(), getPlayHead()))
        return true;
   #endif
    buffer.clear();
    return false;
}

#if JucePlugin_Enable_ARA
namespace
{
    struct AraSnapshot
    {
        std::vector<TimelineRegion> regions;
        std::vector<ARAAudioSource*> sources;
        int64 key = 0;
        bool accessible = true;
        String name;
    };

    AraSnapshot snapshotRegions (const std::vector<ARAPlaybackRegion*>& playbackRegions, double hostRate)
    {
        AraSnapshot snap;
        String fp = String (hostRate);
        std::vector<ARAPlaybackRegion*> sorted (playbackRegions.begin(), playbackRegions.end());
        std::sort (sorted.begin(), sorted.end(), [hostRate] (auto* a, auto* b)
                   { return a->getSampleRange (hostRate).getStart() < b->getSampleRange (hostRate).getStart(); });
        for (auto* pr : sorted)
        {
            auto* src = pr->getAudioModification()->getAudioSource();
            auto it = std::find (snap.sources.begin(), snap.sources.end(), src);
            const int idx = (int) (it - snap.sources.begin());
            if (it == snap.sources.end()) snap.sources.push_back (src);

            TimelineRegion r;
            const auto range = pr->getSampleRange (hostRate);
            r.timelineStart = range.getStart();
            r.length = range.getLength();
            r.sourceStart = pr->getStartInAudioModificationSamples();
            r.sourceLength = pr->getDurationInAudioModificationSamples();
            r.sourceRate = src->getSampleRate();
            r.source = idx;
            snap.regions.push_back (r);
            snap.accessible = snap.accessible && src->isSampleAccessEnabled();
            if (snap.name.isEmpty())
            {
                if (auto n = pr->getEffectiveName()) snap.name = String (CharPointer_UTF8 (n));
                else if (auto sn = src->getName())   snap.name = String (CharPointer_UTF8 (sn));
            }
            fp << "|" << String (src->getPersistentID().c_str()) << ":" << String (src->getSampleCount())
               << ":" << String (r.timelineStart) << ":" << String (r.length) << ":" << String (r.sourceStart)
               << ":" << String (r.sourceLength);
        }
        if (! snap.regions.empty())
            snap.key = (int64) (fp.hashCode64() | 1);   // never 0
        return snap;
    }
}
#endif

void DeltaProcessor::autoCaptureTick()
{
    // Logic stops calling a plug-in once the regions on its track have ended (and when the
    // transport stops there), so the "stopped" block may never come. While recording, no blocks
    // for a while after playing means the same as stopping.
    if (captureArmed.load() && hostPlaying.load() && capturedSeconds.load() >= minAutoSeconds
        && Time::getMillisecondCounterHiRes() - lastBlockMs.load() > 1500.0)
    {
        hostPlaying = false;
        stopCapture (true);
        return;
    }

    // In an ARA host the regions come by themselves: drop an automatic recording that never started.
    if (isAraMode())
    {
        if (captureArmed.load() && autoCapture.load() && capturedSeconds.load() <= 0.0)
            cancelCapture();
        autoCaptureDecided = true;
        return;
    }
    if (autoCaptureDecided || Time::getMillisecondCounterHiRes() - createdAt < 1500.0)
        return;   // give the host time to restore a saved project (setStateInformation)
    autoCaptureDecided = true;
    if (stateHadSession || getSession() != nullptr || hasPendingSource() || captureArmed.load() || ! worker.idle())
        return;
    startCapture();
    autoCapture = true;
    setStatus (u8 ("Klar til opptak: trykk play i Logic og spill gjennom sporet. Delta skiller når du stopper."), 0.0f);
}

void DeltaProcessor::cancelCapture()
{
    if (! captureArmed.exchange (false))
        return;
    captureThread.stopThread (2000);
    drainCapture();
    preSeparator.discard = true;
    preSeparator.signalThreadShouldExit();
    preSeparatedSeconds = 0.0;
    const ScopedLock sl (captureLock);
    capL.clear(); capR.clear();
    capL.shrink_to_fit(); capR.shrink_to_fit();
    capStart = -1;
    capturedSeconds = 0.0;
    autoCapture = false;
    setStatus ({}, 0.0f);
}

void DeltaProcessor::araTick()
{
    autoCaptureTick();
   #if JucePlugin_Enable_ARA
    if (! isBoundToARA())
        return;
    auto* renderer = getPlaybackRenderer<AraPlaybackRenderer>();
    if (renderer == nullptr)
        return;
    const double rate = getSampleRate() > 0 ? getSampleRate() : 44100.0;
    const int generation = renderer->getEditGeneration();
    const auto snap = snapshotRegions (renderer->getPlaybackRegions(), rate);
    araRegionCount = (int) snap.regions.size();
    araKey = snap.key;
    araKeyGeneration = generation;

    const auto now = Time::getMillisecondCounterHiRes();
    if (snap.key != lastAraKey)
    {
        lastAraKey = snap.key;
        araKeySince = now;
        sessionNotifier.triggerAsyncUpdate();
    }
    if (snap.key == 0 || isAraSessionCurrent() || failedAraKey.load() == snap.key)
        return;
    if (now - araKeySince < 1500.0 || ! worker.idle() || ! snap.accessible)
        return;
    startAraSeparation (false);
   #endif
}

bool DeltaProcessor::startAraSeparation (bool force)
{
   #if JucePlugin_Enable_ARA
    auto* renderer = isBoundToARA() ? getPlaybackRenderer<AraPlaybackRenderer>() : nullptr;
    if (renderer == nullptr || ! worker.idle())
        return false;
    const double rate = getSampleRate() > 0 ? getSampleRate() : 44100.0;
    auto snap = snapshotRegions (renderer->getPlaybackRegions(), rate);
    if (snap.key == 0)
    {
        setError (u8 ("Ingen regioner på sporet. Legg Delta på et spor med lyd."));
        return false;
    }
    if (! force && failedAraKey.load() == snap.key)
        return false;

    // readers are created (and later destroyed) here on the message thread; the worker only reads
    araReaders.clear();
    std::vector<ARAAudioSourceReader*> readers;
    for (auto* src : snap.sources)
    {
        araReaders.push_back (std::make_unique<ARAAudioSourceReader> (src));
        readers.push_back (araReaders.back().get());
    }
    araKey = snap.key;
    failedAraKey = 0;
    const auto settings = getRenderSettings();
    const String name = snap.name.isNotEmpty() ? snap.name : u8 ("Spor");

    worker.add ([this, snap, readers, rate, settings, name]
    {
        setStatus (u8 ("Henter sporet fra Logic …"), 0.0f);
        String err;
        int64 start = 0;
        auto audio = renderTimeline (snap.regions, rate,
            [&readers] (int source, int64 from, int n, AudioBuffer<float>& dst)
            {
                auto* r = readers[(size_t) source];
                return r->isValid() && r->read (&dst, 0, n, from, true, true);
            },
            start, err, [this] (float p) { return jobProgress (0.0f, 0.03f, p); });
        if (audio.getNumSamples() == 0)
        {
            failedAraKey = snap.key;
            if (err == "cancelled") setStatus (u8 ("Avbrutt."), 0.0f);
            else setError (err);
            return;
        }
        auto src = std::make_shared<Source>();
        src->audio = std::move (audio);
        src->sampleRate = rate;
        src->name = name;
        src->timelineStart = start;
        src->fromCapture = true;
        src->araKey = snap.key;
        runSeparation (src, settings);
        if (! isAraSessionCurrent())
            failedAraKey = snap.key;   // don't loop on errors; SKILL retries
    });
    return true;
   #else
    ignoreUnused (force);
    return false;
   #endif
}

//==============================================================================
// Transport

void DeltaProcessor::setPreviewPlaying (bool b)
{
    auto s = getSession();
    if (b && s != nullptr && previewPos.load() >= (double) s->length)
        previewPos = 0.0;
    previewPlaying = b && s != nullptr;
}

void DeltaProcessor::seek (double seconds)
{
    if (auto s = getSession())
        previewPos = std::round (jlimit (0.0, (double) s->length, seconds * s->sampleRate));
}

void DeltaProcessor::setLoop (double a, double b, bool on)
{
    auto s = getSession();
    const double sr = s != nullptr ? s->sampleRate : 44100.0;
    loopStart = std::round (jmin (a, b) * sr);
    loopEnd = std::round (jmax (a, b) * sr);
    loopOn = on;
}

Range<double> DeltaProcessor::getLoop() const
{
    auto s = getSession();
    const double sr = s != nullptr ? s->sampleRate : 44100.0;
    return { loopStart.load() / sr, loopEnd.load() / sr };
}

double DeltaProcessor::getPlayPositionSeconds() const
{
    auto s = getSession();
    return s != nullptr ? displayPos.load() / s->sampleRate : 0.0;
}

//==============================================================================
int DeltaProcessor::getNumPrograms() { return jmax (1, presets->getNumFactoryPresets()); }

void DeltaProcessor::setCurrentProgram (int index)
{
    if (isPositiveAndBelow (index, presets->getNumFactoryPresets()))
    {
        currentProgram = index;
        presets->loadFactoryPreset (index);
    }
}

const String DeltaProcessor::getProgramName (int index) { return presets->getFactoryPresetName (index); }

void DeltaProcessor::getStateInformation (MemoryBlock& destData)
{
    auto st = apvts.copyState();
    if (auto s = getSession())
        st.setProperty ("session", s->id, nullptr);
    else
        st.removeProperty ("session", nullptr);
    if (auto xml = st.createXml())
        copyXmlToBinary (*xml, destData);
}

void DeltaProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    auto xml = getXmlFromBinary (data, sizeInBytes);
    if (xml == nullptr || ! xml->hasTagName (apvts.state.getType()))
        return;
    auto tree = ValueTree::fromXml (*xml);
    const String id = tree.getProperty ("session").toString();
    stateHadSession = id.isNotEmpty();
    if (stateHadSession && captureArmed.load() && capturedSeconds.load() <= 0.0)
        cancelCapture();   // a saved project with stems: no automatic recording
    tree.removeProperty ("session", nullptr);
    apvts.replaceState (tree);
    trackMuted = (bool) apvts.state.getProperty ("trackMuted", false);

    auto cur = getSession();
    if (id.isNotEmpty() && (cur == nullptr || cur->id != id))
        loadSessionAsync (id);
    else if (id.isEmpty() && cur != nullptr)
        clearSession();
}

void DeltaProcessor::updateTrackProperties (const TrackProperties& p)
{
    const ScopedLock sl (trackNameLock);
    trackName = p.name;
}

AudioProcessorEditor* DeltaProcessor::createEditor() { return new DeltaEditor (*this); }

AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new DeltaProcessor(); }

#if JucePlugin_Enable_ARA
const ARA::ARAFactory* JUCE_CALLTYPE createARAFactory()
{
    return juce::ARADocumentControllerSpecialisation::createARAFactory<delta::AraDocumentController>();
}
#endif
