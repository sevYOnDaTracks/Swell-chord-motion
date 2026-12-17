cmake_minimum_required(VERSION 3.22)

# Mac: build universal binaries (Apple Silicon + Intel). Must be set before project().
set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "")
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "")

project(SwellChordMotion VERSION 1.7.0)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Windows: link the C++ runtime statically so the plugin never depends on the
# Visual C++ Redistributable installed on the user's machine
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

include(FetchContent)
FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 8.0.4
    GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(JUCE)
# Monocypher (BSD-2 / CC0) : vérification Ed25519 des fichiers de licence.
# Pas de CMakeLists chez Monocypher : SOURCE_SUBDIR inexistant = télécharger seulement, la cible est déclarée ici.
FetchContent_Declare(monocypher GIT_REPOSITORY https://github.com/LoupVaillant/Monocypher.git GIT_TAG 4.0.3 GIT_SHALLOW TRUE SOURCE_SUBDIR none)
FetchContent_MakeAvailable(monocypher)
add_library(monocypher STATIC "${monocypher_SOURCE_DIR}/src/monocypher.c" "${monocypher_SOURCE_DIR}/src/optional/monocypher-ed25519.c")
target_include_directories(monocypher PUBLIC "${monocypher_SOURCE_DIR}/src" "${monocypher_SOURCE_DIR}/src/optional")
set_target_properties(monocypher PROPERTIES POSITION_INDEPENDENT_CODE ON)

set(SWELL_FORMATS Standalone VST3)
option(SWELL_COPY_AFTER_BUILD "Install built plug-ins in the user plug-in folders" ${APPLE})
if(APPLE)
    list(APPEND SWELL_FORMATS AU)
endif()

juce_add_plugin(SwellChordMotion
    ICON_BIG Resources/chord_motion_icon.png
    COMPANY_NAME "Swell-audio"
    BUNDLE_ID com.swell.chordmotion
    PLUGIN_MANUFACTURER_CODE Swel
    PLUGIN_CODE Chmo
    FORMATS ${SWELL_FORMATS}
    PRODUCT_NAME "Swell Chord Motion"
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT TRUE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD ${SWELL_COPY_AFTER_BUILD}
    # CAPTURE records the audio input in the Standalone (macOS asks the user once)
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "Swell Chord Motion records the audio input only when you press REC in CAPTURE, to turn it into MIDI notes."
    VST3_CATEGORIES Instrument Generator
    AU_MAIN_TYPE kAudioUnitType_MusicDevice)

# CAPTURE: Spotify's Basic Pitch model (Apache-2.0, ThirdParty/basic-pitch) and its licence, shown in the app
juce_add_binary_data(SwellChordMotionData SOURCES
    Resources/chord_motion_icon.png
    ThirdParty/basic-pitch/nmp.onnx
    ThirdParty/basic-pitch/LICENSE)

target_sources(SwellChordMotion PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp Source/Licence/SwellLicence.cpp
    Source/CapturePanel.cpp
    Source/Capture/OnnxLite.cpp
    Source/Capture/BasicPitch.cpp
    Source/Capture/CaptureEngine.cpp)

if(MSVC)
    target_compile_options(SwellChordMotion PRIVATE /utf-8)
endif()

target_compile_definitions(SwellChordMotion PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_USE_MP3AUDIOFORMAT=1
    JUCE_VST3_CAN_REPLACE_VST2=0)

target_link_libraries(SwellChordMotion
    PRIVATE monocypher juce::juce_cryptography
        SwellChordMotionData
        juce::juce_audio_utils
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

option(SWELL_BUILD_TESTS "Build chord palette and MIDI regression tests" OFF)
if(SWELL_BUILD_TESTS)
    enable_testing()
    add_executable(SwellChordParity Tests/ChordParity.cpp)
    target_link_libraries(SwellChordParity PRIVATE SwellChordMotion)
    target_include_directories(SwellChordParity PRIVATE Source
        $<TARGET_PROPERTY:SwellChordMotion,INCLUDE_DIRECTORIES>)
    target_compile_definitions(SwellChordParity PRIVATE
        $<TARGET_PROPERTY:SwellChordMotion,COMPILE_DEFINITIONS>)
    add_test(NAME ChordParity COMMAND SwellChordParity
        "${CMAKE_CURRENT_SOURCE_DIR}/Tests/ReferenceVoicings.txt"
        "${CMAKE_CURRENT_SOURCE_DIR}/Tests/OnceRanges.txt")

    # Chord and bass heights must follow the degree: no octave folds, no drift
    add_executable(SwellOctaveFollow Tests/OctaveFollow.cpp)
    target_link_libraries(SwellOctaveFollow PRIVATE SwellChordMotion)
    target_include_directories(SwellOctaveFollow PRIVATE Source
        $<TARGET_PROPERTY:SwellChordMotion,INCLUDE_DIRECTORIES>)
    target_compile_definitions(SwellOctaveFollow PRIVATE
        $<TARGET_PROPERTY:SwellChordMotion,COMPILE_DEFINITIONS>)
    add_test(NAME OctaveFollow COMMAND SwellOctaveFollow)

    # Follow DAW, no hanging MIDI notes after an audio restart, chord shown while playing
    add_executable(SwellHostTransport Tests/HostTransport.cpp)
    target_link_libraries(SwellHostTransport PRIVATE SwellChordMotion)
    target_include_directories(SwellHostTransport PRIVATE Source
        $<TARGET_PROPERTY:SwellChordMotion,INCLUDE_DIRECTORIES>)
    target_compile_definitions(SwellHostTransport PRIVATE
        $<TARGET_PROPERTY:SwellChordMotion,COMPILE_DEFINITIONS>)
    add_test(NAME HostTransport COMMAND SwellHostTransport)

    # Voicings (guitar shapes), strum, humanize, factory progressions, user presets, MIDI drops
    add_executable(SwellVoicings Tests/Voicings.cpp)
    target_link_libraries(SwellVoicings PRIVATE SwellChordMotion)
    target_include_directories(SwellVoicings PRIVATE Source
        $<TARGET_PROPERTY:SwellChordMotion,INCLUDE_DIRECTORIES>)
    target_compile_definitions(SwellVoicings PRIVATE
        $<TARGET_PROPERTY:SwellChordMotion,COMPILE_DEFINITIONS>)
    add_test(NAME Voicings COMMAND SwellVoicings)

    # CAPTURE: transcription of a known synthetic audio, quantization, chords, MIDI drag, sample loading
    add_executable(SwellCapture Tests/Capture.cpp)
    target_link_libraries(SwellCapture PRIVATE SwellChordMotion)
    target_include_directories(SwellCapture PRIVATE Source
        $<TARGET_PROPERTY:SwellChordMotion,INCLUDE_DIRECTORIES>)
    target_compile_definitions(SwellCapture PRIVATE
        $<TARGET_PROPERTY:SwellChordMotion,COMPILE_DEFINITIONS>)
    add_test(NAME Capture COMMAND SwellCapture)

    # Developer tool (not a test): the transcription of an audio file, to compare and tune on real files
    add_executable(SwellCaptureCli Tests/CaptureCli.cpp)
    target_link_libraries(SwellCaptureCli PRIVATE SwellChordMotion)
    target_include_directories(SwellCaptureCli PRIVATE Source
        $<TARGET_PROPERTY:SwellChordMotion,INCLUDE_DIRECTORIES>)
    target_compile_definitions(SwellCaptureCli PRIVATE
        $<TARGET_PROPERTY:SwellChordMotion,COMPILE_DEFINITIONS>)

    # Language chosen in the plug-in (over the Swell Audio app's), applied at once; Settings menu; guided tour
    add_executable(SwellLanguage Tests/Language.cpp)
    target_link_libraries(SwellLanguage PRIVATE SwellChordMotion)
    target_include_directories(SwellLanguage PRIVATE Source
        $<TARGET_PROPERTY:SwellChordMotion,INCLUDE_DIRECTORIES>)
    target_compile_definitions(SwellLanguage PRIVATE
        $<TARGET_PROPERTY:SwellChordMotion,COMPILE_DEFINITIONS>)
    add_test(NAME Language COMMAND SwellLanguage)
endif()
