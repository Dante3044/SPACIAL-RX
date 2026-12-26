cmake_minimum_required(VERSION 3.22)

# Runtime estático en Windows: el usuario no necesita instalar el redistribuible de Visual C++.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

project(SpacialRX VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(FetchContent)
FetchContent_Declare(
    JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG        9.0.7
    GIT_SHALLOW    TRUE)
FetchContent_MakeAvailable(JUCE)

juce_add_plugin(SpacialRX
    PRODUCT_NAME                "SPACIAL RX"
    COMPANY_NAME                "AUDIO RX LABS"
    BUNDLE_ID                   com.audiorxlabs.spacialrx
    PLUGIN_MANUFACTURER_CODE    Arxl
    PLUGIN_CODE                 Sprx
    FORMATS                     VST3
    VST3_CATEGORIES             Fx Spatial
    IS_SYNTH                    FALSE
    NEEDS_MIDI_INPUT            FALSE
    NEEDS_MIDI_OUTPUT           FALSE
    COPY_PLUGIN_AFTER_BUILD     FALSE)

target_sources(SpacialRX PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp)

target_compile_definitions(SpacialRX PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)

# Solo para compilar en Linux sin estas cabeceras; no afecta a Windows.
if(UNIX AND NOT APPLE)
    target_compile_definitions(SpacialRX PUBLIC
        JUCE_USE_XRANDR=0
        JUCE_USE_XINERAMA=0
        JUCE_USE_XCURSOR=0
        JUCE_USE_XINPUT=0)
endif()

target_link_libraries(SpacialRX
    PRIVATE
        juce::juce_audio_processors
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)
