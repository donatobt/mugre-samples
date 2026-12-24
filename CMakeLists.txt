cmake_minimum_required(VERSION 3.22)
project(MugreSamples VERSION 0.5.0 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_OSX_DEPLOYMENT_TARGET "10.13" CACHE STRING "")
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
if(JUCE_DIR_LOCAL)
  add_subdirectory(${JUCE_DIR_LOCAL} JUCE)
else()
  include(FetchContent)
  FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 8.0.10 GIT_SHALLOW TRUE)
  FetchContent_MakeAvailable(JUCE)
endif()
juce_add_binary_data(MugreAssets SOURCES Assets/logo.png)
set_target_properties(MugreAssets PROPERTIES POSITION_INDEPENDENT_CODE ON)
juce_add_plugin(MugreSamples
  COMPANY_NAME "BoomBapLab" PLUGIN_MANUFACTURER_CODE Bbap PLUGIN_CODE Mgr1
  FORMATS VST3 PRODUCT_NAME "Mugre Samples" VST3_CATEGORIES Fx Distortion
  IS_SYNTH FALSE NEEDS_MIDI_INPUT FALSE NEEDS_MIDI_OUTPUT FALSE)
target_sources(MugreSamples PRIVATE Source/Plugin.cpp)
target_compile_definitions(MugreSamples PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
target_link_libraries(MugreSamples PRIVATE MugreAssets juce::juce_audio_utils PUBLIC juce::juce_recommended_config_flags)
juce_add_plugin(MugreBajo
  COMPANY_NAME "BoomBapLab" PLUGIN_MANUFACTURER_CODE Bbap PLUGIN_CODE Mgr2
  FORMATS VST3 PRODUCT_NAME "Mugre Bajo" VST3_CATEGORIES Fx Distortion VERSION 0.3.0
  IS_SYNTH FALSE NEEDS_MIDI_INPUT FALSE NEEDS_MIDI_OUTPUT FALSE)
target_sources(MugreBajo PRIVATE Source/Bajo.cpp)
target_compile_definitions(MugreBajo PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
target_link_libraries(MugreBajo PRIVATE MugreAssets juce::juce_audio_utils PUBLIC juce::juce_recommended_config_flags)
juce_add_binary_data(MugreMelodyData HEADER_NAME MelodyData.h NAMESPACE MelodyData SOURCES
  Assets/piano.ogg Assets/celesta.ogg Assets/vibra.ogg Assets/rhodes.ogg Assets/cuerdas.ogg Assets/tremolo.ogg
  Assets/organo.ogg Assets/coro.ogg Assets/guitarra.ogg Assets/flauta.ogg Assets/bajo.ogg)
set_target_properties(MugreMelodyData PROPERTIES POSITION_INDEPENDENT_CODE ON)
juce_add_plugin(MugreMelodias
  COMPANY_NAME "BoomBapLab" PLUGIN_MANUFACTURER_CODE Bbap PLUGIN_CODE Mgr3
  FORMATS VST3 PRODUCT_NAME "Mugre Melodias" VST3_CATEGORIES Instrument VERSION 0.3.0
  IS_SYNTH TRUE NEEDS_MIDI_INPUT TRUE NEEDS_MIDI_OUTPUT FALSE)
target_sources(MugreMelodias PRIVATE Source/Melodias.cpp)
target_compile_definitions(MugreMelodias PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
target_link_libraries(MugreMelodias PRIVATE MugreAssets MugreMelodyData juce::juce_audio_utils PUBLIC juce::juce_recommended_config_flags)
if(BUILD_CHECK)
  juce_add_console_app(Shot)
  target_sources(Shot PRIVATE test/shot.cpp)
  target_compile_definitions(Shot PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
  target_link_libraries(Shot PRIVATE MugreAssets juce::juce_audio_utils juce::juce_recommended_config_flags)
  juce_add_console_app(ShotMelo)
  target_sources(ShotMelo PRIVATE test/shot_melo.cpp)
  target_compile_definitions(ShotMelo PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
  target_link_libraries(ShotMelo PRIVATE MugreAssets MugreMelodyData juce::juce_audio_utils juce::juce_recommended_config_flags)
  juce_add_console_app(ShotBajo)
  target_sources(ShotBajo PRIVATE test/shot_bajo.cpp)
  target_compile_definitions(ShotBajo PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
  target_link_libraries(ShotBajo PRIVATE MugreAssets juce::juce_audio_utils juce::juce_recommended_config_flags)
  juce_add_console_app(Check)
  target_sources(Check PRIVATE test/check.cpp)
  target_compile_definitions(Check PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_PLUGINHOST_VST3=1 JUCE_MODAL_LOOPS_PERMITTED=1)
  target_link_libraries(Check PRIVATE MugreAssets juce::juce_audio_utils juce::juce_recommended_config_flags)
endif()
