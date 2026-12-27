cmake_minimum_required(VERSION 3.22)

set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Minimum macOS version")
project(Filterlabor VERSION 1.4.0 LANGUAGES C CXX)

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
    Source/Broadcast.cpp
    Source/SyphonOutput.cpp
    Source/Conductor.cpp
    Source/InstrumentMixer.cpp
    Source/MidiSequencer.cpp
    Source/SequencerView.cpp
    Source/LiveStudio.cpp
    Source/LiveStudioView.cpp
    Source/LiveControl.cpp
    Source/MasterRack.cpp
    Source/MasterRackView.cpp
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/FoundLibrary.cpp
    Source/PadSource.cpp)

target_compile_definitions(Filterlabor PUBLIC
    JUCE_PLUGINHOST_VST3=1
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
    Source/FoundLibrary.cpp
    Source/PadSource.cpp)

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
add_executable(spectral_test EXCLUDE_FROM_ALL tests/spectral_test.cpp)
add_executable(evolution_test EXCLUDE_FROM_ALL tests/evolution_test.cpp)
add_executable(mutation_test EXCLUDE_FROM_ALL tests/mutation_test.cpp)
add_executable(padplayer_test EXCLUDE_FROM_ALL tests/padplayer_test.cpp)
add_executable(pad_test EXCLUDE_FROM_ALL tests/pad_test.cpp)
add_executable(particle_audio_test EXCLUDE_FROM_ALL tests/particle_audio_test.cpp)
# The conductor of the veil: when the net takes another figure, lets go, stands still. No JUCE, no graphics card.
add_executable(veil_test EXCLUDE_FROM_ALL tests/veil_test.cpp)
add_executable(ferro_test EXCLUDE_FROM_ALL tests/ferro_test.cpp)

# Comparison with foreign models (tests/reference) and the precisely solved model equation:
#   cmake --build build --target compare_test && ./build/compare_test
add_executable(compare_test EXCLUDE_FROM_ALL tests/compare_test.cpp)

# Filter vocabulary, pole mixer and linear four pole cascade:
#   cmake --build build --target filtermodels_test && ./build/filtermodels_test
add_executable(filtermodels_test EXCLUDE_FROM_ALL tests/filtermodels_test.cpp)

# OTA cascade and state variable filter against their formulas and Runge-Kutta references:
#   cmake --build build --target ota_test && ./build/ota_test   (svf_test the same, about 2 minutes)
add_executable(ota_test EXCLUDE_FROM_ALL tests/ota_test.cpp)
target_include_directories(ota_test PRIVATE Source)   # the test includes "OtaCascade.h" without a path
add_executable(svf_test EXCLUDE_FROM_ALL tests/svf_test.cpp)

# Filter slot (every cell of the matrix, fades between cells):
#   cmake --build build --target slot_test && ./build/slot_test
add_executable(slot_test EXCLUDE_FROM_ALL tests/slot_test.cpp)
add_executable(diode_test EXCLUDE_FROM_ALL tests/diode_test.cpp)
target_include_directories(diode_test PRIVATE Source)
add_executable(lpg_test EXCLUDE_FROM_ALL tests/lpg_test.cpp)
add_executable(phase_test EXCLUDE_FROM_ALL tests/phase_test.cpp)
target_include_directories(lpg_test PRIVATE Source)
target_include_directories(phase_test PRIVATE Source)

# Exercise the processor with stuck notes, voice stealing, output protection, reverb, state and presets.
#   cmake --build build --target processor_test && ./build/processor_test_artefacts/Release/processor_test
juce_add_console_app(processor_test PRODUCT_NAME "processor_test")
set_target_properties(processor_test PROPERTIES EXCLUDE_FROM_ALL TRUE)
target_sources(processor_test PRIVATE
    tests/processor_test.cpp
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/FoundLibrary.cpp
    Source/PadSource.cpp)
target_include_directories(processor_test PRIVATE Source)
target_compile_definitions(processor_test PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(processor_test PRIVATE juce::juce_audio_utils juce::juce_dsp juce::juce_recommended_config_flags)

# Check and render own drone presets (a preset pack) with the real processor, see tools/pack_bauen.py.
#   cmake --build build --target pack_test && ./build/pack_test_artefacts/Release/pack_test presets/wandel-pack
juce_add_console_app(pack_test PRODUCT_NAME "pack_test")
set_target_properties(pack_test PROPERTIES EXCLUDE_FROM_ALL TRUE)
target_sources(pack_test PRIVATE
    tests/pack_test.cpp
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/FoundLibrary.cpp
    Source/PadSource.cpp)
target_include_directories(pack_test PRIVATE Source)
target_compile_definitions(pack_test PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(pack_test PRIVATE juce::juce_audio_utils juce::juce_dsp juce::juce_recommended_config_flags)

# Render a tab to PNG and simulate mouse input without a display. See tools/preview.sh.
#   cmake --build build --target ui_preview && ./build/ui_preview_artefacts/Release/ui_preview bild.png
juce_add_console_app(ui_preview PRODUCT_NAME "ui_preview")
set_target_properties(ui_preview PROPERTIES EXCLUDE_FROM_ALL TRUE)
target_sources(ui_preview PRIVATE
    tests/ui_preview.cpp
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/FoundLibrary.cpp
    Source/PadSource.cpp)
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

# Render the sound surface of a recording (raw float stereo at 48 kHz on standard input) as a WAV file.
#   cmake --build build --target flaeche && ffmpeg -v error -i in.ogg -f f32le -ac 2 -ar 48000 - | ./build/flaeche aus.wav 0.7 8 25 38 45 50
add_executable(flaeche EXCLUDE_FROM_ALL tools/flaeche.cpp)
target_include_directories(flaeche PRIVATE Source)

# The particle picture of the Ambient view. Metal is spoken in Objective-C++: the one file is compiled by the C++
# compiler as Objective-C++ with reference counting switched on, and the shaders are built from source when the view first opens.
set_source_files_properties(Source/ParticleField.mm PROPERTIES LANGUAGE CXX COMPILE_OPTIONS "-xobjective-c++;-fobjc-arc")
# One picture as PNG without a window and without JUCE, with the time the graphics card needs:
#   cmake --build build --target partikel_bild && ./build/partikel_bild bild.png ferro 0.7 0.6 0.5 0.4 0.2
add_executable(partikel_bild EXCLUDE_FROM_ALL tools/partikel_bild.mm Source/ParticleField.mm)
set_source_files_properties(tools/partikel_bild.mm PROPERTIES LANGUAGE CXX COMPILE_OPTIONS "-xobjective-c++;-fobjc-arc")
target_link_libraries(partikel_bild PRIVATE "-framework Metal" "-framework Foundation" "-framework CoreGraphics" "-framework ImageIO")
# The veil for a piece of sound, picture by picture as raw frames for ffmpeg, with what the graphics card needs:
#   cmake --build build --target netz_film && ./build/netz_film klang.raw 1024 576 30 90 1 | ffmpeg -f rawvideo -pix_fmt bgra -s 1024x576 -r 30 -i - film.mp4
add_executable(netz_film EXCLUDE_FROM_ALL tools/netz_film.mm Source/ParticleField.mm)
set_source_files_properties(tools/netz_film.mm PROPERTIES LANGUAGE CXX COMPILE_OPTIONS "-xobjective-c++;-fobjc-arc")
target_link_libraries(netz_film PRIVATE "-framework Metal" "-framework Foundation" "-framework CoreGraphics")
# What the veil decides for a piece of sound, as a table and without a graphics card:
#   cmake --build build --target netz_verlauf && ./build/netz_verlauf klang.raw 600 30 1 5
add_executable(netz_verlauf EXCLUDE_FROM_ALL tools/netz_verlauf.cpp)

# All tests at once: cmake --build build --target tests && ctest --test-dir build --output-on-failure
enable_testing()

# Use the actual standalone shared code, including JUCE's VST3 host. External
# plug-ins are only opened by the optional, explicitly requested smoke test.
add_executable(master_rack_test EXCLUDE_FROM_ALL tests/master_rack_test.cpp)
target_include_directories(master_rack_test PRIVATE Source "$<TARGET_PROPERTY:Filterlabor,INCLUDE_DIRECTORIES>")
target_link_libraries(master_rack_test PRIVATE Filterlabor)
add_test(NAME master_rack_test COMMAND master_rack_test)

# Keep FFmpeg outside the plug-in binaries. Headless workers consume only
# stereo samples and artwork through an inherited socket, including in tests.
find_package(PkgConfig QUIET)
if(PkgConfig_FOUND)
    pkg_check_modules(FL_ENCODER QUIET IMPORTED_TARGET libavformat>=60 libavcodec>=60 libavutil libswscale libswresample)
endif()
if(FL_ENCODER_FOUND)
    foreach(encoder FilterlaborEncoder encoder_loopback_test)
        add_executable(${encoder} Source/Encoder.cpp Source/ParticleField.mm)
        target_link_libraries(${encoder} PRIVATE PkgConfig::FL_ENCODER "-framework Metal" "-framework Foundation")
    endforeach()
    set_target_properties(encoder_loopback_test PROPERTIES EXCLUDE_FROM_ALL TRUE)
    target_compile_definitions(encoder_loopback_test PRIVATE FILTERLABOR_LOOPBACK_TEST=1)
    add_dependencies(master_rack_test FilterlaborEncoder)
    add_dependencies(Filterlabor_Standalone FilterlaborEncoder)
    set_property(TARGET Filterlabor_Standalone APPEND PROPERTY LINK_DEPENDS "$<TARGET_FILE:FilterlaborEncoder>")
    add_custom_command(TARGET Filterlabor_Standalone POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_BUNDLE_DIR:Filterlabor_Standalone>/Contents/Helpers"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:FilterlaborEncoder>"
                "$<TARGET_BUNDLE_DIR:Filterlabor_Standalone>/Contents/Helpers/FilterlaborEncoder"
        VERBATIM)
else()
    message(STATUS "FFmpeg development libraries missing. Local audio enabled, broadcast unavailable.")
endif()

set_source_files_properties(Source/UiLanguage.cpp PROPERTIES
    COMPILE_DEFINITIONS "FILTERLABOR_UI_PREVIEW=$<STREQUAL:$<TARGET_PROPERTY:NAME>,ui_preview>")
add_test(NAME layer_editor_test COMMAND ui_preview ${CMAKE_BINARY_DIR}/layer_editor.png 1240 drone)
set_tests_properties(layer_editor_test PROPERTIES ENVIRONMENT "FL_LAYER_MODE=1;FL_MOUSE=1")
add_test(NAME filter_matrix_test COMMAND ui_preview ${CMAKE_BINARY_DIR}/filter_matrix.png 1240 drone)
set_tests_properties(filter_matrix_test PROPERTIES ENVIRONMENT "FL_MATRIX=1;FL_MOUSE=1")
add_test(NAME preset_manager_test COMMAND ui_preview)
set_tests_properties(preset_manager_test PROPERTIES ENVIRONMENT "FL_MANAGER_TEST=1")
add_test(NAME wander_test COMMAND processor_test)
set_tests_properties(wander_test PROPERTIES ENVIRONMENT "FL_WANDER_TEST=1")
add_test(NAME ambient_start_test COMMAND ui_preview)
set_tests_properties(ambient_start_test PROPERTIES ENVIRONMENT "FL_AMBIENT_DEFAULT=1")
add_test(NAME language_test COMMAND ui_preview)
set_tests_properties(language_test PROPERTIES ENVIRONMENT "FL_LANGUAGE_TEST=1")
add_test(NAME theme_test COMMAND ui_preview)
set_tests_properties(theme_test PROPERTIES ENVIRONMENT "FL_THEME_TEST=1")
add_test(NAME weather_test COMMAND ui_preview)
set_tests_properties(weather_test PROPERTIES ENVIRONMENT "FL_WEATHER_TEST=1")
add_test(NAME particle_test COMMAND ui_preview)
set_tests_properties(particle_test PROPERTIES ENVIRONMENT "FL_PARTICLE_TEST=1" SKIP_RETURN_CODE 77)
add_custom_target(tests DEPENDS master_rack_test ladder_test fattener_test drone_test preset_test reverb_test found_test eq_test air_test midifugue_test spectral_test evolution_test mutation_test padplayer_test pad_test particle_audio_test veil_test ferro_test compare_test filtermodels_test ota_test svf_test slot_test diode_test lpg_test phase_test processor_test pack_test ui_preview)
foreach(name ladder_test fattener_test drone_test preset_test reverb_test found_test eq_test air_test midifugue_test spectral_test evolution_test mutation_test padplayer_test pad_test particle_audio_test veil_test ferro_test compare_test filtermodels_test ota_test svf_test slot_test diode_test lpg_test phase_test processor_test)
    add_test(NAME ${name} COMMAND ${name})
endforeach()
# Keep wall-clock budgets independent of concurrent renders and sample loaders.
set_tests_properties(slot_test phase_test drone_test weather_test found_test processor_test particle_test particle_audio_test ferro_test PROPERTIES RUN_SERIAL TRUE)
# The preset pack, full windows (20 s preroll, 30 s measured, level against six factory presets, about 20 s)
add_test(NAME pack_test COMMAND pack_test ${CMAKE_SOURCE_DIR}/presets/wandel-pack)
# The installer of the pack in throw-away home folders (never the real one, a few seconds)
add_test(NAME pack_installer_test COMMAND /bin/bash ${CMAKE_SOURCE_DIR}/tests/pack_installer_test.sh ${CMAKE_SOURCE_DIR}/presets/wandel-pack)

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
foreach(target Filterlabor FilterlaborFX processor_test pack_test ui_preview)
    target_sources(${target} PRIVATE Source/AmbientView.cpp Source/UiLanguage.cpp Source/LayerMaterials.cpp Source/ParticleField.mm)
    target_link_libraries(${target} PRIVATE AmbientImages "-framework Metal")
endforeach()

include(cmake/Syphon.cmake)
