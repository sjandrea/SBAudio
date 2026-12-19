# Nordlys tests (MIDI map + Fantom wizard). Built and run by scripts/build.sh.
juce_add_console_app(NordlysTests PRODUCT_NAME "NordlysTests")

target_sources(NordlysTests PRIVATE
    NordlysTests.cpp
    ../Source/PluginProcessor.cpp
    ../Source/PluginEditor.cpp)

target_include_directories(NordlysTests PRIVATE ../Source)

target_compile_definitions(NordlysTests PRIVATE
    JucePlugin_Name="Nordlys"
    JucePlugin_Build_Standalone=0
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_MODAL_LOOPS_PERMITTED=1)

target_link_libraries(NordlysTests PRIVATE
    sbaudio_common
    juce::juce_audio_utils
    juce::juce_dsp
    juce::juce_recommended_config_flags)

# Tests only run on this machine: build for the host architecture only (faster).
if(APPLE)
    set_target_properties(NordlysTests PROPERTIES OSX_ARCHITECTURES "${CMAKE_HOST_SYSTEM_PROCESSOR}")
endif()

add_test(NAME NordlysTests COMMAND NordlysTests)
