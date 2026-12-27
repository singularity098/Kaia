# Kaia for Android: the desktop's engine, loaders and processor (built headless: no JUCE GUI modules)
# in libkaia.so, driven by the Kotlin/Compose app through JNI. Audio goes out through Oboe.
cmake_minimum_required(VERSION 3.22)
project(KaiaAndroid LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(KAIA_ROOT ${CMAKE_CURRENT_SOURCE_DIR}/../../../../..)
set(KAIA_JUCE_DIR "" CACHE PATH "Path to a JUCE 9.0.4 checkout (downloaded automatically when empty)")

# ---------------------------------------------------------------------------
# JUCE: the same version and patches as the desktop build. Only the module sources are compiled
# (JUCE's CMake API doesn't support Android).
# ---------------------------------------------------------------------------
if(KAIA_JUCE_DIR)
    set(juce_SOURCE_DIR ${KAIA_JUCE_DIR})
    execute_process(COMMAND ${CMAKE_COMMAND} -DJUCE_SOURCE_DIR=${KAIA_JUCE_DIR} -DCHECK_ONLY=ON
                            -P ${KAIA_ROOT}/cmake/PatchJuce.cmake)
else()
    include(FetchContent)
    # One download shared by every ABI and build type
    set(FETCHCONTENT_BASE_DIR ${KAIA_ROOT}/android/.cxx-deps CACHE PATH "" FORCE)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG        9.0.4
        GIT_SHALLOW    TRUE)
    FetchContent_GetProperties(JUCE)
    if(NOT juce_POPULATED)
        FetchContent_Populate(JUCE)
    endif()
    execute_process(COMMAND ${CMAKE_COMMAND} -DJUCE_SOURCE_DIR=${juce_SOURCE_DIR}
                            -P ${KAIA_ROOT}/cmake/PatchJuce.cmake
                    RESULT_VARIABLE kaiaPatchResult)
    if(NOT kaiaPatchResult EQUAL 0)
        message(FATAL_ERROR "cmake/PatchJuce.cmake failed on ${juce_SOURCE_DIR}")
    endif()
endif()

set(KAIA_JUCE_MODULES juce_core juce_events juce_data_structures juce_audio_basics
                      juce_audio_formats juce_audio_processors_headless)

set(KAIA_JUCE_DEFS
    JUCE_ANDROID=1
    JUCE_GLOBAL_MODULE_SETTINGS_INCLUDED=1
    JUCE_STANDALONE_APPLICATION=0
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_USE_FLAC=1
    JUCE_USE_OGGVORBIS=1
    JUCE_USE_MP3AUDIOFORMAT=1
    JUCE_DISPLAY_SPLASH_SCREEN=0
    JUCE_REPORT_APP_USAGE=0
    JUCE_STRICT_REFCOUNTEDPOINTER=1
    JUCE_PLUGINHOST_VST3=0
    JUCE_PLUGINHOST_LV2=0
    JUCE_PLUGINHOST_LADSPA=0
    JUCE_PLUGINHOST_ARA=0
    KAIA_HEADLESS=1
    $<$<CONFIG:Debug>:DEBUG=1 _DEBUG=1>
    $<$<NOT:$<CONFIG:Debug>>:NDEBUG=1>)
foreach(module ${KAIA_JUCE_MODULES})
    list(APPEND KAIA_JUCE_DEFS JUCE_MODULE_AVAILABLE_${module}=1)
    file(GLOB moduleSources ${juce_SOURCE_DIR}/modules/${module}/${module}*.cpp ${juce_SOURCE_DIR}/modules/${module}/${module}*.c)
    list(APPEND KAIA_JUCE_SOURCES ${moduleSources})
endforeach()

# juce_core on Android uses the NDK's cpufeatures
set(CPU_FEATURES_DIR ${ANDROID_NDK}/sources/android/cpufeatures)
add_library(kaia_juce STATIC ${KAIA_JUCE_SOURCES} ${CPU_FEATURES_DIR}/cpu-features.c)
target_include_directories(kaia_juce PUBLIC ${juce_SOURCE_DIR}/modules ${CPU_FEATURES_DIR})
target_compile_definitions(kaia_juce PUBLIC ${KAIA_JUCE_DEFS})
target_compile_options(kaia_juce PRIVATE -w)     # third-party code
target_link_libraries(kaia_juce PUBLIC android log atomic)

# ---------------------------------------------------------------------------
# Kaia
# ---------------------------------------------------------------------------
set(KAIA_CORE_SOURCES
    Model/Kit.cpp Model/TriggerMap.cpp Model/Loop.cpp Model/Keys.cpp Model/LoopTemplates.cpp Model/UserFiles.cpp
    Formats/ZipReader.cpp Formats/SampleSource.cpp Formats/SndDecoder.cpp Formats/XpmParser.cpp
    Formats/PgmParser.cpp Formats/KitLoader.cpp Formats/Library.cpp Formats/XpnEditor.cpp Formats/ProgramName.cpp
    Engine/SincTable.cpp Engine/KitRuntime.cpp Engine/SamplerEngine.cpp
    PluginProcessor.cpp)
list(TRANSFORM KAIA_CORE_SOURCES PREPEND ${KAIA_ROOT}/Source/)

# Let the compiler vectorise the interpolation dot products, as on the desktop
set_source_files_properties(${KAIA_ROOT}/Source/Engine/SamplerEngine.cpp PROPERTIES
    COMPILE_OPTIONS "-O3;-fassociative-math;-fno-signed-zeros;-fno-trapping-math")

find_package(oboe REQUIRED CONFIG)

add_library(kaia SHARED ${KAIA_CORE_SOURCES} AudioHost.cpp KaiaJni.cpp JsonBridge.cpp MidiOut.cpp
    MicRecorder.cpp TapAnalysis.cpp)
target_include_directories(kaia PRIVATE ${KAIA_ROOT}/Source)
target_compile_options(kaia PRIVATE $<$<NOT:$<CONFIG:Debug>>:-O2> -ffunction-sections -fdata-sections)
target_link_options(kaia PRIVATE -Wl,--gc-sections -Wl,-z,max-page-size=16384
                    $<$<NOT:$<CONFIG:Debug>>:-Wl,--strip-all>)
target_link_libraries(kaia PRIVATE kaia_juce oboe::oboe amidi)
