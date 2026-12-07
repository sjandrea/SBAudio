#pragma once

// A separated song on disk:
//   ~/Library/Application Support/SLOWHAND/Delta/Sessions/<id>/
//       source.flac              the original (host sample rate, 24 bit, at -12 dB for headroom)
//       raw_<source>.flac        network output (same scale), needed to re-render with other settings
//       v<n>/<Song> - <Stem>.wav finished stems (32-bit float), memory-mapped for playback / dragged out
//       v<n>/Logic/…             the same stems padded to start at bar 1 (↗ SPOR I LOGIC)
//       session.xml              metadata + analysis summary
//
// The audio thread reads the finished stems through memory-mapped readers (no allocation, no locks).

#include <juce_audio_formats/juce_audio_formats.h>
#include <cstdlib>
#include "StemDsp.h"

namespace delta
{
    inline juce::String u8 (const char* s) { return juce::String (juce::CharPointer_UTF8 (s)); }

    struct StemInfo
    {
        const char* key;        // parameter-ID prefix and file key – never change
        const char* name;       // Norwegian, UTF-8
        juce::uint32 colour;
    };

    inline const StemInfo& stemInfo (int s)
    {
        static const StemInfo infos[numStems] = {
            { "vocals",  "Vokal",   0xffb48cff },
            { "backing", "Kor",     0xffff7fb8 },
            { "drums",   "Trommer", 0xffffa53d },
            { "bass",    "Bass",    0xffe0566b },
            { "guitar",  "Gitar",   0xff7fd36b },
            { "piano",   "Piano",   0xff3fd0c9 },
            { "other",   "Resten",  0xff8b9bbd },
        };
        return infos[juce::jlimit (0, numStems - 1, s)];
    }

    inline const char* modelSourceKey (int s)
    {
        static const char* keys[] = { "drums", "bass", "other", "vocals", "guitar", "piano" };
        return keys[juce::jlimit (0, numModelSources - 1, s)];
    }

    struct RenderSettings
    {
        int quality = 0;          // 0 = Rask, 1 = Høy, 2 = Maks
        int refine = 1;           // 0 = Av, 1 = Myk, 2 = Sterk
        bool splitVocals = false;
        float leadWidth = 0.5f;
        int instruments = allInstruments;   // bit per Stem: which instruments are in the song

        bool hasStem (int stem) const
        {
            if (stem == backing) return splitVocals && (instruments & (1 << vocals)) != 0;
            return (instruments & (1 << stem)) != 0;
        }

        /** BS-RoFormer: chunks covering each sample (2 = the model's default). */
        int maskOverlaps() const { return quality == 0 ? 2 : quality == 2 ? 6 : 3; }

        SeparationOptions separation() const
        {
            switch (quality)
            {
                case 0:  return { 0.25f, 0 };
                case 2:  return { 0.75f, 4 };
                default: return { 0.50f, 2 };
            }
        }
        RefineOptions refineOptions() const { return { refine, splitVocals, leadWidth, instruments }; }
        bool sameRender (const RenderSettings& o) const
        {
            return refine == o.refine && splitVocals == o.splitVocals && std::abs (leadWidth - o.leadWidth) < 1.0e-3f
                && instruments == o.instruments;
        }
    };

    class Session
    {
    public:
        static juce::File rootDirectory()
        {
            // tests point this at a private temp folder so they never touch the user's analyses
            if (const char* over = std::getenv ("DELTA_SESSIONS_DIR"); over != nullptr && *over != 0)
                return juce::File (juce::String (juce::CharPointer_UTF8 (over)));
            return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
                       .getChildFile ("Application Support/SLOWHAND/Delta/Sessions");
        }

        juce::String id;
        juce::File dir;
        juce::String sourceName;      // e.g. file name without extension, or "Opptak"
        double sampleRate = 44100.0;
        juce::int64 length = 0;       // samples at sampleRate
        juce::int64 timelineStart = 0;// host timeline position (samples at sampleRate) of sample 0
        bool fromCapture = false;
        juce::int64 araKey = 0;       // ARA: fingerprint of the track's regions this was made from (0 = not ARA)
        juce::String model = "demucs";   // network that made the raw stems: "roformer" (BS-RoFormer SW) or "demucs"
        int version = 0;
        RenderSettings settings;
        std::shared_ptr<const Analysis> analysis;

        std::array<juce::File, numStems> stemFiles;
        std::array<std::unique_ptr<juce::MemoryMappedAudioFormatReader>, numStems> readers;

        juce::File sourceFile() const               { return dir.getChildFile ("source.flac"); }
        juce::File rawFile (int modelSource) const  { return dir.getChildFile (juce::String ("raw_") + modelSourceKey (modelSource) + ".flac"); }
        juce::File versionDir (int v) const         { return dir.getChildFile ("v" + juce::String (v)); }

        /** A version whose files were handed to Logic: a project may play them straight from here
            (Logic doesn't always copy dropped files), so it must never be deleted automatically. */
        bool isVersionInUse (int v) const
        {
            return versionDir (v).getChildFile ("Logic").isDirectory() || versionDir (v).getChildFile (".in-use").existsAsFile();
        }
        bool anyVersionInUse() const
        {
            for (auto& d : dir.findChildFiles (juce::File::findDirectories, false, "v*"))
                if (isVersionInUse (d.getFileName().substring (1).getIntValue()))
                    return true;
            return false;
        }
        void markVersionInUse() const   { versionDir (version).getChildFile (".in-use").create(); }
        /** The next free version number (another instance may have rendered this session too). */
        int nextVersion() const
        {
            int v = version + 1;
            while (versionDir (v).exists()) ++v;
            return v;
        }
        bool hasRaw() const
        {
            for (int s = 0; s < numModelSources; ++s)
                if (! rawFile (s).existsAsFile()) return false;
            return sourceFile().existsAsFile();
        }

        juce::String stemFileName (int stem) const
        {
            auto base = juce::File::createLegalFileName (sourceName.isEmpty() ? juce::String ("Delta") : sourceName);
            return base + " - " + u8 (stemInfo (stem).name) + ".wav";
        }

        /** Opens memory-mapped readers for the stems of 'version'. */
        bool openStems()
        {
            juce::WavAudioFormat wav;
            bool any = false;
            for (int s = 0; s < numStems; ++s)
            {
                readers[(size_t) s].reset();
                stemFiles[(size_t) s] = versionDir (version).getChildFile (stemFileName (s));
                if (! stemFiles[(size_t) s].existsAsFile())
                    continue;
                std::unique_ptr<juce::MemoryMappedAudioFormatReader> r (wav.createMemoryMappedReader (stemFiles[(size_t) s]));
                if (r != nullptr && r->mapEntireFile() && r->getMappedSection().getLength() >= r->lengthInSamples)
                {
                    // touch every page once so playback doesn't fault on first use
                    const juce::int64 step = juce::jmax<juce::int64> (1, 4096 / juce::jmax (1, (int) (r->bitsPerSample / 8 * r->numChannels)));
                    for (juce::int64 i = 0; i < r->lengthInSamples; i += step)
                        r->touchSample (i);
                    readers[(size_t) s] = std::move (r);
                    any = true;
                }
            }
            return any;
        }

        bool saveInfo() const
        {
            juce::XmlElement x ("DeltaSession");
            x.setAttribute ("id", id);
            x.setAttribute ("sourceName", sourceName);
            x.setAttribute ("sampleRate", sampleRate);
            x.setAttribute ("length", juce::String (length));
            x.setAttribute ("timelineStart", juce::String (timelineStart));
            x.setAttribute ("fromCapture", fromCapture);
            x.setAttribute ("araKey", juce::String (araKey));
            x.setAttribute ("model", model);
            x.setAttribute ("version", version);
            x.setAttribute ("quality", settings.quality);
            x.setAttribute ("refine", settings.refine);
            x.setAttribute ("splitVocals", settings.splitVocals);
            x.setAttribute ("leadWidth", settings.leadWidth);
            x.setAttribute ("instruments", settings.instruments);
            if (analysis != nullptr)
            {
                x.setAttribute ("bpm", analysis->bpm);
                x.setAttribute ("key", analysis->key);
            }
            return x.writeTo (dir.getChildFile ("session.xml"));
        }

        static std::unique_ptr<Session> loadInfo (const juce::String& sessionId)
        {
            auto d = rootDirectory().getChildFile (sessionId);
            auto xml = juce::XmlDocument::parse (d.getChildFile ("session.xml"));
            if (xml == nullptr || ! xml->hasTagName ("DeltaSession"))
                return nullptr;
            auto s = std::make_unique<Session>();
            s->id = sessionId;
            s->dir = d;
            s->sourceName = xml->getStringAttribute ("sourceName");
            s->sampleRate = xml->getDoubleAttribute ("sampleRate", 44100.0);
            s->length = xml->getStringAttribute ("length").getLargeIntValue();
            s->timelineStart = xml->getStringAttribute ("timelineStart").getLargeIntValue();
            s->fromCapture = xml->getBoolAttribute ("fromCapture");
            s->araKey = xml->getStringAttribute ("araKey").getLargeIntValue();
            s->model = xml->getStringAttribute ("model", "demucs");
            s->version = xml->getIntAttribute ("version");
            s->settings.quality = xml->getIntAttribute ("quality", 1);
            s->settings.refine = xml->getIntAttribute ("refine", 1);
            s->settings.splitVocals = xml->getBoolAttribute ("splitVocals");
            s->settings.leadWidth = (float) xml->getDoubleAttribute ("leadWidth", 0.5);
            s->settings.instruments = xml->getIntAttribute ("instruments", allInstruments);
            return s;
        }

        static juce::String newId()
        {
            return juce::Time::getCurrentTime().formatted ("%Y%m%d-%H%M%S-") + juce::String::toHexString (juce::Random::getSystemRandom().nextInt());
        }
    };

    //==========================================================================
    /** Simple block reader with zero padding outside the file (for the Refiner). */
    class PaddedReader
    {
    public:
        explicit PaddedReader (std::unique_ptr<juce::AudioFormatReader> r) : reader (std::move (r)) {}
        bool isValid() const { return reader != nullptr; }
        juce::int64 length() const { return reader != nullptr ? reader->lengthInSamples : 0; }

        void read (juce::int64 start, int n, float* l, float* r)
        {
            std::fill (l, l + n, 0.0f);
            std::fill (r, r + n, 0.0f);
            if (reader == nullptr) return;
            const juce::int64 a = juce::jmax<juce::int64> (0, start), b = juce::jmin (reader->lengthInSamples, start + n);
            if (b <= a) return;
            float* dst[2] = { l + (a - start), r + (a - start) };
            reader->read (dst, 2, a, (int) (b - a));
            if (reader->numChannels == 1)
                std::copy (dst[0], dst[0] + (b - a), dst[1]);
        }

    private:
        std::unique_ptr<juce::AudioFormatReader> reader;
    };

    //==========================================================================
    /** A region on the host's timeline (ARA playback region), in host samples, reading
        'sourceLength' samples from 'sourceStart' of audio source 'source' (at 'sourceRate'). */
    struct TimelineRegion
    {
        juce::int64 timelineStart = 0, length = 0;
        juce::int64 sourceStart = 0, sourceLength = 0;
        double sourceRate = 44100.0;
        int source = 0;
    };

    /** Reads n samples of 'source' from 'start' into dst (2 channels). Returns false on failure. */
    using SourceReadFn = std::function<bool (int source, juce::int64 start, int n, juce::AudioBuffer<float>& dst)>;

    /** Mixes the regions onto one timeline at 'hostRate' (what the track sounds like), starting at
        the earliest region. Returns an empty buffer on failure; 'timelineStart' receives the start. */
    inline juce::AudioBuffer<float> renderTimeline (const std::vector<TimelineRegion>& regions, double hostRate,
                                                    const SourceReadFn& read, juce::int64& timelineStart,
                                                    juce::String& error, const std::function<bool (float)>& progress = nullptr)
    {
        juce::AudioBuffer<float> out;
        if (regions.empty()) { error = u8 ("Ingen regioner på sporet."); return out; }
        juce::int64 a = std::numeric_limits<juce::int64>::max(), b = std::numeric_limits<juce::int64>::min();
        for (auto& r : regions) { a = juce::jmin (a, r.timelineStart); b = juce::jmax (b, r.timelineStart + r.length); }
        if (b - a <= 0 || (double) (b - a) / hostRate > 20.0 * 60.0)
        {
            error = b - a <= 0 ? u8 ("Regionene på sporet er tomme.") : u8 ("Sporet er lengre enn 20 minutter.");
            return out;
        }
        timelineStart = a;
        out.setSize (2, (int) (b - a));
        out.clear();

        constexpr int chunk = 1 << 18;
        for (size_t i = 0; i < regions.size(); ++i)
        {
            const auto& r = regions[i];
            juce::AudioBuffer<float> src (2, (int) juce::jmax<juce::int64> (1, r.sourceLength));
            src.clear();
            juce::AudioBuffer<float> tmp (2, chunk);
            for (juce::int64 p = 0; p < r.sourceLength; p += chunk)
            {
                const int n = (int) juce::jmin<juce::int64> (chunk, r.sourceLength - p);
                if (! read (r.source, r.sourceStart + p, n, tmp))
                {
                    error = u8 ("Kunne ikke lese lyden fra Logic.");
                    return {};
                }
                for (int c = 0; c < 2; ++c)
                    src.copyFrom (c, (int) p, tmp, c, 0, n);
            }
            if (std::abs (r.sourceRate - hostRate) > 0.01)
                src = resample (src, r.sourceRate, hostRate);
            const int n = (int) juce::jmin<juce::int64> (r.length, src.getNumSamples());
            const int at = (int) (r.timelineStart - a);
            for (int c = 0; c < 2; ++c)
                out.addFrom (c, at, src, c, 0, juce::jmin (n, out.getNumSamples() - at));
            if (progress != nullptr && ! progress ((float) (i + 1) / (float) regions.size()))
            {
                error = "cancelled";
                return {};
            }
        }
        return out;
    }

    inline std::unique_ptr<juce::AudioFormatWriter> createWriter (const juce::File& f, double sr, bool flac)
    {
        f.deleteFile();
        auto os = std::make_unique<juce::FileOutputStream> (f);
        if (! os->openedOk())
            return nullptr;
        std::unique_ptr<juce::AudioFormat> fmt;
        if (flac) fmt = std::make_unique<juce::FlacAudioFormat>();
        else      fmt = std::make_unique<juce::WavAudioFormat>();
        std::unique_ptr<juce::AudioFormatWriter> w (fmt->createWriterFor (os.get(), sr, 2, 24, {}, 0));
        if (w != nullptr)
            os.release(); // owned by the writer now
        return w;
    }

    inline std::unique_ptr<juce::AudioFormatReader> openReader (const juce::File& f)
    {
        juce::AudioFormatManager fm;
        fm.registerBasicFormats();
        return std::unique_ptr<juce::AudioFormatReader> (fm.createReaderFor (f));
    }
}
