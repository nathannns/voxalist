cmake_minimum_required(VERSION 3.22)

if(APPLE AND NOT DEFINED CMAKE_OSX_DEPLOYMENT_TARGET)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "13.0" CACHE STRING "Minimum macOS deployment version")
endif()

project(Voxalist VERSION 1.0.34 LANGUAGES C CXX)

option(VOXALIST_COPY_PLUGIN_AFTER_BUILD "Copy built plugins to local user plug-in folders" ON)

include(FetchContent)

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../Threadline/build/_deps/juce-src/CMakeLists.txt")
    set(FETCHCONTENT_SOURCE_DIR_JUCE "${CMAKE_CURRENT_SOURCE_DIR}/../Threadline/build/_deps/juce-src" CACHE PATH "Local JUCE 9.0.1 source")
elseif(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/../Rockalizer/build/_deps/juce-src/CMakeLists.txt")
    set(FETCHCONTENT_SOURCE_DIR_JUCE "${CMAKE_CURRENT_SOURCE_DIR}/../Rockalizer/build/_deps/juce-src" CACHE PATH "Local JUCE 9.0.1 source")
endif()

FetchContent_Declare(
    JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG        9.0.1
    GIT_SHALLOW    TRUE
)

FetchContent_MakeAvailable(JUCE)

juce_add_binary_data(VoxalistData SOURCES
    Resources/Images/voxalist_logo_ivory.png
    Resources/Images/voxalist_app_icon.png
)

juce_add_plugin(Voxalist
    COMPANY_NAME "Signal Foundry"
    BUNDLE_ID "com.nathanaji.voxalist"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "Voxalist needs audio input access to process microphones in Standalone mode."
    HARDENED_RUNTIME_ENABLED TRUE
    HARDENED_RUNTIME_OPTIONS com.apple.security.device.audio-input
    DESCRIPTION "Vocal channel strip"
    VST3_CATEGORIES Fx Dynamics EQ
    COPY_PLUGIN_AFTER_BUILD ${VOXALIST_COPY_PLUGIN_AFTER_BUILD}
    PLUGIN_MANUFACTURER_CODE Nath
    PLUGIN_CODE Vxlt
    FORMATS AU VST3 Standalone
    PRODUCT_NAME "Voxalist"
    ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/Resources/Images/voxalist_app_icon.png"
    ICON_SMALL "${CMAKE_CURRENT_SOURCE_DIR}/Resources/Images/voxalist_app_icon.png"
)

juce_generate_juce_header(Voxalist)

target_sources(Voxalist
    PRIVATE
        Source/PluginProcessor.cpp
        Source/PluginProcessor.h
        Source/PluginEditor.cpp
        Source/PluginEditor.h
        Source/PresetBank.h
        Source/DSP/VoxalistSignalLevel.h
        Source/DSP/VisualEQModule.h
        Source/DSP/ToneShaperModule.h
        Source/DSP/DeEsserModule.h
        Source/DSP/PlatinumCompModule.h
        Source/DSP/FetCompressorModule.h
        Source/DSP/OptoCompressorModule.h
        Source/DSP/VcaCompressorModule.h
        Source/DSP/DynamixModule.h
        Source/DSP/VocalRiderModule.h
        Source/DSP/RenaissanceVoxModule.h
        Source/DSP/SaturationModule.h
        Source/DSP/DynamicEQModule.h
        Source/DSP/NoiseGateModule.h
        Source/DSP/RackChainEngine.h
        Source/UI/VoxalistLookAndFeel.h
        Source/UI/MasterIoSection.h
        Source/UI/VisualEQEditor.h
        Source/UI/RackModuleCard.h
)

target_include_directories(Voxalist PRIVATE Source Source/DSP Source/UI)
target_compile_features(Voxalist PRIVATE cxx_std_17)

target_compile_definitions(Voxalist
    PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
)

target_link_libraries(Voxalist
    PRIVATE
        VoxalistData
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags
)

option(VOXALIST_BUILD_TESTS "Build Voxalist DSP and chain validation tests" ON)
if(VOXALIST_BUILD_TESTS)
    juce_add_console_app(VoxalistValidation PRODUCT_NAME "Voxalist Validation")
    target_sources(VoxalistValidation
        PRIVATE
            Tests/VoxalistValidation.cpp
    )
    target_include_directories(VoxalistValidation
        PRIVATE
            Source
            Source/DSP
            Source/UI
            "${CMAKE_CURRENT_BINARY_DIR}/Voxalist_artefacts/JuceLibraryCode"
    )
    target_compile_features(VoxalistValidation PRIVATE cxx_std_17)
    target_compile_definitions(VoxalistValidation PRIVATE JUCE_MODAL_LOOPS_PERMITTED=1)
    target_link_libraries(VoxalistValidation
        PRIVATE
            Voxalist
            VoxalistData
            juce::juce_audio_utils
            juce::juce_dsp
    )
    # Counts malloc/free on the thread calling processBlock (dyld interpose, macOS only).
    if(APPLE)
        add_library(VoxalistAllocationSpy SHARED Tests/RealtimeAllocationSpy.c)
        target_link_libraries(VoxalistValidation PRIVATE VoxalistAllocationSpy)
        target_compile_definitions(VoxalistValidation PRIVATE VOXALIST_ALLOCATION_SPY=1)
    endif()
endif()
