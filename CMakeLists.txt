cmake_minimum_required(VERSION 3.22)

set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Minimum macOS version")
project(Filterlabor VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release)
endif()

option(FILTERLABOR_COPY_PLUGIN "Plugin nach dem Build in den Plug-In-Ordner des Systems kopieren" ON)

# JUCE wird beim ersten Konfigurieren automatisch geladen (einmalig, ca. 1 Minute)
set(FILTERLABOR_JUCE_TAG "9.0.7" CACHE STRING "JUCE version tag")
include(FetchContent)
FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG        ${FILTERLABOR_JUCE_TAG}
    GIT_SHALLOW    ON)
FetchContent_MakeAvailable(JUCE)

juce_add_plugin(Filterlabor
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

# Effekt-Fassung aus demselben Code: Stereo-Eingang, fremdes Audio laeuft durch Filter, Fett-Stufe, Hall und EQ.
# Eigener Plugin-Code, damit der Host beide nebeneinander fuehrt. Nur VST3 (eine Standalone-App haette das Mikrofon am Eingang).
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

# Test des Filterkerns ohne JUCE:  cmake --build build --target ladder_test && ./build/ladder_test
add_executable(ladder_test EXCLUDE_FROM_ALL tests/ladder_test.cpp)
add_executable(fattener_test EXCLUDE_FROM_ALL tests/fattener_test.cpp)
add_executable(drone_test EXCLUDE_FROM_ALL tests/drone_test.cpp)
add_executable(preset_test EXCLUDE_FROM_ALL tests/preset_test.cpp)
add_executable(reverb_test EXCLUDE_FROM_ALL tests/reverb_test.cpp)
add_executable(found_test EXCLUDE_FROM_ALL tests/found_test.cpp)
add_executable(eq_test EXCLUDE_FROM_ALL tests/eq_test.cpp)
add_executable(air_test EXCLUDE_FROM_ALL tests/air_test.cpp)
add_executable(midifugue_test EXCLUDE_FROM_ALL tests/midifugue_test.cpp)

# Vergleich mit fremden Modellen (tests/reference) und der genau geloesten Modellgleichung:
#   cmake --build build --target compare_test && ./build/compare_test
add_executable(compare_test EXCLUDE_FROM_ALL tests/compare_test.cpp)

# Test mit dem echten Processor (haengende Noten, Stimmenklau, Schutz am Ausgang, Hall, Zustand, Presets):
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

# Vorschau der Oberflaeche ohne Bildschirm (rendert einen Tab in ein PNG, stellt die Maus nach), am einfachsten ueber tools/preview.sh:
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

# Rendert ein Drone-Preset als WAV zum Vermessen (tools/analyse.py):
#   cmake --build build --target render_drone && ./build/render_drone 15 30 10 aus.wav
add_executable(render_drone EXCLUDE_FROM_ALL tools/render_drone.cpp)
target_include_directories(render_drone PRIVATE Source)

# Misst je Regler des Drones, was er bewirkt (rund 3 min):
#   cmake --build build --target regler && ./build/regler
add_executable(regler EXCLUDE_FROM_ALL tools/regler.cpp)
target_include_directories(regler PRIVATE Source)

# Alle Tests auf einmal:  cmake --build build --target tests && ctest --test-dir build --output-on-failure
enable_testing()
add_custom_target(tests DEPENDS ladder_test fattener_test drone_test preset_test reverb_test found_test eq_test air_test midifugue_test compare_test processor_test)
foreach(name ladder_test fattener_test drone_test preset_test reverb_test found_test eq_test air_test midifugue_test compare_test processor_test)
    add_test(NAME ${name} COMMAND ${name})
endforeach()

# Reihenfolge entspricht den sechs Ambient-Out-Presets 190 bis 195.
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
    target_sources(${target} PRIVATE Source/AmbientView.cpp)
    target_link_libraries(${target} PRIVATE AmbientImages)
endforeach()
