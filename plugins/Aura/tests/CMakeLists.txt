# Aura tests: reverb quality (colouration, smoothness, decay accuracy, onset, level) and robustness.
# Built and run by scripts/build.sh; any failed check fails the build.
juce_add_console_app(AuraTests PRODUCT_NAME "AuraTests")

target_sources(AuraTests PRIVATE AuraTests.cpp)

target_compile_definitions(AuraTests PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0)

target_link_libraries(AuraTests PRIVATE
    juce::juce_audio_basics
    juce::juce_recommended_config_flags)

target_include_directories(AuraTests PRIVATE ${CMAKE_SOURCE_DIR}/shared/sbaudio_common)

# Tests only run on this machine: build for the host architecture only (faster).
if(APPLE)
    set_target_properties(AuraTests PROPERTIES OSX_ARCHITECTURES "${CMAKE_HOST_SYSTEM_PROCESSOR}")
endif()

add_test(NAME AuraTests COMMAND AuraTests)
