cmake_minimum_required(VERSION 3.22)
project(StemSplitter VERSION 1.0.0 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
# Keep each plugin's internals private, so two JUCE plugins in one host can't mix up their code.
set(CMAKE_C_VISIBILITY_PRESET hidden)
set(CMAKE_CXX_VISIBILITY_PRESET hidden)
set(CMAKE_VISIBILITY_INLINES_HIDDEN ON)
if(APPLE)
  set(CMAKE_OBJC_VISIBILITY_PRESET hidden)
  set(CMAKE_OBJCXX_VISIBILITY_PRESET hidden)
endif()
if(APPLE)
  enable_language(OBJC OBJCXX)
endif()

# JUCE_DIR: a JUCE 7.0.12 checkout.  ORT_RUNTIME: folder holding the ONNX Runtime library files.
set(JUCE_DIR "${CMAKE_SOURCE_DIR}/JUCE" CACHE PATH "JUCE checkout")
set(ORT_RUNTIME "" CACHE PATH "Folder with the ONNX Runtime library")
option(STEMS_TOOLS "Build the test tools" OFF)
add_subdirectory(${JUCE_DIR} juce)

juce_add_binary_data(StemAssets SOURCES
  Assets/BarlowCondensed_500Medium.ttf Assets/BarlowCondensed_600SemiBold.ttf Assets/PermanentMarker_400Regular.ttf)

set(DEFS JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_USE_MP3AUDIOFORMAT=1 JUCE_USE_WINDOWS_MEDIA_FORMAT=0
         JUCE_VST3_CAN_REPLACE_VST2=0 JUCE_REPORT_APP_USAGE=0 JUCE_DISPLAY_SPLASH_SCREEN=0)

juce_add_plugin(StemSplitter
  PRODUCT_NAME "Stem Splitter"
  COMPANY_NAME "Home Studio"
  BUNDLE_ID com.homestudio.stemsplitter
  PLUGIN_MANUFACTURER_CODE Hmst
  PLUGIN_CODE Stsp
  FORMATS VST3
  VST3_CATEGORIES Fx Tools
  VST3_AUTO_MANIFEST FALSE
  COPY_PLUGIN_AFTER_BUILD FALSE)
target_sources(StemSplitter PRIVATE Source/PluginProcessor.cpp Source/PluginEditor.cpp Source/Separator.cpp Source/ModelStore.cpp)
target_include_directories(StemSplitter PRIVATE third_party/onnxruntime_include)
target_compile_definitions(StemSplitter PUBLIC ${DEFS})
target_link_libraries(StemSplitter PRIVATE StemAssets juce::juce_audio_processors juce::juce_audio_formats juce::juce_dsp juce::juce_cryptography
  PUBLIC juce::juce_recommended_config_flags)

if(NOT APPLE)
  juce_add_console_app(StemWorker PRODUCT_NAME "StemWorker")
  target_sources(StemWorker PRIVATE Source/Worker.cpp Source/Separator.cpp)
  target_include_directories(StemWorker PRIVATE third_party/onnxruntime_include)
  target_compile_definitions(StemWorker PRIVATE ${DEFS})
  target_link_libraries(StemWorker PRIVATE juce::juce_audio_formats juce::juce_dsp juce::juce_recommended_config_flags)
  add_dependencies(StemSplitter_VST3 StemWorker)
  set_property(TARGET StemSplitter_VST3 APPEND PROPERTY LINK_DEPENDS "$<TARGET_FILE:StemWorker>")
  add_custom_command(TARGET StemSplitter_VST3 POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy "$<TARGET_FILE:StemWorker>" "$<TARGET_FILE_DIR:StemSplitter_VST3>/" VERBATIM)
endif()
if(MINGW)
  target_link_options(StemSplitter_VST3 PRIVATE -static)
  target_link_options(StemWorker PRIVATE -static)
endif()

if(ORT_RUNTIME)
  get_target_property(OUT StemSplitter_VST3 LIBRARY_OUTPUT_DIRECTORY)
  if(APPLE)
    add_custom_command(TARGET StemSplitter_VST3 POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_BUNDLE_CONTENT_DIR:StemSplitter_VST3>/Frameworks"
      COMMAND ${CMAKE_COMMAND} -E copy "${ORT_RUNTIME}/libonnxruntime.dylib" "$<TARGET_BUNDLE_CONTENT_DIR:StemSplitter_VST3>/Frameworks/libonnxruntime.dylib"
      COMMAND codesign --force --deep -s - "$<TARGET_BUNDLE_DIR:StemSplitter_VST3>" VERBATIM)
  elseif(WIN32)
    add_custom_command(TARGET StemSplitter_VST3 POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E copy "${ORT_RUNTIME}/onnxruntime.dll" "$<TARGET_FILE_DIR:StemSplitter_VST3>/stemsplitter_onnxruntime.dll"
      COMMAND ${CMAKE_COMMAND} -E copy "${ORT_RUNTIME}/DirectML.dll" "$<TARGET_FILE_DIR:StemSplitter_VST3>/DirectML.dll" VERBATIM)
  else()
    add_custom_command(TARGET StemSplitter_VST3 POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E copy "${ORT_RUNTIME}/libonnxruntime.so" "$<TARGET_FILE_DIR:StemSplitter_VST3>/libonnxruntime.so" VERBATIM)
  endif()
endif()

if(STEMS_TOOLS)
  juce_add_console_app(cli PRODUCT_NAME "cli")
  target_sources(cli PRIVATE Tools/cli.cpp Source/Separator.cpp Source/ModelStore.cpp)
  target_include_directories(cli PRIVATE third_party/onnxruntime_include)
  target_compile_definitions(cli PRIVATE ${DEFS})
  target_link_libraries(cli PRIVATE juce::juce_audio_formats juce::juce_dsp juce::juce_cryptography juce::juce_recommended_config_flags)
  if(MINGW)
    target_link_options(cli PRIVATE -static)
  endif()
  juce_add_console_app(shots PRODUCT_NAME "shots")
  target_sources(shots PRIVATE Tools/shots.cpp Source/PluginProcessor.cpp Source/PluginEditor.cpp Source/Separator.cpp Source/ModelStore.cpp)
  target_include_directories(shots PRIVATE third_party/onnxruntime_include)
  target_compile_definitions(shots PRIVATE ${DEFS} JucePlugin_Name="Stem Splitter" JUCE_MODAL_LOOPS_PERMITTED=1 JUCE_PLUGINHOST_VST3=1)
  target_link_libraries(shots PRIVATE StemAssets juce::juce_audio_processors juce::juce_audio_formats juce::juce_dsp juce::juce_cryptography juce::juce_recommended_config_flags)
  if(MINGW)
    target_link_options(shots PRIVATE -static)
  endif()
endif()
