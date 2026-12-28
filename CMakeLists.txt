cmake_minimum_required(VERSION 3.22)
project(ephouraDropX VERSION 1.0.0)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(APPLE)
    set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "Build Universal Binary" FORCE)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Minimum macOS version" FORCE)
    set(DROPX_FORMATS AU VST3 Standalone)
else()
    set(DROPX_FORMATS VST3 Standalone)
endif()

include(FetchContent)
FetchContent_Declare(
    JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG master
    GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(JUCE)

juce_add_plugin(DropX
    COMPANY_NAME "ephoura"
    COMPANY_WEBSITE "https://ephoura.com"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    PLUGIN_MANUFACTURER_CODE Ephr
    PLUGIN_CODE Drpx
    FORMATS ${DROPX_FORMATS}
    PRODUCT_NAME "ephoura DROP X"
)

juce_add_binary_data(DropXWebUI
    NAMESPACE DropXAssets
    SOURCES
        WebUI/index.html
)

target_sources(DropX PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginProcessor.h
    Source/PluginEditor.cpp
    Source/PluginEditor.h
    Source/DSP/TransitionEngine.h
)

target_compile_definitions(DropX PUBLIC
    JUCE_WEB_BROWSER=1
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
    JUCE_STRICT_REFCOUNTEDPOINTER=1
)

if(WIN32 AND DEFINED WEBVIEW2_DIR)
    target_compile_definitions(DropX PUBLIC
        JUCE_USE_WIN_WEBVIEW2_WITH_STATIC_LINKING=1
    )
    target_include_directories(DropX PRIVATE
        "${WEBVIEW2_DIR}/build/native/include"
    )
    target_link_libraries(DropX PRIVATE
        "${WEBVIEW2_DIR}/build/native/x64/WebView2LoaderStatic.lib"
    )
endif()

target_link_libraries(DropX PRIVATE
    DropXWebUI
    juce::juce_audio_utils
    juce::juce_dsp
    juce::juce_gui_extra
    PUBLIC
    juce::juce_recommended_config_flags
    juce::juce_recommended_lto_flags
    juce::juce_recommended_warning_flags
)
