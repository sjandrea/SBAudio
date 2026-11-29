# Delta tests (STFT exactness, chunking, refinement, analysis, Core ML vs PyTorch, processor
# timeline playback). Built and run by scripts/build.sh.
juce_add_console_app(DeltaTests PRODUCT_NAME "DeltaTests")

target_sources(DeltaTests PRIVATE
    DeltaTests.cpp
    ../Source/PluginProcessor.cpp
    ../Source/PluginEditor.cpp
    ../Source/CoreMLNetwork.mm)

set_source_files_properties(../Source/CoreMLNetwork.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
target_include_directories(DeltaTests PRIVATE ../Source)

target_compile_definitions(DeltaTests PRIVATE
    JucePlugin_Name="Delta"
    JucePlugin_Build_Standalone=0
    JucePlugin_Enable_ARA=0
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_MODAL_LOOPS_PERMITTED=1
    DELTA_MODEL_DIR="${DELTA_MODEL_DIR}")

target_link_libraries(DeltaTests PRIVATE
    sbaudio_common
    juce::juce_audio_utils
    juce::juce_audio_formats
    juce::juce_dsp
    juce::juce_recommended_config_flags
    "-framework CoreML")

if(APPLE)
    set_target_properties(DeltaTests PROPERTIES OSX_ARCHITECTURES "${CMAKE_HOST_SYSTEM_PROCESSOR}")
endif()

add_test(NAME DeltaTests COMMAND DeltaTests)

# ARA end-to-end test: a minimal ARA host loads the built Delta.vst3 (like Logic does with the AU).
juce_add_console_app(DeltaAraTests PRODUCT_NAME "DeltaAraTests")
target_sources(DeltaAraTests PRIVATE DeltaAraTests.cpp)
target_compile_definitions(DeltaAraTests PRIVATE
    JUCE_PLUGINHOST_VST3=1
    JUCE_PLUGINHOST_AU=0
    JUCE_PLUGINHOST_ARA=1
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_MODAL_LOOPS_PERMITTED=1
    DELTA_VST3_PATH="$<TARGET_BUNDLE_DIR:Delta_VST3>")
target_link_libraries(DeltaAraTests PRIVATE
    juce::juce_audio_processors
    juce::juce_audio_formats
    juce::juce_recommended_config_flags)
add_dependencies(DeltaAraTests Delta_VST3)
if(APPLE)
    set_target_properties(DeltaAraTests PROPERTIES OSX_ARCHITECTURES "${CMAKE_HOST_SYSTEM_PROCESSOR}")
endif()
