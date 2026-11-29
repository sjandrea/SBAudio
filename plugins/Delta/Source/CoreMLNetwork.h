#pragma once

#include "RoformerDsp.h"
#include <juce_core/juce_core.h>
#include <memory>

namespace delta
{
    /** Where the bundled model lives: <bundle>/Contents/Resources/Delta6s.mlpackage. */
    juce::File findBundledModel();

    /** Loads (and on first use compiles + caches) the Core ML model.
        Returns nullptr and sets 'error' (Norwegian, user-facing) on failure.
        'status' is called with progress text while loading. */
    std::unique_ptr<StemNetwork> loadCoreMLNetwork (const juce::File& mlpackage, juce::String& error,
                                                    const std::function<void (const juce::String&)>& status = nullptr);

    /** <bundle>/Contents/Resources/DeltaRoformer.mlpackage (BS-RoFormer SW), if bundled. */
    juce::File findBundledMaskModel();

    /** Loads the BS-RoFormer mask network (macOS 15+). nullptr + 'error' if unavailable. */
    std::unique_ptr<MaskNetwork> loadCoreMLMaskNetwork (const juce::File& mlpackage, juce::String& error,
                                                        const std::function<void (const juce::String&)>& status = nullptr);
}
