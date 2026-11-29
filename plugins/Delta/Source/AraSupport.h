#pragma once

// ARA 2 (Audio Random Access): in Logic (and other ARA hosts) Delta reads the regions on its track
// directly, like Melodyne – no need to play the song through first.
//
//  * AraDocumentController – the plug-in side of the host's ARA document. Delta keeps nothing in
//                            the ARA archive: the separated stems are referenced from the plug-in state.
//  * AraPlaybackRenderer   – plays the track's original regions while there are no (current) stems,
//                            and for ORIGINAL (A/B). In ARA mode the host does not feed the regions'
//                            audio to the plug-in input, the plug-in renders them itself.

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>

#if JucePlugin_Enable_ARA

namespace delta
{
    class AraPlaybackRenderer final : public juce::ARAPlaybackRenderer
    {
    public:
        AraPlaybackRenderer (ARA::PlugIn::DocumentController* dc, juce::ReadWriteLock& lock, const std::atomic<int>& generation)
            : juce::ARAPlaybackRenderer (dc), documentLock (lock), editGeneration (generation) {}

        /** Increases after every edit of the host's ARA document (regions moved, trimmed, …). */
        int getEditGeneration() const noexcept { return editGeneration.load(); }

        void prepareToPlay (double rate, int maxBlock, int channels, juce::AudioProcessor::ProcessingPrecision,
                            AlwaysNonRealtime alwaysNonRealtime) override
        {
            sampleRate = rate;
            numChannels = channels;
            maximumSamplesPerBlock = maxBlock;
            temp.setSize (juce::jmax (2, channels), maxBlock);
            readers.clear();
            for (auto* region : getPlaybackRegions())
            {
                auto* source = region->getAudioModification()->getAudioSource();
                if (readers.find (source) != readers.end())
                    continue;
                auto reader = std::make_unique<juce::ARAAudioSourceReader> (source);
                if (alwaysNonRealtime == AlwaysNonRealtime::no)
                    readers[source] = std::make_unique<juce::BufferingAudioReader> (reader.release(), *thread,
                                                                                     juce::jmax (4 * maxBlock, (int) (2.0 * rate)));
                else
                    readers[source] = std::move (reader);
            }
        }

        void releaseResources() override { readers.clear(); }

        bool processBlock (juce::AudioBuffer<float>& buffer, juce::AudioProcessor::Realtime realtime,
                           const juce::AudioPlayHead::PositionInfo& pos) noexcept override
        {
            const juce::ScopedTryReadLock lock (documentLock);
            buffer.clear();
            if (! lock.isLocked() || ! pos.getIsPlaying())
                return true;

            const int n = buffer.getNumSamples();
            const auto block = juce::Range<juce::int64>::withStartAndLength (pos.getTimeInSamples().orFallback (0), n);
            bool ok = true;

            for (auto* region : getPlaybackRegions())
            {
                const auto play = region->getSampleRange (sampleRate, juce::ARAPlaybackRegion::IncludeHeadAndTail::no);
                auto range = block.getIntersectionWith (play);
                if (range.isEmpty())
                    continue;
                auto* source = region->getAudioModification()->getAudioSource();
                auto it = readers.find (source);
                if (it == readers.end() || std::abs (source->getSampleRate() - sampleRate) > 0.01)
                {
                    ok = false;   // sample-rate conversion is only done for separation, not for raw playback
                    continue;
                }
                const juce::int64 offset = region->getStartInAudioModificationSamples() - play.getStart();
                range = range.getIntersectionWith (juce::Range<juce::int64> (region->getStartInAudioModificationSamples(),
                                                                             region->getEndInAudioModificationSamples()).movedToStartAt (play.getStart()));
                if (range.isEmpty())
                    continue;

                if (auto* buffered = dynamic_cast<juce::BufferingAudioReader*> (it->second.get()))
                    buffered->setReadTimeout (realtime == juce::AudioProcessor::Realtime::no ? 100 : 0);

                const int count = (int) range.getLength();
                const int at = (int) (range.getStart() - block.getStart());
                temp.clear (0, count);
                if (! it->second->read (&temp, 0, count, range.getStart() + offset, true, true))
                    ok = false;
                for (int c = 0; c < buffer.getNumChannels(); ++c)
                    buffer.addFrom (c, at, temp, juce::jmin (c, temp.getNumChannels() - 1), 0, count);
            }
            return ok;
        }

        using juce::ARAPlaybackRenderer::processBlock;

    private:
        struct SharedThread : juce::TimeSliceThread
        {
            SharedThread() : juce::TimeSliceThread ("Delta ARA reader") { startThread (Priority::high); }
        };

        juce::ReadWriteLock& documentLock;
        const std::atomic<int>& editGeneration;
        juce::SharedResourcePointer<SharedThread> thread;
        std::map<juce::ARAAudioSource*, std::unique_ptr<juce::AudioFormatReader>> readers;
        juce::AudioBuffer<float> temp;
        double sampleRate = 44100.0;
        int numChannels = 2, maximumSamplesPerBlock = 512;
    };

    class AraDocumentController final : public juce::ARADocumentControllerSpecialisation
    {
    public:
        using juce::ARADocumentControllerSpecialisation::ARADocumentControllerSpecialisation;

        juce::ReadWriteLock documentLock;   // held for writing while the host edits the document
        std::atomic<int> editGeneration { 0 };

    protected:
        void willBeginEditing (juce::ARADocument*) override { documentLock.enterWrite(); }
        void didEndEditing (juce::ARADocument*) override    { ++editGeneration; documentLock.exitWrite(); }

        juce::ARAPlaybackRenderer* doCreatePlaybackRenderer() noexcept override
        {
            return new AraPlaybackRenderer (getDocumentController(), documentLock, editGeneration);
        }

        bool doRestoreObjectsFromStream (juce::ARAInputStream&, const juce::ARARestoreObjectsFilter*) noexcept override { return true; }
        bool doStoreObjectsToStream (juce::ARAOutputStream&, const juce::ARAStoreObjectsFilter*) noexcept override        { return true; }
    };
}

#endif
