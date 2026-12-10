cmake_minimum_required(VERSION 3.22)
project(GhostKit VERSION 1.0.0)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(FetchContent)
FetchContent_Declare(JUCE
  GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
  GIT_TAG 8.0.4
  GIT_SHALLOW ON)
FetchContent_MakeAvailable(JUCE)

juce_add_plugin(GhostKit
  COMPANY_NAME "GhostKit"
  PLUGIN_MANUFACTURER_CODE Gkit
  PLUGIN_CODE Gkt1
  FORMATS VST3 Standalone
  PRODUCT_NAME "GhostKit"
  IS_SYNTH TRUE
  NEEDS_MIDI_INPUT TRUE
  NEEDS_MIDI_OUTPUT FALSE
  IS_MIDI_EFFECT FALSE
  COPY_PLUGIN_AFTER_BUILD FALSE
  VST3_CATEGORIES Instrument Synth)

juce_generate_juce_header(GhostKit)

# Coolvetica Regular: drop Coolvetica.ttf or Coolvetica.otf into Assets/ before building
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/Assets/Coolvetica.ttf")
  set(GK_FONT_FILE Assets/Coolvetica.ttf)
  set(GK_FONT_SYM Coolvetica_ttf)
elseif(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/Assets/Coolvetica.otf")
  set(GK_FONT_FILE Assets/Coolvetica.otf)
  set(GK_FONT_SYM Coolvetica_otf)
endif()

if(GK_FONT_FILE)
  juce_add_binary_data(GhostKitAssets SOURCES ${GK_FONT_FILE})
  set_target_properties(GhostKitAssets PROPERTIES POSITION_INDEPENDENT_CODE TRUE)
  target_link_libraries(GhostKit PRIVATE GhostKitAssets)
  target_compile_definitions(GhostKit PRIVATE
    GHOSTKIT_HAS_COOLVETICA=1
    GHOSTKIT_FONT_DATA=BinaryData::${GK_FONT_SYM}
    GHOSTKIT_FONT_SIZE=BinaryData::${GK_FONT_SYM}Size)
else()
  message(WARNING "Assets/Coolvetica.ttf (or .otf) not found - building with the default font")
  target_compile_definitions(GhostKit PRIVATE GHOSTKIT_HAS_COOLVETICA=0)
endif()

target_sources(GhostKit PRIVATE Source/PluginProcessor.cpp Source/PluginEditor.cpp)

target_compile_definitions(GhostKit PUBLIC
  JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)

target_link_libraries(GhostKit
  PRIVATE juce::juce_audio_utils juce::juce_audio_formats juce::juce_gui_extra
  PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags)
