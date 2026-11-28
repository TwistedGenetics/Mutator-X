# MUTATOR X desktop: JUCE VST3 / AU / Standalone.
#
# JUCE is taken from HELIX_JUCE_DIR if set (a local checkout), otherwise fetched (tag 8.0.4).
# JUCE is dual licensed (AGPLv3 / commercial): check its licence terms before distributing a binary.
cmake_minimum_required(VERSION 3.22)

set(HELIX_JUCE_DIR "" CACHE PATH "Path to a JUCE checkout (optional)")
if(HELIX_JUCE_DIR)
  add_subdirectory(${HELIX_JUCE_DIR} ${CMAKE_BINARY_DIR}/JUCE)
else()
  include(FetchContent)
  FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 8.0.4 GIT_SHALLOW TRUE)
  FetchContent_MakeAvailable(JUCE)
endif()

set(HELIX_FORMATS VST3 Standalone)
if(APPLE)
  list(APPEND HELIX_FORMATS AU)
endif()
# Override for headless checks, e.g. -DHELIX_DESKTOP_FORMATS=VST3 on a Linux box without ALSA
set(HELIX_DESKTOP_FORMATS "" CACHE STRING "Plugin formats to build instead of the defaults")
if(HELIX_DESKTOP_FORMATS)
  set(HELIX_FORMATS ${HELIX_DESKTOP_FORMATS})
endif()

juce_add_plugin(MutatorXDesktop
  PRODUCT_NAME "MUTATOR X"
  COMPANY_NAME "Twisted Genetics"
  BUNDLE_ID "com.twistedgenetics.mutatorx"
  PLUGIN_MANUFACTURER_CODE TwGn
  PLUGIN_CODE MtX1
  IS_SYNTH TRUE
  NEEDS_MIDI_INPUT TRUE
  NEEDS_MIDI_OUTPUT FALSE
  IS_MIDI_EFFECT FALSE
  EDITOR_WANTS_KEYBOARD_FOCUS FALSE
  COPY_PLUGIN_AFTER_BUILD FALSE
  VST3_CATEGORIES Instrument Synth
  AU_MAIN_TYPE kAudioUnitType_MusicDevice
  FORMATS ${HELIX_FORMATS})

# MUTATOR X: the MUTATOR panel's typeface, Montserrat (SIL Open Font License, fonts/OFL-Montserrat.txt), embedded
juce_add_binary_data(MutatorXFonts SOURCES fonts/Montserrat-Medium.ttf fonts/Montserrat-Bold.ttf)

target_sources(MutatorXDesktop PRIVATE
  src/PluginProcessor.cpp
  src/PluginEditor.cpp
  src/Theme.cpp
  src/Widgets.cpp
  src/Displays.cpp)

target_compile_definitions(MutatorXDesktop PUBLIC
  JUCE_WEB_BROWSER=0
  JUCE_USE_CURL=0
  JUCE_VST3_CAN_REPLACE_VST2=0
  JUCE_DISPLAY_SPLASH_SCREEN=0)

target_link_libraries(MutatorXDesktop
  PRIVATE helix-core MutatorXFonts juce::juce_audio_utils juce::juce_audio_processors juce::juce_gui_extra
  PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags juce::juce_recommended_warning_flags)

# Headless editor snapshots (docs / UI checks without a display): -DHELIX_DESKTOP_SNAPSHOT=ON
option(HELIX_DESKTOP_SNAPSHOT "Build the headless editor snapshot tool" OFF)
if(HELIX_DESKTOP_SNAPSHOT)
  # links the plugin's shared code (which already holds the JUCE modules) with its include paths and defines
  add_executable(MutatorXSnapshot tools/snapshot.cpp)
  target_include_directories(MutatorXSnapshot PRIVATE $<TARGET_PROPERTY:MutatorXDesktop,INCLUDE_DIRECTORIES>)
  target_compile_definitions(MutatorXSnapshot PRIVATE $<TARGET_PROPERTY:MutatorXDesktop,COMPILE_DEFINITIONS> JucePlugin_Build_Standalone=0)
  target_compile_features(MutatorXSnapshot PRIVATE cxx_std_17)
  target_link_libraries(MutatorXSnapshot PRIVATE MutatorXDesktop)
endif()
