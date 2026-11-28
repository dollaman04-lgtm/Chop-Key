cmake_minimum_required(VERSION 3.22)
project(ChopKey VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(APPLE)
    # Universal binary so it runs on Apple Silicon and Intel Macs
    set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "" FORCE)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "" FORCE)
endif()

option(CHOPKEY_BUILD_TESTS "Build the offline test runner" OFF)
option(CHOPKEY_HEADLESS_LINUX "Disable optional Linux system libs (CI / containers)" OFF)

# Use a local JUCE folder if present, otherwise download it.
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/JUCE/CMakeLists.txt")
    add_subdirectory(JUCE)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 8.0.4
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(JUCE)
endif()

# Rubber Band (time-stretch / key shift). Local folder if present, otherwise download.
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/rubberband/single/RubberBandSingle.cpp")
    set(RUBBERBAND_DIR "${CMAKE_CURRENT_SOURCE_DIR}/rubberband")
else()
    include(FetchContent)
    FetchContent_Declare(rubberband
        GIT_REPOSITORY https://github.com/breakfastquay/rubberband.git
        GIT_TAG v4.0.0
        GIT_SHALLOW TRUE)
    FetchContent_GetProperties(rubberband)
    if(NOT rubberband_POPULATED)
        FetchContent_Populate(rubberband)
    endif()
    set(RUBBERBAND_DIR "${rubberband_SOURCE_DIR}")
endif()
add_library(rubberband_single STATIC "${RUBBERBAND_DIR}/single/RubberBandSingle.cpp")
target_include_directories(rubberband_single PUBLIC "${RUBBERBAND_DIR}")
set_target_properties(rubberband_single PROPERTIES POSITION_INDEPENDENT_CODE ON CXX_STANDARD 17)
if(APPLE)
    target_link_libraries(rubberband_single PUBLIC "-framework Accelerate")
endif()

if(APPLE)
    set(CHOPKEY_FORMATS AU VST3 Standalone)
else()
    set(CHOPKEY_FORMATS VST3 Standalone)
endif()

juce_add_plugin(ChopKey
    COMPANY_NAME "JR Audio"
    PLUGIN_MANUFACTURER_CODE Jrau
    PLUGIN_CODE Chk1
    PRODUCT_NAME "ChopKey"
    BUNDLE_ID com.jraudio.chopkey
    FORMATS ${CHOPKEY_FORMATS}
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "ChopKey records audio from your input so you can sample and chop it."
    VST3_CATEGORIES Instrument Sampler
    AU_MAIN_TYPE kAudioUnitType_MusicDevice
    COPY_PLUGIN_AFTER_BUILD ${APPLE})

set(CHOPKEY_SOURCES
    Source/Chopper.cpp
    Source/TimeStretch.cpp
    Source/StemSeparator.cpp
    Source/SampleAnalysis.cpp
    Source/PadGrids.cpp
    Source/SamplerEngine.cpp
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/WaveformView.cpp)

set(CHOPKEY_DEFS
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0)

if(CHOPKEY_HEADLESS_LINUX)
    list(APPEND CHOPKEY_DEFS JUCE_ALSA=0 JUCE_JACK=0 JUCE_USE_XRANDR=0 JUCE_USE_XINERAMA=0 JUCE_USE_XCURSOR=0)
endif()

set(CHOPKEY_MODULES
    rubberband_single
    juce::juce_audio_utils
    juce::juce_audio_formats
    juce::juce_dsp)

target_sources(ChopKey PRIVATE ${CHOPKEY_SOURCES})
target_compile_definitions(ChopKey PUBLIC ${CHOPKEY_DEFS})
target_link_libraries(ChopKey
    PRIVATE ${CHOPKEY_MODULES}
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags juce::juce_recommended_warning_flags)

if(CHOPKEY_BUILD_TESTS)
    juce_add_console_app(ChopKeyTests PRODUCT_NAME "ChopKeyTests")
    target_sources(ChopKeyTests PRIVATE Tests/RenderTest.cpp ${CHOPKEY_SOURCES})
    target_include_directories(ChopKeyTests PRIVATE Source)
    target_compile_definitions(ChopKeyTests PRIVATE ${CHOPKEY_DEFS} CHOPKEY_TESTS=1)
    target_link_libraries(ChopKeyTests PRIVATE ${CHOPKEY_MODULES}
        PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
endif()

# CLAP (Bitwig, Reaper, FL Studio...) via clap-juce-extensions
option(CHOPKEY_CLAP "Also build a CLAP plugin" ON)
if(CHOPKEY_CLAP)
    include(FetchContent)
    FetchContent_Declare(clap_juce_extensions
        GIT_REPOSITORY https://github.com/free-audio/clap-juce-extensions.git
        GIT_TAG main
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(clap_juce_extensions)
    clap_juce_extensions_plugin(TARGET ChopKey
        CLAP_ID "com.jraudio.chopkey"
        CLAP_FEATURES instrument sampler stereo)
endif()
