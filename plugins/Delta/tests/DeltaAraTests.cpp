// Delta in ARA mode, end to end: a minimal ARA host (like Logic, much simplified) loads the built
// Delta.vst3, puts one region of a test file on the timeline and checks that Delta
//   1. plays the original region while there are no stems,
//   2. reads the region by itself and separates it (real Core ML), without any playback,
//   3. then plays the stems sample-aligned with the timeline, silence outside the region,
//   4. falls back to the original immediately when the region is moved, and separates again.
// Built and run by scripts/build.sh (after the plugin), like DeltaTests.
//
// The host-side controller classes follow JUCE's AudioPluginHost (extras/AudioPluginHost/Source/Plugins/ARAPlugin.h).

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <ARA_API/ARAInterface.h>
#include <ARA_Library/Dispatch/ARAHostDispatch.h>
#include "IsolatedSessions.h"

using namespace juce;

namespace
{
    int failures = 0, checks = 0;
    void check (bool ok, const char* what, const String& detail)
    {
        ++checks;
        if (! ok) ++failures;
        printf ("  [%s] %s  (%s)\n", ok ? " OK " : "FEIL", String (CharPointer_UTF8 (what)).toRawUTF8(), detail.toRawUTF8());
        fflush (stdout);
    }

    constexpr double sr = 48000.0;
    constexpr int block = 512;

    //==========================================================================
    class FileAudioSource
    {
    public:
        FileAudioSource (ARA::Host::DocumentController& dc, const File& f)
            : reader ([&f] { auto r = std::unique_ptr<MemoryMappedAudioFormatReader> (WavAudioFormat().createMemoryMappedReader (f));
                             r->mapEntireFile(); return r; }()),
              persistentId (f.getFullPathName()),
              source (Converter::toHostRef (this), dc, properties())
        {
            source.enableAudioSourceSamplesAccess (true);
        }

        bool read (float* const* buffers, int64 start, int64 n)
        {
            return reader->read (buffers, (int) reader->numChannels, start, (int) n);
        }

        MemoryMappedAudioFormatReader& getReader() { return *reader; }
        ARAHostModel::AudioSource& get() { return source; }
        using Converter = ARAHostModel::ConversionFunctions<FileAudioSource*, ARA::ARAAudioSourceHostRef>;

    private:
        ARA::ARAAudioSourceProperties properties() const
        {
            auto p = ARAHostModel::AudioSource::getEmptyProperties();
            p.name = "Testmiks";
            p.persistentID = persistentId.toRawUTF8();
            p.sampleCount = reader->lengthInSamples;
            p.sampleRate = reader->sampleRate;
            p.channelCount = (int) reader->numChannels;
            p.merits64BitSamples = false;
            return p;
        }

        std::unique_ptr<MemoryMappedAudioFormatReader> reader;
        String persistentId;
        ARAHostModel::AudioSource source;
    };

    class AudioAccessController final : public ARA::Host::AudioAccessControllerInterface
    {
    public:
        ARA::ARAAudioReaderHostRef createAudioReaderForSource (ARA::ARAAudioSourceHostRef src, bool use64) noexcept override
        {
            auto r = std::make_unique<Reader> (Reader { src, use64 });
            auto ref = Converter::toHostRef (r.get());
            readers.emplace (r.get(), std::move (r));
            return ref;
        }
        bool readAudioSamples (ARA::ARAAudioReaderHostRef ref, ARA::ARASamplePosition pos, ARA::ARASampleCount n, void* const* buffers) noexcept override
        {
            auto* r = Converter::fromHostRef (ref);
            if (r->use64) return false;
            return FileAudioSource::Converter::fromHostRef (r->source)->read (reinterpret_cast<float* const*> (buffers), pos, n);
        }
        void destroyAudioReader (ARA::ARAAudioReaderHostRef ref) noexcept override { readers.erase (Converter::fromHostRef (ref)); }

    private:
        struct Reader { ARA::ARAAudioSourceHostRef source; bool use64; };
        using Converter = ARAHostModel::ConversionFunctions<Reader*, ARA::ARAAudioReaderHostRef>;
        std::map<Reader*, std::unique_ptr<Reader>> readers;
    };

    class ArchivingController final : public ARA::Host::ArchivingControllerInterface
    {
    public:
        ARA::ARASize getArchiveSize (ARA::ARAArchiveReaderHostRef) noexcept override { return 0; }
        bool readBytesFromArchive (ARA::ARAArchiveReaderHostRef, ARA::ARASize, ARA::ARASize, ARA::ARAByte*) noexcept override { return false; }
        bool writeBytesToArchive (ARA::ARAArchiveWriterHostRef, ARA::ARASize, ARA::ARASize, const ARA::ARAByte*) noexcept override { return true; }
        void notifyDocumentArchivingProgress (float) noexcept override {}
        void notifyDocumentUnarchivingProgress (float) noexcept override {}
        ARA::ARAPersistentID getDocumentArchiveID (ARA::ARAArchiveReaderHostRef) noexcept override { return nullptr; }
    };

    class ContentAccessController final : public ARA::Host::ContentAccessControllerInterface
    {
    public:
        bool isMusicalContextContentAvailable (ARA::ARAMusicalContextHostRef, ARA::ARAContentType) noexcept override { return false; }
        ARA::ARAContentGrade getMusicalContextContentGrade (ARA::ARAMusicalContextHostRef, ARA::ARAContentType) noexcept override { return 0; }
        ARA::ARAContentReaderHostRef createMusicalContextContentReader (ARA::ARAMusicalContextHostRef, ARA::ARAContentType, const ARA::ARAContentTimeRange*) noexcept override { return nullptr; }
        bool isAudioSourceContentAvailable (ARA::ARAAudioSourceHostRef, ARA::ARAContentType) noexcept override { return false; }
        ARA::ARAContentGrade getAudioSourceContentGrade (ARA::ARAAudioSourceHostRef, ARA::ARAContentType) noexcept override { return 0; }
        ARA::ARAContentReaderHostRef createAudioSourceContentReader (ARA::ARAAudioSourceHostRef, ARA::ARAContentType, const ARA::ARAContentTimeRange*) noexcept override { return nullptr; }
        ARA::ARAInt32 getContentReaderEventCount (ARA::ARAContentReaderHostRef) noexcept override { return 0; }
        const void* getContentReaderDataForEvent (ARA::ARAContentReaderHostRef, ARA::ARAInt32) noexcept override { return nullptr; }
        void destroyContentReader (ARA::ARAContentReaderHostRef) noexcept override {}
    };

    class ModelUpdateController final : public ARA::Host::ModelUpdateControllerInterface
    {
    public:
        void notifyAudioSourceAnalysisProgress (ARA::ARAAudioSourceHostRef, ARA::ARAAnalysisProgressState, float) noexcept override {}
        void notifyAudioSourceContentChanged (ARA::ARAAudioSourceHostRef, const ARA::ARAContentTimeRange*, ARA::ContentUpdateScopes) noexcept override {}
        void notifyAudioModificationContentChanged (ARA::ARAAudioModificationHostRef, const ARA::ARAContentTimeRange*, ARA::ContentUpdateScopes) noexcept override {}
        void notifyPlaybackRegionContentChanged (ARA::ARAPlaybackRegionHostRef, const ARA::ARAContentTimeRange*, ARA::ContentUpdateScopes) noexcept override {}
    };

    class PlaybackController final : public ARA::Host::PlaybackControllerInterface
    {
    public:
        void requestStartPlayback() noexcept override {}
        void requestStopPlayback() noexcept override {}
        void requestSetPlaybackPosition (ARA::ARATimePosition) noexcept override {}
        void requestSetCycleRange (ARA::ARATimePosition, ARA::ARATimeDuration) noexcept override {}
        void requestEnableCycle (bool) noexcept override {}
    };

    struct PlayHead final : AudioPlayHead
    {
        Optional<PositionInfo> getPosition() const override
        {
            PositionInfo p;
            p.setTimeInSamples (pos);
            p.setTimeInSeconds ((double) pos / sr);
            p.setIsPlaying (playing);
            return p;
        }
        int64 pos = 0;
        bool playing = true;
    };

    AudioBuffer<float> testMusic (int n)
    {
        Random rng (5);
        AudioBuffer<float> b (2, n);
        for (int i = 0; i < n; ++i)
        {
            const double t = i / sr;
            const float tone = 0.25f * (float) std::sin (2 * MathConstants<double>::pi * 220.0 * t) * (std::fmod (t, 1.0) < 0.6 ? 1.0f : 0.3f)
                             + 0.12f * (float) std::sin (2 * MathConstants<double>::pi * 82.4 * t);
            const float hit = std::fmod (t, 0.5) < 0.03 ? 0.4f * (rng.nextFloat() * 2.0f - 1.0f) : 0.0f;
            b.setSample (0, i, tone + hit);
            b.setSample (1, i, 0.9f * tone + hit);
        }
        return b;
    }

    double snrDb (const float* ref, const float* x, int n)
    {
        double e = 0, d = 0;
        for (int i = 0; i < n; ++i) { e += (double) ref[i] * ref[i]; d += ((double) x[i] - ref[i]) * ((double) x[i] - ref[i]); }
        return 10.0 * std::log10 ((e + 1e-20) / (d + 1e-20));
    }
}

int main()
{
    ScopedJuceInitialiser_GUI init;
    const IsolatedSessions isolated;   // the plug-in (loaded in this process) uses a private session folder
    const File vst3 (DELTA_VST3_PATH);
    printf ("\n== ARA-vert: %s\n", vst3.getFullPathName().toRawUTF8());

    // test file: 8 s of "music"
    const auto dir = File::createTempFile ("delta-ara");
    dir.createDirectory();
    const auto wavFile = dir.getChildFile ("miks.wav");
    const auto music = testMusic ((int) (8 * sr));
    {
        auto os = std::make_unique<FileOutputStream> (wavFile);
        std::unique_ptr<AudioFormatWriter> w (WavAudioFormat().createWriterFor (os.get(), sr, 2, 32, {}, 0));
        os.release();
        w->writeFromAudioSampleBuffer (music, 0, music.getNumSamples());
    }

    VST3PluginFormat format;
    OwnedArray<PluginDescription> descs;
    format.findAllTypesForFile (descs, vst3.getFullPathName());
    check (descs.size() == 1 && descs[0]->hasARAExtension, "Delta.vst3 melder ARA-støtte", descs.size() == 1 ? descs[0]->name : String ("ikke funnet"));
    if (descs.isEmpty()) return 1;

    String err;
    std::unique_ptr<AudioPluginInstance> plugin (format.createInstanceFromDescription (*descs[0], sr, block, err));
    if (plugin == nullptr) { check (false, "plugin lastes", err); return 1; }

    ARAFactoryWrapper factory;
    bool gotFactory = false;
    createARAFactoryAsync (*plugin, [&] (ARAFactoryWrapper f) { factory = std::move (f); gotFactory = true; });
    for (int i = 0; i < 100 && ! gotFactory; ++i) MessageManager::getInstance()->runDispatchLoopUntil (20);
    check (factory.get() != nullptr, "ARA-fabrikk", "");
    if (factory.get() == nullptr) return 1;

    auto dc = ARAHostDocumentController::create (std::move (factory), "Delta test",
                                                 std::make_unique<AudioAccessController>(), std::make_unique<ArchivingController>(),
                                                 std::make_unique<ContentAccessController>(), std::make_unique<ModelUpdateController>(),
                                                 std::make_unique<PlaybackController>());
    const auto roles = ARA::kARAPlaybackRendererRole | ARA::kARAEditorRendererRole | ARA::kARAEditorViewRole;
    auto ext = dc->bindDocumentToPluginInstance (*plugin, roles, roles);
    auto playbackRenderer = std::make_unique<ARAHostModel::PlaybackRendererInterface> (ext.getPlaybackRendererInterface());
    auto& hostDc = dc->getDocumentController();

    // model: context, track, source, modification, one region at 2.0 s on the timeline
    struct Dummy {};
    Dummy ctxTag, seqTag, modTag, regTag;
    auto ctxProps = ARAHostModel::MusicalContext::getEmptyProperties();
    ctxProps.name = "Kontekst";
    std::unique_ptr<FileAudioSource> source;
    std::unique_ptr<ARAHostModel::MusicalContext> context;
    std::unique_ptr<ARAHostModel::RegionSequence> sequence;
    std::unique_ptr<ARAHostModel::AudioModification> modification;
    std::unique_ptr<ARAHostModel::PlaybackRegion> region;

    auto regionProps = [&] (double startTime)
    {
        auto p = ARAHostModel::PlaybackRegion::getEmptyProperties();
        p.transformationFlags = ARA::kARAPlaybackTransformationNoChanges;
        p.startInModificationTime = 0.5;      // the region starts 0.5 s into the file
        p.durationInModificationTime = 6.0;
        p.startInPlaybackTime = startTime;
        p.durationInPlaybackTime = 6.0;
        p.musicalContextRef = context->getPluginRef();
        p.regionSequenceRef = sequence->getPluginRef();
        p.name = "Region";
        return p;
    };

    {
        const ARAEditGuard guard (hostDc);
        context = std::make_unique<ARAHostModel::MusicalContext> (reinterpret_cast<ARA::ARAMusicalContextHostRef> (&ctxTag), hostDc, ctxProps);
        auto seqProps = ARAHostModel::RegionSequence::getEmptyProperties();
        seqProps.name = "Spor 1";
        seqProps.orderIndex = 0;
        seqProps.musicalContextRef = context->getPluginRef();
        sequence = std::make_unique<ARAHostModel::RegionSequence> (reinterpret_cast<ARA::ARARegionSequenceHostRef> (&seqTag), hostDc, seqProps);
        source = std::make_unique<FileAudioSource> (hostDc, wavFile);
        auto modProps = ARAHostModel::AudioModification::getEmptyProperties();
        modProps.persistentID = "mod";
        modification = std::make_unique<ARAHostModel::AudioModification> (reinterpret_cast<ARA::ARAAudioModificationHostRef> (&modTag), hostDc, source->get(), modProps);
        region = std::make_unique<ARAHostModel::PlaybackRegion> (reinterpret_cast<ARA::ARAPlaybackRegionHostRef> (&regTag), hostDc, *modification, regionProps (2.0));
    }
    playbackRenderer->add (*region);     // while unprepared, as ARA requires

    PlayHead ph;
    plugin->setPlayHead (&ph);
    plugin->enableAllBuses();
    plugin->prepareToPlay (sr, block);

    // VST3 hosts see numeric IDs, so find the mute parameters by name ("Vokal Mute", …)
    std::vector<AudioProcessorParameter*> mutes;
    for (auto* p : plugin->getParameters())
        if (p->getName (100).endsWith (" Mute"))
            mutes.push_back (p);
    auto muteAll = [&] (bool m) { for (auto* p : mutes) p->setValueNotifyingHost (m ? 1.0f : 0.0f); };
    check (mutes.size() == 7, "mute-parametere synlige for verten", String ((int) mutes.size()) + " av 7");

    // sessions made by this test are removed at the end
    const auto sessions = isolated.dir;
    StringArray existing;
    for (auto& d : sessions.findChildFiles (File::findDirectories, false)) existing.add (d.getFileName());

    // like a host: some time passes between prepareToPlay and playback (the region reader buffers ahead)
    MessageManager::getInstance()->runDispatchLoopUntil (1000);

    MidiBuffer midi;
    auto render = [&] (int64 hostPos, int n)
    {
        AudioBuffer<float> out (2, n);
        out.clear();
        AudioBuffer<float> b (2, block);
        for (int done = 0; done < n; done += block)
        {
            b.clear();
            ph.pos = hostPos + done;
            plugin->processBlock (b, midi);
            for (int c = 0; c < 2; ++c) out.copyFrom (c, done, b, c, 0, jmin (block, n - done));
        }
        return out;
    };
    // the file sample heard at host position p (region at 'regionStart' s, 0.5 s into the file)
    auto fileAt = [&] (double regionStart, int64 p) { return (int) (p - (int64) (regionStart * sr) + (int64) (0.5 * sr)); };

    muteAll (true);
    const int64 probe = (int64) (4.0 * sr);
    render (probe, 8 * block);                               // playback starts here: the reader buffers ahead
    MessageManager::getInstance()->runDispatchLoopUntil (300);
    auto before = render (probe, 8 * block);
    const double origSnr = snrDb (music.getReadPointer (0) + fileAt (2.0, probe), before.getReadPointer (0), before.getNumSamples());
    check (origSnr > 60.0, "uten stemmer spilles originalregionen (på riktig sted)", String (origSnr, 1) + " dB");

    // wait: Delta reads the region by itself and separates (nothing is played meanwhile)
    const auto t0 = Time::getMillisecondCounterHiRes();
    bool separated = false;
    while (Time::getMillisecondCounterHiRes() - t0 < 120000.0)
    {
        MessageManager::getInstance()->runDispatchLoopUntil (250);
        render (probe, 4 * block);   // let the mute fades settle
        if (render (probe, 4 * block).getMagnitude (0, 4 * block) < 1.0e-4f) { separated = true; break; }
    }
    check (separated, "regionen hentes og skilles automatisk", String ((Time::getMillisecondCounterHiRes() - t0) / 1000.0, 1) + " s");

    muteAll (false);
    for (int k = 0; k < 6; ++k) render (probe, 4 * block);
    auto stemsOut = render (probe, 8 * block);
    const double stemSnr = snrDb (music.getReadPointer (0) + fileAt (2.0, probe), stemsOut.getReadPointer (0), stemsOut.getNumSamples());
    check (separated && stemSnr > 40.0, "stemmene summerer til regionen, i takt med tidslinjen", String (stemSnr, 1) + " dB");

    auto outside = render ((int64) (1.0 * sr), 4 * block);
    check (outside.getMagnitude (0, 4 * block) < 1.0e-6f, "stille utenfor regionen", String (outside.getMagnitude (0, 4 * block)));

    // move the region to 3.0 s: the old stems must not be played at the old place
    muteAll (true);
    for (int k = 0; k < 6; ++k) render (probe, 4 * block);
    region->update (regionProps (3.0));
    auto moved = render ((int64) (5.0 * sr), 8 * block);
    const double movedSnr = snrDb (music.getReadPointer (0) + fileAt (3.0, (int64) (5.0 * sr)), moved.getReadPointer (0), moved.getNumSamples());
    check (movedSnr > 60.0, "flyttet region: originalen spilles straks på nytt sted", String (movedSnr, 1) + " dB");

    const auto t1 = Time::getMillisecondCounterHiRes();
    bool again = false;
    while (Time::getMillisecondCounterHiRes() - t1 < 120000.0)
    {
        MessageManager::getInstance()->runDispatchLoopUntil (250);
        render ((int64) (5.0 * sr), 4 * block);
        if (render ((int64) (5.0 * sr), 4 * block).getMagnitude (0, 4 * block) < 1.0e-4f) { again = true; break; }
    }
    check (again, "skilles på nytt etter flyttingen", String ((Time::getMillisecondCounterHiRes() - t1) / 1000.0, 1) + " s");

    // Delta removes the stems of the old region layout itself: exactly one new session must be left
    StringArray created;
    for (auto& d : sessions.findChildFiles (File::findDirectories, false))
        if (! existing.contains (d.getFileName())) created.add (d.getFileName());
    check (created.size() == 1, "gammel analyse slettet etter ny skilling", String (created.size()) + " ny(e) økt(er)");

    // teardown in the order of JUCE's AudioPluginHost: model objects, renderer interface, document, plug-in
    plugin->releaseResources();
    {
        const ARAEditGuard guard (hostDc);
        region.reset(); modification.reset(); source.reset(); sequence.reset(); context.reset();
    }
    playbackRenderer.reset();
    dc.reset();
    plugin.reset();

    for (auto& id : created)
        sessions.getChildFile (id).deleteRecursively();
    dir.deleteRecursively();

    printf ("\n%d av %d kontroller OK%s\n", checks - failures, checks, failures ? "  –  FEIL!" : "");
    return failures == 0 ? 0 : 1;
}
