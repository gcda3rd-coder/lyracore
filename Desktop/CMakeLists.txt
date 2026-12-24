# SPDX-License-Identifier: AGPL-3.0-or-later
# Desktop edition: VST3, AU (macOS), Standalone. JUCE 9 under its AGPLv3 licence option.
#
#   cmake -S . -B build -DLYRICORE_BUILD_DESKTOP=ON                       (downloads JUCE 9.0.7)
#   cmake -S . -B build -DLYRICORE_BUILD_DESKTOP=ON -DLYRICORE_JUCE_DIR=/path/to/JUCE   (use a local copy)

if(LYRICORE_JUCE_DIR)
    add_subdirectory(${LYRICORE_JUCE_DIR} ${CMAKE_BINARY_DIR}/JUCE EXCLUDE_FROM_ALL)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 9.0.7 GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(JUCE)
endif()

# iPad (CMAKE_SYSTEM_NAME iOS): the Standalone app with the AUv3 inside it, for GarageBand, AUM, Cubasis, Logic for iPad
if(CMAKE_SYSTEM_NAME STREQUAL "iOS")
    set(LYRICORE_FORMATS AUv3 Standalone)
    set(LYRICORE_IOS ON)
else()
    set(LYRICORE_FORMATS VST3 Standalone)
    if(APPLE)
        list(APPEND LYRICORE_FORMATS AU)
    endif()
endif()

juce_add_plugin(Lyricore
    COMPANY_NAME "Lyricore"
    COMPANY_WEBSITE "https://github.com/gcda3rd-coder/lyricore-vocal-suite"
    PLUGIN_MANUFACTURER_CODE Lyrc
    PLUGIN_CODE Lyr1
    PRODUCT_NAME "Lyricore"
    BUNDLE_ID "org.lyricore.vocalsuite"
    VERSION 0.10.1
    FORMATS ${LYRICORE_FORMATS}
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    VST3_CATEGORIES Fx Dynamics Pitch Shift
    AU_MAIN_TYPE kAudioUnitType_MusicEffect
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "Lyricore processes your voice from the microphone."
    IPHONE_SCREEN_ORIENTATIONS UIInterfaceOrientationLandscapeLeft UIInterfaceOrientationLandscapeRight
    IPAD_SCREEN_ORIENTATIONS UIInterfaceOrientationLandscapeLeft UIInterfaceOrientationLandscapeRight
    TARGETED_DEVICE_FAMILY "1,2"
    REQUIRES_FULL_SCREEN FALSE
    BACKGROUND_AUDIO_ENABLED TRUE)

set(LYRICORE_DESKTOP_SOURCES
    ${CMAKE_CURRENT_SOURCE_DIR}/Source/LyricoreParameter.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Source/PluginProcessor.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Source/PluginEditor.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Source/ui/Controls.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Source/ui/MorphWheel.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Source/ui/Meters.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/Source/ui/Visuals.cpp)

target_sources(Lyricore PRIVATE ${LYRICORE_DESKTOP_SOURCES})
target_compile_definitions(Lyricore PUBLIC
    JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
    JUCE_VST3_EMULATE_MIDI_CC_WITH_PARAMETERS=0)   # MIDI notes only (MIDI guide); no 2000+ hidden CC parameters
target_link_libraries(Lyricore PRIVATE lyricore_dsp
    juce::juce_audio_utils juce::juce_audio_processors juce::juce_gui_basics
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags juce::juce_recommended_warning_flags)

if(LYRICORE_IOS)
    return()   # the console test apps below are desktop only; the iPad build is tested through the desktop builds
endif()

# Plugin tests: the processor and editor in a console app (no host needed; the editor test needs a display,
# e.g. xvfb-run on Linux CI).
juce_add_console_app(lyricore_plugin_tests PRODUCT_NAME "lyricore_plugin_tests")
target_sources(lyricore_plugin_tests PRIVATE ${LYRICORE_DESKTOP_SOURCES} ${CMAKE_CURRENT_SOURCE_DIR}/Tests/PluginTests.cpp)
target_include_directories(lyricore_plugin_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/Source)
target_compile_definitions(lyricore_plugin_tests PRIVATE
    JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1)
target_link_libraries(lyricore_plugin_tests PRIVATE lyricore_dsp
    juce::juce_audio_utils juce::juce_audio_processors juce::juce_gui_basics
    juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)

# Host check: loads the built VST3 through JUCE's VST3 hosting, the way a DAW does.
juce_add_console_app(lyricore_host_check PRODUCT_NAME "lyricore_host_check")
target_sources(lyricore_host_check PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/Tests/HostCheck.cpp)
target_compile_definitions(lyricore_host_check PRIVATE
    JUCE_PLUGINHOST_VST3=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1)
target_link_libraries(lyricore_host_check PRIVATE juce::juce_audio_processors juce::juce_gui_basics
    juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
