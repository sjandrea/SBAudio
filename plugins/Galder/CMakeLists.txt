project(Galder VERSION 1.0.0)

juce_add_plugin(Galder
    COMPANY_NAME                "${SBAUDIO_COMPANY}"
    BUNDLE_ID                   "com.sbaudio.galder"
    PLUGIN_MANUFACTURER_CODE    ${SBAUDIO_MANUFACTURER}
    PLUGIN_CODE                 Gldr
    FORMATS                     ${SBAUDIO_FORMATS}
    PRODUCT_NAME                "Galder"
    DESCRIPTION                 "Vocal chain with assistant"
    IS_SYNTH                    FALSE
    NEEDS_MIDI_INPUT            FALSE
    NEEDS_MIDI_OUTPUT           FALSE
    IS_MIDI_EFFECT              FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    AU_MAIN_TYPE                kAudioUnitType_Effect
    AU_SANDBOX_SAFE             TRUE
    VST3_CATEGORIES             Fx Dynamics EQ
    COPY_PLUGIN_AFTER_BUILD     ${SBAUDIO_COPY})

set(GALDER_SOURCES
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/VocalAssistant.cpp
    Source/UiDisplays.cpp
    Source/UiPages.cpp)

target_sources(Galder PRIVATE ${GALDER_SOURCES})
target_link_libraries(Galder PRIVATE juce::juce_dsp)

sbaudio_configure_plugin(Galder)

if(SBAUDIO_TESTS)
    add_subdirectory(tests)
endif()
