cmake_minimum_required(VERSION 3.22)
project(FormShift VERSION 0.3.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
option(FORMSHIFT_BUILD_PLUGIN "Build JUCE VST3" ON)
option(FORMSHIFT_BUILD_TESTS "Build standalone DSP tests" ON)
set(JUCE_SOURCE_DIR "" CACHE PATH "Optional existing JUCE checkout")

if(FORMSHIFT_BUILD_TESTS)
    enable_testing()
    add_executable(FormShiftDSPTests Tests/dsp_tests.cpp)
    add_test(NAME FormShiftDSPTests COMMAND FormShiftDSPTests)
endif()

if(FORMSHIFT_BUILD_PLUGIN)
    if(JUCE_SOURCE_DIR)
        add_subdirectory("${JUCE_SOURCE_DIR}" "${CMAKE_BINARY_DIR}/juce")
    else()
        include(FetchContent)
        FetchContent_Declare(JUCE
            GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
            GIT_TAG 8.0.8
            GIT_SHALLOW TRUE)
        FetchContent_MakeAvailable(JUCE)
    endif()
    juce_add_plugin(FormShift
        COMPANY_NAME "Shift Field Audio"
        BUNDLE_ID "audio.shiftfield.formshift"
        PLUGIN_MANUFACTURER_CODE SfFa
        PLUGIN_CODE Fs01
        FORMATS VST3
        PRODUCT_NAME "FormShift"
        IS_SYNTH FALSE
        NEEDS_MIDI_INPUT FALSE
        NEEDS_MIDI_OUTPUT FALSE
        IS_MIDI_EFFECT FALSE
        VST3_CATEGORIES Fx
        COPY_PLUGIN_AFTER_BUILD FALSE)
    target_sources(FormShift PRIVATE
        Source/PluginProcessor.cpp Source/PluginProcessor.h
        Source/PluginEditor.cpp Source/PluginEditor.h
        Source/DSP/PitchFormant.h)
    target_compile_definitions(FormShift PUBLIC
        JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
    target_link_libraries(FormShift PRIVATE
        juce::juce_audio_utils
        PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
endif()
