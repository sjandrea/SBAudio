# Galder tests (DSP accuracy + processor robustness + assistant). Built and run by scripts/build.sh.
juce_add_console_app(GalderTests PRODUCT_NAME "GalderTests")

target_sources(GalderTests PRIVATE
    GalderTests.cpp
    ../Source/PluginProcessor.cpp
    ../Source/PluginEditor.cpp
    ../Source/VocalAssistant.cpp
    ../Source/UiDisplays.cpp
    ../Source/UiPages.cpp)

target_include_directories(GalderTests PRIVATE ../Source)

target_compile_definitions(GalderTests PRIVATE
    JucePlugin_Name="Galder"
    JucePlugin_Build_Standalone=0
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_MODAL_LOOPS_PERMITTED=1)

target_link_libraries(GalderTests PRIVATE
    sbaudio_common
    juce::juce_audio_utils
    juce::juce_dsp
    juce::juce_recommended_config_flags)

if(APPLE)
    set_target_properties(GalderTests PROPERTIES OSX_ARCHITECTURES "${CMAKE_HOST_SYSTEM_PROCESSOR}")
endif()

add_test(NAME GalderTests COMMAND GalderTests)
