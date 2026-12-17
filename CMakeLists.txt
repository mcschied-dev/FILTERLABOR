cmake_minimum_required(VERSION 3.22)

set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Minimum macOS version")
project(Filterlabor VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release)
endif()

option(FILTERLABOR_COPY_PLUGIN "Copy the plugin to the system plugin directory after building" ON)

# JUCE is automatically loaded on first configuring (once, about 1 minute)
set(FILTERLABOR_JUCE_TAG "9.0.7" CACHE STRING "JUCE version tag")
include(FetchContent)
FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG        ${FILTERLABOR_JUCE_TAG}
    GIT_SHALLOW    ON)
FetchContent_MakeAvailable(JUCE)

juce_add_plugin(Filterlabor
    ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/Assets/Icon/Filterlabor.png"
    ICON_SMALL "${CMAKE_CURRENT_SOURCE_DIR}/Assets/Icon/Filterlabor-128.png"
    COMPANY_NAME "Filterlabor"
    BUNDLE_ID "com.filterlabor.synth"
    PRODUCT_NAME "Filterlabor"
    PLUGIN_MANUFACTURER_CODE Flab
    PLUGIN_CODE Fl01
    FORMATS VST3 Standalone
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    VST3_CATEGORIES Instrument Synth
    COPY_PLUGIN_AFTER_BUILD ${FILTERLABOR_COPY_PLUGIN})

target_sources(Filterlabor PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/FoundLibrary.cpp)

target_compile_definitions(Filterlabor PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0)

target_link_libraries(Filterlabor
    PRIVATE
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags)

# FX version with stereo input through the filter, Fat stage, reverb and EQ.
# Separate VST3 ID so hosts can load both versions. No standalone microphone input.
juce_add_plugin(FilterlaborFX
    COMPANY_NAME "Filterlabor"
    BUNDLE_ID "com.filterlabor.fx"
    PRODUCT_NAME "Filterlabor FX"
    PLUGIN_MANUFACTURER_CODE Flab
    PLUGIN_CODE Fl02
    FORMATS VST3
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    VST3_CATEGORIES Fx Filter
    COPY_PLUGIN_AFTER_BUILD ${FILTERLABOR_COPY_PLUGIN})

target_sources(FilterlaborFX PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/FoundLibrary.cpp)

target_compile_definitions(FilterlaborFX PUBLIC
    FILTERLABOR_FX=1
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0)

target_link_libraries(FilterlaborFX
    PRIVATE
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags)

# Test of the filter core without JUCE: cmake --build build --target ladder_test && ./build/ladder_test
add_executable(ladder_test EXCLUDE_FROM_ALL tests/ladder_test.cpp)
add_executable(fattener_test EXCLUDE_FROM_ALL tests/fattener_test.cpp)
add_executable(drone_test EXCLUDE_FROM_ALL tests/drone_test.cpp)
add_executable(preset_test EXCLUDE_FROM_ALL tests/preset_test.cpp)
add_executable(reverb_test EXCLUDE_FROM_ALL tests/reverb_test.cpp)
add_executable(found_test EXCLUDE_FROM_ALL tests/found_test.cpp)
add_executable(eq_test EXCLUDE_FROM_ALL tests/eq_test.cpp)
add_executable(air_test EXCLUDE_FROM_ALL tests/air_test.cpp)
add_executable(midifugue_test EXCLUDE_FROM_ALL tests/midifugue_test.cpp)

# Comparison with foreign models (tests/reference) and the precisely solved model equation:
#   cmake --build build --target compare_test && ./build/compare_test
add_executable(compare_test EXCLUDE_FROM_ALL tests/compare_test.cpp)

# Exercise the processor with stuck notes, voice stealing, output protection, reverb, state and presets.
#   cmake --build build --target processor_test && ./build/processor_test_artefacts/Release/processor_test
juce_add_console_app(processor_test PRODUCT_NAME "processor_test")
set_target_properties(processor_test PROPERTIES EXCLUDE_FROM_ALL TRUE)
target_sources(processor_test PRIVATE
    tests/processor_test.cpp
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/FoundLibrary.cpp)
target_include_directories(processor_test PRIVATE Source)
target_compile_definitions(processor_test PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(processor_test PRIVATE juce::juce_audio_utils juce::juce_dsp juce::juce_recommended_config_flags)

# Render a tab to PNG and simulate mouse input without a display. See tools/preview.sh.
#   cmake --build build --target ui_preview && ./build/ui_preview_artefacts/Release/ui_preview bild.png
juce_add_console_app(ui_preview PRODUCT_NAME "ui_preview")
set_target_properties(ui_preview PROPERTIES EXCLUDE_FROM_ALL TRUE)
target_sources(ui_preview PRIVATE
    tests/ui_preview.cpp
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/FoundLibrary.cpp)
target_include_directories(ui_preview PRIVATE Source)
target_compile_definitions(ui_preview PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(ui_preview PRIVATE juce::juce_audio_utils juce::juce_dsp juce::juce_recommended_config_flags)

# Render a drone preset for analysis with tools/analyse.py.
#   cmake --build build --target render_drone && ./build/render_drone 15 30 10 aus.wav
add_executable(render_drone EXCLUDE_FROM_ALL tools/render_drone.cpp)
target_include_directories(render_drone PRIVATE Source)

# Measure each drone control (about three minutes).
#   cmake --build build --target regler && ./build/regler
add_executable(regler EXCLUDE_FROM_ALL tools/regler.cpp)
target_include_directories(regler PRIVATE Source)

# All tests at once: cmake --build build --target tests && ctest --test-dir build --output-on-failure
enable_testing()
set_source_files_properties(Source/UiLanguage.cpp PROPERTIES
    COMPILE_DEFINITIONS "FILTERLABOR_UI_PREVIEW=$<STREQUAL:$<TARGET_PROPERTY:NAME>,ui_preview>")
add_test(NAME language_test COMMAND ui_preview)
set_tests_properties(language_test PROPERTIES ENVIRONMENT "FL_LANGUAGE_TEST=1")
add_custom_target(tests DEPENDS ladder_test fattener_test drone_test preset_test reverb_test found_test eq_test air_test midifugue_test compare_test processor_test ui_preview)
foreach(name ladder_test fattener_test drone_test preset_test reverb_test found_test eq_test air_test midifugue_test compare_test processor_test)
    add_test(NAME ${name} COMMAND ${name})
endforeach()

# Order corresponds to the six ambient-out presets 190 to 195.
juce_add_binary_data(AmbientImages NAMESPACE AmbientData HEADER_NAME AmbientData.h SOURCES
    Assets/Ambient/polarnacht.png Assets/Ambient/kueste.png Assets/Ambient/licht.png
    Assets/Ambient/funkstille.png Assets/Ambient/tiefe.png Assets/Ambient/eisstation.png
    Assets/Ambient/regenposten.png
    Assets/Ambient/salzmeer.png
    Assets/Ambient/nachtzug.png
    Assets/Ambient/basalt.png
    Assets/Ambient/algenlabor.png
    Assets/Ambient/sternwarte.png
    Assets/Ambient/moorlicht.png
    Assets/Ambient/staubarchiv.png
    Assets/Ambient/schmelzwasser.png
    Assets/Ambient/signalraum.png
    Assets/Ambient/wolkenhafen.png
    Assets/Ambient/tropenstation.png
    Assets/Ambient/blauestunde.png
    Assets/Ambient/unterstrom.png
    Assets/Ambient/antennenfeld.png
    Assets/Ambient/wintergarten.png
    Assets/Ambient/betonkanal.png
    Assets/Ambient/ascheregen.png
    Assets/Ambient/nachtschicht.png
    Assets/Ambient/morgennebel.png)
foreach(target Filterlabor FilterlaborFX processor_test ui_preview)
    target_sources(${target} PRIVATE Source/AmbientView.cpp Source/UiLanguage.cpp)
    target_link_libraries(${target} PRIVATE AmbientImages)
endforeach()
