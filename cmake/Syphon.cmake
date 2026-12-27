# Only the standalone app and our local integration fixture link the Syphon
# runtime. A DAW may already provide these Objective-C classes.
option(FILTERLABOR_SYPHON "Enable the local Syphon video output" ON)
set_source_files_properties(Source/SyphonPort.mm tests/syphon_client.mm PROPERTIES
    LANGUAGE CXX COMPILE_OPTIONS "-xobjective-c++;-fobjc-arc")
foreach(target Filterlabor_Standalone master_rack_test Filterlabor_VST3)
    target_sources(${target} PRIVATE Source/SyphonPort.mm)
endforeach()
if(NOT FILTERLABOR_SYPHON)
    return()
endif()

enable_language(OBJC)
FetchContent_Declare(syphoncore
    URL https://codeload.github.com/Syphon/Syphon-Framework/tar.gz/f13dd7e56f01ab324f136d8832c2eb8e3d049880
    URL_HASH SHA256=5e9d4153068634ba95318796d4b7a769fa637c12127c7b7fe7ac6b7e5c2a4545)
FetchContent_MakeAvailable(syphoncore)
# Use the official server subclass API for already rendered BGRA pixels.
# No OpenGL or offline Metal shader compiler required.
set(syphon_sources SyphonCFMessageReceiver.m SyphonCFMessageSender.m
    SyphonClientBase.m SyphonClientConnectionManager.m SyphonDispatch.c
    SyphonMessageQueue.m SyphonMessageReceiver.m SyphonMessageSender.m SyphonMessaging.m
    SyphonMetalClient.m SyphonPrivate.m SyphonServerBase.m SyphonServerConnectionManager.m
    SyphonServerDirectory.m)
list(TRANSFORM syphon_sources PREPEND "${syphoncore_SOURCE_DIR}/")
file(GLOB syphon_headers "${syphoncore_SOURCE_DIR}/*.h")
file(COPY ${syphon_headers} DESTINATION "${CMAKE_CURRENT_BINARY_DIR}/syphon-headers/Syphon")
add_library(FilterlaborSyphon STATIC ${syphon_sources})
target_include_directories(FilterlaborSyphon PUBLIC "${CMAKE_CURRENT_BINARY_DIR}/syphon-headers")
target_compile_options(FilterlaborSyphon PRIVATE
    "$<$<COMPILE_LANGUAGE:OBJC>:-fobjc-arc;-include;${syphoncore_SOURCE_DIR}/Syphon_Prefix.pch>"
    -Wno-deprecated-declarations)
target_link_libraries(FilterlaborSyphon PUBLIC "-framework Cocoa" "-framework IOSurface" "-framework Metal" "-framework CoreVideo")
foreach(target Filterlabor_Standalone master_rack_test)
    target_compile_definitions(${target} PRIVATE FILTERLABOR_SYPHON=1)
    target_link_libraries(${target} PRIVATE FilterlaborSyphon)
endforeach()
add_custom_command(TARGET Filterlabor_Standalone POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${syphoncore_SOURCE_DIR}/License.txt"
            "$<TARGET_BUNDLE_DIR:Filterlabor_Standalone>/Contents/Resources/Syphon-License.txt" VERBATIM)
add_executable(syphon_client_test EXCLUDE_FROM_ALL tests/syphon_client.mm)
target_link_libraries(syphon_client_test PRIVATE FilterlaborSyphon)
