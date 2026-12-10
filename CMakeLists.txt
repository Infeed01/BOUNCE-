cmake_minimum_required(VERSION 3.22)
project(BOUNCE VERSION 0.12.1)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Windows: runtime C++ statico, così il plugin non richiede il Visual C++ Redistributable
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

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

# Windows: interfaccia con WebView2 (Edge) collegato staticamente, nessuna DLL da installare
set(BOUNCE_WEBVIEW2 FALSE)
if(WIN32)
    set(BOUNCE_WEBVIEW2 TRUE)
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
    VST3_CATEGORIES Fx
    NEEDS_WEBVIEW2 ${BOUNCE_WEBVIEW2})

target_sources(Bounce PRIVATE Source/PluginProcessor.cpp Source/PluginEditor.cpp Source/WebEditor.cpp)

# interfaccia web (HTML, immagini, font) incorporata nel plugin: funziona offline
juce_add_binary_data(BounceUI SOURCES
    ui/index.html ui/knob.webp ui/logo.webp ui/art_heart.webp ui/anim_heart.webp
    ui/Oswald.ttf ui/ShareTechMono.ttf ui/BigShoulders.ttf)

target_compile_definitions(Bounce PUBLIC
    JUCE_WEB_BROWSER=1
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    $<$<BOOL:${WIN32}>:JUCE_USE_WIN_WEBVIEW2_WITH_STATIC_LINKING=1>)

if(MSVC)
    target_compile_options(Bounce PRIVATE /bigobj /utf-8)
endif()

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
    target_compile_definitions(BouncePluginTest PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JucePlugin_Name="BOUNCE" JucePlugin_VersionString="0.12.1" BOUNCE_NO_WEBVIEW=1)
    target_link_libraries(BouncePluginTest PRIVATE juce::juce_audio_processors)
    # il test crea molte istanze del plugin sullo stack (ognuna ~170 KB): su Windows lo stack di default è 1 MB
    if(MSVC)
        target_link_options(BouncePluginTest PRIVATE /STACK:33554432)
    endif()
endif()

# rig per i video promo: suona una scaletta nel plugin vero e salva audio + tick dell'interfaccia
option(BOUNCE_VIDEO_RIG "Build the promo video rig" OFF)
if(BOUNCE_VIDEO_RIG)
    juce_add_console_app(BounceVideoRig PRODUCT_NAME "BounceVideoRig")
    target_sources(BounceVideoRig PRIVATE tools/video_rig.cpp Source/PluginProcessor.cpp Source/PluginEditor.cpp)
    target_compile_definitions(BounceVideoRig PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JucePlugin_Name="BOUNCE" JucePlugin_VersionString="0.12.1" BOUNCE_NO_WEBVIEW=1)
    target_link_libraries(BounceVideoRig PRIVATE juce::juce_audio_processors juce::juce_audio_formats)
endif()
