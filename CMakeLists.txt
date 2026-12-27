cmake_minimum_required(VERSION 3.22)

# Vanno impostati prima di project(): da lì CMake configura il compilatore.
set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "Binario universale")
set(CMAKE_OSX_DEPLOYMENT_TARGET "10.13" CACHE STRING "macOS minimo")

project(ClipMeter VERSION 0.6.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(FetchContent)
FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG        9.0.7
    GIT_SHALLOW    ON)
FetchContent_MakeAvailable(JUCE)

# Motore di misura: C++ puro, senza JUCE né interfaccia.
add_library(ClipMeterEngine STATIC engine/ClipDetector.cpp engine/LoudnessMeter.cpp engine/StereoMeter.cpp
    engine/SpectrumAnalyser.cpp)
target_include_directories(ClipMeterEngine PUBLIC engine)
set_target_properties(ClipMeterEngine PROPERTIES POSITION_INDEPENDENT_CODE ON)

# ATTENZIONE: PLUGIN_MANUFACTURER_CODE e PLUGIN_CODE identificano il plugin
# nei progetti Logic. Se cambiano, i progetti salvati non lo ritrovano più.
# Il workflow li legge dall'Info.plist, quindi sono definiti solo qui.
juce_add_plugin(ClipMeter
    FORMATS                     AU
    PRODUCT_NAME                "ClipMeter"
    PLUGIN_NAME                 "Clip Meter"
    DESCRIPTION                 "Metering passante: l'audio non viene modificato"
    COMPANY_NAME                "steff2001"
    BUNDLE_ID                   com.steff2001.clipmeter
    PLUGIN_MANUFACTURER_CODE    Stef
    PLUGIN_CODE                 Clmt
    AU_MAIN_TYPE                kAudioUnitType_Effect
    IS_SYNTH                    FALSE
    NEEDS_MIDI_INPUT            FALSE
    NEEDS_MIDI_OUTPUT           FALSE
    COPY_PLUGIN_AFTER_BUILD     FALSE)

target_sources(ClipMeter PRIVATE
    src/ClipPage.cpp
    src/FileAnalyser.cpp
    src/LoudnessPage.cpp
    src/PluginEditor.cpp
    src/PluginProcessor.cpp
    src/Reference.cpp
    src/ScopeFeed.cpp
    src/ScopeViews.cpp
    src/SpectrumPage.cpp
    src/SpectrumRunner.cpp
    src/StereoPage.cpp)

target_compile_definitions(ClipMeter PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0)

target_link_libraries(ClipMeter
    PRIVATE
        ClipMeterEngine
        juce::juce_audio_utils
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# Test: usa lo stesso codice compilato del plugin, senza ricompilare JUCE.
enable_testing()
add_executable(ClipMeterTests tests/PluginTests.cpp)
target_include_directories(ClipMeterTests PRIVATE
    src $<TARGET_PROPERTY:ClipMeter,INCLUDE_DIRECTORIES>)
target_compile_definitions(ClipMeterTests PRIVATE
    $<TARGET_PROPERTY:ClipMeter,COMPILE_DEFINITIONS>)
target_compile_definitions(ClipMeterTests PRIVATE TEST_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/data")
target_link_libraries(ClipMeterTests PRIVATE ClipMeter)
add_test(NAME plugin COMMAND ClipMeterTests)

add_executable(DetectorTests tests/DetectorTests.cpp)
target_link_libraries(DetectorTests PRIVATE ClipMeterEngine)
add_test(NAME detector COMMAND DetectorTests)

find_package(Threads REQUIRED)
add_executable(LoudnessTests tests/LoudnessTests.cpp)
target_link_libraries(LoudnessTests PRIVATE ClipMeterEngine Threads::Threads)
add_test(NAME loudness COMMAND LoudnessTests)

add_executable(StereoTests tests/StereoTests.cpp)
target_link_libraries(StereoTests PRIVATE ClipMeterEngine)
add_test(NAME stereo COMMAND StereoTests)

add_executable(SpectrumTests tests/SpectrumTests.cpp)
target_link_libraries(SpectrumTests PRIVATE ClipMeterEngine)
add_test(NAME spectrum COMMAND SpectrumTests)
