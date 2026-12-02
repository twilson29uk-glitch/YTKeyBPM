cmake_minimum_required(VERSION 3.22)
project(YTKeyBPM VERSION 0.1.0)

set(CMAKE_CXX_STANDARD 17)

include(FetchContent)
FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 8.0.4)
FetchContent_MakeAvailable(JUCE)

juce_add_plugin(YTKeyBPM
    COMPANY_NAME "YTKeyBPM"
    PLUGIN_MANUFACTURER_CODE Ytkb
    PLUGIN_CODE Ytk1
    FORMATS VST3
    PRODUCT_NAME "YT Key BPM"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    VST3_CATEGORIES Fx Tools
    COPY_PLUGIN_AFTER_BUILD FALSE)

target_sources(YTKeyBPM PRIVATE
    Source/Plugin.cpp
    Source/Analyzer.cpp)

target_compile_definitions(YTKeyBPM PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_USE_MP3AUDIOFORMAT=1)

target_link_libraries(YTKeyBPM
    PRIVATE
        juce::juce_audio_utils
        juce::juce_audio_formats
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_warning_flags)
