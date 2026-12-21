cmake_minimum_required (VERSION 3.22)
project (FMWavetableStudio VERSION 1.0.0)

set (CMAKE_CXX_STANDARD 17)
set (CMAKE_CXX_STANDARD_REQUIRED ON)
set (CMAKE_OSX_DEPLOYMENT_TARGET "10.13" CACHE STRING "")

# JUCE: use a local checkout if present (JUCE_DIR or ./JUCE), otherwise fetch it
if (DEFINED JUCE_DIR)
    add_subdirectory (${JUCE_DIR} JUCE)
elseif (EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/JUCE/CMakeLists.txt)
    add_subdirectory (JUCE)
else()
    include (FetchContent)
    FetchContent_Declare (JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 8.0.15 GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable (JUCE)
endif()

option (FMWS_COPY_AFTER_BUILD "Install the VST3 into the system plug-in folder after building" OFF)

juce_add_plugin (FMWavetableStudio
    PRODUCT_NAME "FM Wavetable Studio"
    COMPANY_NAME "Soundkiller"
    BUNDLE_ID "com.soundkiller.fmwavetablestudio"
    PLUGIN_MANUFACTURER_CODE Sndk
    PLUGIN_CODE Fmws
    FORMATS VST3 Standalone
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    VST3_CATEGORIES Instrument Synth
    COPY_PLUGIN_AFTER_BUILD ${FMWS_COPY_AFTER_BUILD})

juce_add_binary_data (FMWSAssets SOURCES
    assets/fonts/BarlowSemiCondensed.ttf
    assets/fonts/BarlowSemiCondensedBold.ttf
    assets/fonts/BarlowSemiCondensedLight.ttf
    assets/fonts/BarlowSemiCondensedMedium.ttf
    assets/fonts/Nunito-Regular.ttf)
set_target_properties (FMWSAssets PROPERTIES POSITION_INDEPENDENT_CODE ON)

target_sources (FMWavetableStudio PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp)

target_include_directories (FMWavetableStudio PRIVATE Source)

target_compile_definitions (FMWavetableStudio PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)

target_link_libraries (FMWavetableStudio
    PRIVATE FMWSAssets juce::juce_audio_utils juce::juce_dsp
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)

# ---- DSP tests (no GUI) ----
option (FMWS_BUILD_TESTS "Build the engine tests" ON)
if (FMWS_BUILD_TESTS)
    juce_add_console_app (FMWSTests PRODUCT_NAME "FMWSTests")
    target_sources (FMWSTests PRIVATE tests/EngineTests.cpp)
    target_include_directories (FMWSTests PRIVATE Source)
    target_compile_definitions (FMWSTests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    target_link_libraries (FMWSTests PRIVATE juce::juce_core juce::juce_dsp juce::juce_data_structures juce::juce_audio_basics
        PUBLIC juce::juce_recommended_config_flags)
endif()

option (FMWS_BUILD_SNAPSHOT "Dev tool: render the editor to PNG" OFF)
if (FMWS_BUILD_SNAPSHOT)
    juce_add_gui_app (FMWSSnapshot PRODUCT_NAME "FMWSSnapshot")
    target_sources (FMWSSnapshot PRIVATE tools/Snapshot.cpp Source/PluginProcessor.cpp Source/PluginEditor.cpp)
    target_include_directories (FMWSSnapshot PRIVATE Source)
    target_compile_definitions (FMWSSnapshot PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JucePlugin_Name="FM Wavetable Studio" JucePlugin_VersionString="1.0.0" JUCE_MODAL_LOOPS_PERMITTED=1)
    target_link_libraries (FMWSSnapshot PRIVATE FMWSAssets juce::juce_audio_utils juce::juce_dsp PUBLIC juce::juce_recommended_config_flags)
endif()
