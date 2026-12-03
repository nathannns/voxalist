# KeyHost: TimeFXHost + a sidechain input (Vocal Rider's music key). Built outside the plugin:
#   cmake -S Tools/CompReference/host -B build/KeyHost -DJUCE_DIR=../Threadline/build/_deps/juce-src -DCMAKE_BUILD_TYPE=Release
#   cmake --build build/KeyHost -j
cmake_minimum_required(VERSION 3.22)
project(KeyHost VERSION 1.0)
set(CMAKE_CXX_STANDARD 20)
add_subdirectory(${JUCE_DIR} juce)
juce_add_console_app(KeyHost)
juce_generate_juce_header(KeyHost)
target_sources(KeyHost PRIVATE KeyHost.cpp)
target_compile_definitions(KeyHost PRIVATE JUCE_PLUGINHOST_AU=1 JUCE_MODAL_LOOPS_PERMITTED=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(KeyHost PRIVATE juce::juce_audio_processors_headless juce::juce_audio_formats juce::juce_gui_basics
                      juce::juce_recommended_config_flags)
