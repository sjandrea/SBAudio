#pragma once

#include "PluginProcessor.h"

namespace delta
{
    /** Mixer presets (Moises-style practice mixes). Unlisted parameters return to their default. */
    inline std::vector<sbaudio::FactoryPreset> factoryPresets()
    {
        auto m = [] (int s) { return std::pair<juce::String, float> { ParamIDs::mute (s), 1.0f }; };
        auto so = [] (int s) { return std::pair<juce::String, float> { ParamIDs::solo (s), 1.0f }; };
        auto lv = [] (int s, float db) { return std::pair<juce::String, float> { ParamIDs::level (s), db }; };

        return {
            { u8 ("Alle stemmer"),              {} },
            { u8 ("Karaoke (uten vokal)"),      { m (vocals), m (backing) } },
            { u8 ("Karaoke med kor"),           { m (vocals) } },
            { u8 ("A cappella"),                { so (vocals), so (backing) } },
            { u8 ("Vokal fremme"),              { lv (vocals, 4.0f), lv (drums, -3.0f), lv (bass, -3.0f), lv (guitar, -4.0f), lv (piano, -4.0f), lv (other, -4.0f) } },
            { u8 ("Uten trommer"),              { m (drums) } },
            { u8 ("Bare trommer"),              { so (drums) } },
            { u8 ("Bare rytmeseksjon"),         { so (drums), so (bass) } },
            { u8 ("Øv på bass (uten bass)"),    { m (bass) } },
            { u8 ("Øv på gitar (uten gitar)"),  { m (guitar) } },
            { u8 ("Øv på piano (uten piano)"),  { m (piano) } },
            { u8 ("Øv på trommer (trommer lavt)"), { lv (drums, -14.0f) } },
            { u8 ("Instrumental uten trommer"), { m (vocals), m (backing), m (drums) } },
        };
    }
}
