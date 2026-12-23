cmake_minimum_required(VERSION 3.22)
project(PlugShopPro VERSION 1.2.0 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
add_compile_options("$<$<CXX_COMPILER_ID:MSVC>:/utf-8>")

include(FetchContent)
if(DEFINED JUCE_DIR_LOCAL)
  add_subdirectory(${JUCE_DIR_LOCAL} JUCE)
else()
  FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 8.0.4 GIT_SHALLOW TRUE)
  FetchContent_MakeAvailable(JUCE)
endif()

juce_add_plugin(PlugShopPro
  COMPANY_NAME "44 Musik Group"
  PLUGIN_MANUFACTURER_CODE Kywl
  PLUGIN_CODE PsPr
  BUNDLE_ID com.44musik.plugshoppro
  FORMATS VST3
  VST3_CATEGORIES Fx
  PRODUCT_NAME "Plug-shop Pro"
  NEEDS_MIDI_INPUT TRUE
  COPY_PLUGIN_AFTER_BUILD FALSE)

juce_generate_juce_header(PlugShopPro)
target_sources(PlugShopPro PRIVATE Source/PluginProcessor.cpp Source/PluginEditor.cpp)
target_compile_definitions(PlugShopPro PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
target_link_libraries(PlugShopPro PRIVATE
  juce::juce_audio_utils juce::juce_dsp
  PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
