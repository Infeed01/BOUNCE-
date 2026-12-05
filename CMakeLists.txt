cmake_minimum_required(VERSION 3.22)
project(BOUNCE VERSION 0.7.0)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(DEFINED JUCE_SOURCE_DIR_LOCAL)
    add_subdirectory(${JUCE_SOURCE_DIR_LOCAL} JUCE)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 8.0.10
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(JUCE)
endif()

set(BOUNCE_FORMATS VST3)
if(APPLE)
    list(APPEND BOUNCE_FORMATS AU)
endif()

juce_add_plugin(Bounce
    COMPANY_NAME "INFEED"
    BUNDLE_ID com.infeed.bounce
    PLUGIN_MANUFACTURER_CODE Infd
    PLUGIN_CODE IfBc
    FORMATS ${BOUNCE_FORMATS}
    PRODUCT_NAME "BOUNCE"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    AU_MAIN_TYPE kAudioUnitType_Effect
    VST3_CATEGORIES Fx)

target_sources(Bounce PRIVATE Source/PluginProcessor.cpp Source/PluginEditor.cpp Source/WebEditor.cpp)

# interfaccia web (HTML, immagini, font) incorporata nel plugin: funziona offline
juce_add_binary_data(BounceUI SOURCES
    ui/index.html ui/knob.webp ui/logo.webp
    ui/art1_panel.webp ui/art2_panel.webp ui/art3_panel.webp ui/art4_panel.webp ui/art5_panel.webp ui/art6_panel.webp
    ui/Oswald.ttf ui/ShareTechMono.ttf ui/BigShoulders.ttf)

target_compile_definitions(Bounce PUBLIC
    JUCE_WEB_BROWSER=1
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0)

target_link_libraries(Bounce
    PRIVATE
        BounceUI
        juce::juce_audio_processors
        juce::juce_gui_extra
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# test offline del plugin intero (parametri, sync, stato) senza DAW
option(BOUNCE_TESTS "Build offline plugin test" OFF)
if(BOUNCE_TESTS)
    juce_add_console_app(BouncePluginTest PRODUCT_NAME "BouncePluginTest")
    target_sources(BouncePluginTest PRIVATE tests/plugin_test.cpp Source/PluginProcessor.cpp Source/PluginEditor.cpp)
    target_compile_definitions(BouncePluginTest PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JucePlugin_Name="BOUNCE" JucePlugin_VersionString="0.7.0" BOUNCE_NO_WEBVIEW=1)
    target_link_libraries(BouncePluginTest PRIVATE juce::juce_audio_processors)
endif()
