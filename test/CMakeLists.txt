project(SV2Test)

enable_testing()

cpmaddpackage(
  NAME
    GOOGLETEST
  GITHUB_REPOSITORY
    google/googletest
  VERSION
    1.16.0
  SOURCE_DIR
    ${LIB_DIR}/googletest
  OPTIONS
    "INSTALL_GTEST OFF"
    "gtest_force_shared_crt ON"
)

# Unit tests for SV2's non-UI logic. Compiles the plugin's own sources
# directly (not the plugin wrapper), so no DAW or audio device is needed.
add_executable(SV2Test
  source/TestProcessor.h
  source/VoiceGroupTest.cpp
  source/JsonSerializerTest.cpp
  source/SharedMemoryBridgeTest.cpp
  source/SampleFifoTest.cpp
  source/MaskingDetectorTest.cpp
  source/AnalysisWindowTest.cpp
  source/SpeakerLayoutTest.cpp
  ${CMAKE_SOURCE_DIR}/surround_visualizer/source/Parameters.cpp
)

target_include_directories(SV2Test
  PRIVATE
    ${CMAKE_SOURCE_DIR}/surround_visualizer
    ${CMAKE_SOURCE_DIR}/surround_visualizer/include
)

target_compile_definitions(SV2Test
  PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_STANDALONE_APPLICATION=1
    SV2_PLUGIN_NAME="SV2"
)

target_link_libraries(SV2Test
  PRIVATE
    juce::juce_audio_processors
    juce::juce_audio_utils
    juce::juce_dsp
    juce::juce_graphics
    juce::juce_gui_basics
    juce::juce_core
    GTest::gtest_main
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags
)

include(GoogleTest)
gtest_discover_tests(SV2Test DISCOVERY_TIMEOUT 60 DISCOVERY_MODE PRE_TEST)
