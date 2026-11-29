# Renske tests (DSP quality + processor robustness). Built and run by scripts/build.sh.
juce_add_console_app(RenskeTests PRODUCT_NAME "RenskeTests")

target_sources(RenskeTests PRIVATE
    RenskeTests.cpp
    ../Source/PluginProcessor.cpp
    ../Source/PluginEditor.cpp)

target_include_directories(RenskeTests PRIVATE ../Source)

target_compile_definitions(RenskeTests PRIVATE
    JucePlugin_Name="Renske"
    JucePlugin_Build_Standalone=0
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_MODAL_LOOPS_PERMITTED=1
    RENSKE_DEBUG_TAP=1)

target_link_libraries(RenskeTests PRIVATE
    sbaudio_common
    juce::juce_audio_utils
    juce::juce_dsp
    juce::juce_recommended_config_flags)

# Tests only run on this machine: build for the host architecture only (faster).
if(APPLE)
    set_target_properties(RenskeTests PROPERTIES OSX_ARCHITECTURES "${CMAKE_HOST_SYSTEM_PROCESSOR}")
endif()

add_test(NAME RenskeTests COMMAND RenskeTests)
