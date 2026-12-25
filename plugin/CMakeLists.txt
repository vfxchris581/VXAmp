include(FetchContent)
FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 8.0.12 GIT_SHALLOW ON)
FetchContent_MakeAvailable(JUCE)

juce_add_binary_data(VXAssets SOURCES fonts/Barlow-500.ttf fonts/Barlow-600.ttf fonts/BarlowCondensed-600.ttf gravewake_presets.json)

set(VX_FORMATS VST3 Standalone)
if(APPLE)
    list(APPEND VX_FORMATS AU)
endif()
juce_add_plugin(VXAmp
    PRODUCT_NAME "VXAmp" COMPANY_NAME "VXAmp" BUNDLE_ID com.vxamp.vxamp
    PLUGIN_MANUFACTURER_CODE Vxam PLUGIN_CODE Vxa1 FORMATS ${VX_FORMATS}
    VST3_CATEGORIES Fx Distortion NEEDS_MIDI_INPUT TRUE AU_MAIN_TYPE kAudioUnitType_Effect
    ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/icon.png"
    MICROPHONE_PERMISSION_ENABLED TRUE MICROPHONE_PERMISSION_TEXT "VXAmp needs the audio input your guitar is plugged into."
    HARDENED_RUNTIME_ENABLED TRUE HARDENED_RUNTIME_OPTIONS com.apple.security.device.audio-input
    COPY_PLUGIN_AFTER_BUILD FALSE)
set(VX_SOURCES Midi.cpp Look.cpp Processor.cpp Presets.cpp GravewakeBank.cpp Editor.cpp)
set(VX_LIBS vx_nam VXAssets juce::juce_audio_utils juce::juce_audio_formats)
set(VX_DEFS JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0 JUCE_REPORT_APP_USAGE=0 JUCE_DISPLAY_SPLASH_SCREEN=0)
target_sources(VXAmp PRIVATE ${VX_SOURCES})
target_compile_definitions(VXAmp PUBLIC ${VX_DEFS})
target_link_libraries(VXAmp PRIVATE ${VX_LIBS} PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)

juce_add_console_app(plugin_tests PRODUCT_NAME plugin_tests)
target_sources(plugin_tests PRIVATE ${VX_SOURCES} ../tests/plugin_tests.cpp)
target_include_directories(plugin_tests PRIVATE .)
target_compile_definitions(plugin_tests PRIVATE ${VX_DEFS} JucePlugin_Name="VXAmp" JucePlugin_VersionString="${PROJECT_VERSION}" VX_TESTING=1 VX_NAM_EXAMPLES="${nam_SOURCE_DIR}/example_models")
target_link_libraries(plugin_tests PRIVATE ${VX_LIBS} juce::juce_recommended_config_flags)
add_test(NAME plugin COMMAND plugin_tests)
