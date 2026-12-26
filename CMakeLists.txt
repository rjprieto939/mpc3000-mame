cmake_minimum_required(VERSION 3.22)
project(MPC3000Studio VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# ---------------------------------------------------------------------------
# JUCE 8 descargado automaticamente. Para compilar sin red:
#   cmake -B build -DFETCHCONTENT_SOURCE_DIR_JUCE=/ruta/a/JUCE
# ---------------------------------------------------------------------------
include(FetchContent)
FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG        8.0.18-security
    GIT_SHALLOW    TRUE)
FetchContent_MakeAvailable(JUCE)

juce_add_plugin(MPC3000Studio
    PRODUCT_NAME            "MPC3000 Studio"
    COMPANY_NAME            "MPC3000 Studio Project"
    BUNDLE_ID               "org.mpc3000studio.plugin"
    PLUGIN_MANUFACTURER_CODE Mp3s
    PLUGIN_CODE             M3ks
    FORMATS                 VST3 Standalone
    IS_SYNTH                TRUE
    NEEDS_MIDI_INPUT        TRUE
    NEEDS_MIDI_OUTPUT       TRUE
    IS_MIDI_EFFECT          FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    COPY_PLUGIN_AFTER_BUILD FALSE
    VST3_CATEGORIES         Instrument Drum Sampler)

target_sources(MPC3000Studio PRIVATE
    Source/MPC3000PanelController.cpp
    Source/MameBridge.cpp
    Source/MpcDisk.cpp
    Source/ProgramMaker.cpp
    Source/PluginProcessor.cpp
    Source/ProcessorStudio.cpp
    Source/PluginEditor.cpp)

target_include_directories(MPC3000Studio PRIVATE Source)

target_compile_definitions(MPC3000Studio PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_USE_MP3AUDIOFORMAT=1
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)

target_link_libraries(MPC3000Studio
    PRIVATE
        juce::juce_audio_utils
        juce::juce_audio_processors
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# Pruebas del controlador del panel (sin interfaz)
juce_add_console_app(PanelControllerTests PRODUCT_NAME "PanelControllerTests")
target_sources(PanelControllerTests PRIVATE tests/PanelControllerTests.cpp Source/MPC3000PanelController.cpp)
target_include_directories(PanelControllerTests PRIVATE Source)
target_compile_definitions(PanelControllerTests PRIVATE JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0)
target_link_libraries(PanelControllerTests PRIVATE juce::juce_core PUBLIC juce::juce_recommended_config_flags)

# Prueba del puente con el emulador (se salta si no hay MPC3000_MAME y MPC3000_SYS)
juce_add_console_app(BridgeTests PRODUCT_NAME "BridgeTests")
target_sources(BridgeTests PRIVATE tests/BridgeTests.cpp Source/MameBridge.cpp Source/MPC3000PanelController.cpp)
target_include_directories(BridgeTests PRIVATE Source)
target_compile_definitions(BridgeTests PRIVATE JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0)
target_link_libraries(BridgeTests PRIVATE juce::juce_core PUBLIC juce::juce_recommended_config_flags)

# Pruebas del disco SCSI (programas desde WAV/MP3)
juce_add_console_app(DiskTests PRODUCT_NAME "DiskTests")
target_sources(DiskTests PRIVATE tests/DiskTests.cpp Source/MpcDisk.cpp)
target_include_directories(DiskTests PRIVATE Source)
target_compile_definitions(DiskTests PRIVATE JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0 _USE_MATH_DEFINES=1)
target_link_libraries(DiskTests PRIVATE juce::juce_core PUBLIC juce::juce_recommended_config_flags)

juce_add_console_app(ImportTests PRODUCT_NAME "ImportTests")
target_sources(ImportTests PRIVATE tests/ImportTests.cpp Source/ProgramMaker.cpp Source/MpcDisk.cpp)
target_include_directories(ImportTests PRIVATE Source)
target_compile_definitions(ImportTests PRIVATE JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0 JUCE_USE_MP3AUDIOFORMAT=1)
target_link_libraries(ImportTests PRIVATE juce::juce_audio_formats juce::juce_gui_basics PUBLIC juce::juce_recommended_config_flags)
