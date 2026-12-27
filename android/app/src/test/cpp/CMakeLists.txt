# libkaia.so for the host (Linux x86_64), loaded by the JVM tests (Robolectric + Roborazzi): the same
# engine, processor and JNI bridge as the app, with Oboe and AMidi swapped for test stubs.
cmake_minimum_required(VERSION 3.22)
project(KaiaHostTest LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

set(KAIA_ROOT ${CMAKE_CURRENT_SOURCE_DIR}/../../../../..)
set(APP_CPP ${KAIA_ROOT}/android/app/src/main/cpp)
set(KAIA_JUCE_DIR "" CACHE PATH "JUCE 9.0.4 checkout (patched with cmake/PatchJuce.cmake)")
if(NOT KAIA_JUCE_DIR)
    message(FATAL_ERROR "Set KAIA_JUCE_DIR")
endif()
find_package(JNI REQUIRED)

set(MODULES juce_core juce_events juce_data_structures juce_audio_basics juce_audio_formats juce_audio_processors_headless)
foreach(module ${MODULES})
    list(APPEND DEFS JUCE_MODULE_AVAILABLE_${module}=1)
    file(GLOB s ${KAIA_JUCE_DIR}/modules/${module}/${module}*.cpp ${KAIA_JUCE_DIR}/modules/${module}/${module}*.c)
    list(APPEND JUCE_SOURCES ${s})
endforeach()
list(APPEND DEFS JUCE_GLOBAL_MODULE_SETTINGS_INCLUDED=1 JUCE_STANDALONE_APPLICATION=0 JUCE_MODAL_LOOPS_PERMITTED=1
     JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_USE_FLAC=1 JUCE_USE_OGGVORBIS=1 JUCE_USE_MP3AUDIOFORMAT=1
     JUCE_PLUGINHOST_VST3=0 JUCE_PLUGINHOST_LV2=0 JUCE_PLUGINHOST_LADSPA=0 JUCE_PLUGINHOST_ARA=0
     JUCE_DISPLAY_SPLASH_SCREEN=0 JUCE_REPORT_APP_USAGE=0 JUCE_STRICT_REFCOUNTEDPOINTER=1
     KAIA_HEADLESS=1 KAIA_HOST_TEST=1 NDEBUG=1)

set(KAIA_SOURCES
    Model/Kit.cpp Model/TriggerMap.cpp Model/Loop.cpp Model/Keys.cpp Model/LoopTemplates.cpp Model/UserFiles.cpp
    Formats/ZipReader.cpp Formats/SampleSource.cpp Formats/SndDecoder.cpp Formats/XpmParser.cpp
    Formats/PgmParser.cpp Formats/KitLoader.cpp Formats/Library.cpp Formats/XpnEditor.cpp Formats/ProgramName.cpp
    Engine/SincTable.cpp Engine/KitRuntime.cpp Engine/SamplerEngine.cpp PluginProcessor.cpp)
list(TRANSFORM KAIA_SOURCES PREPEND ${KAIA_ROOT}/Source/)

add_library(kaia SHARED ${JUCE_SOURCES} ${KAIA_SOURCES} ${APP_CPP}/KaiaJni.cpp ${APP_CPP}/JsonBridge.cpp)
target_include_directories(kaia PRIVATE ${KAIA_JUCE_DIR}/modules ${KAIA_ROOT}/Source ${APP_CPP} ${JNI_INCLUDE_DIRS})
target_compile_definitions(kaia PRIVATE ${DEFS})
target_compile_options(kaia PRIVATE -O1 -w)
target_link_libraries(kaia PRIVATE pthread dl rt atomic)
