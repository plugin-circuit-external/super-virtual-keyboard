# SuperVirtualKeyboard as a WCLAP, see circuit-forge/cmake/circuit-forge.cmake for the two configurations. It needs no submodules.
cmake_minimum_required(VERSION 3.25)
project(super-virtual-keyboard-wclap VERSION 0.4.1 LANGUAGES C CXX ASM)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CIRCUIT_FORGE "${CMAKE_CURRENT_LIST_DIR}/../../circuit-forge" CACHE PATH "circuit-forge checkout")

set(CIRCUIT_FORGE_JUCE_DEFINITIONS
    JucePlugin_Name="SuperVirtualKeyboard" JucePlugin_Desc="SuperVirtualKeyboard" JucePlugin_Manufacturer="Everytone"
    JucePlugin_VersionString="${PROJECT_VERSION}" JucePlugin_IsSynth=0 JucePlugin_WantsMidiInput=1
    JucePlugin_ProducesMidiOutput=1 JucePlugin_IsMidiEffect=1 JucePlugin_EditorRequiresKeyboardFocus=1)
include("${CIRCUIT_FORGE}/cmake/circuit-forge-juce.cmake")

set(ROOT "${CMAKE_CURRENT_LIST_DIR}/..")
set(SRC "${ROOT}/Source")
set(BUNDLE "${CMAKE_BINARY_DIR}/super-virtual-keyboard.wclap")

# As GenerateVersion.cmake writes it, with the number of commits up to the release
set(SVK_VERSION_REV 687)
set(VERSION_MAJOR ${PROJECT_VERSION_MAJOR})
set(VERSION_MINOR ${PROJECT_VERSION_MINOR})
set(VERSION_PATCH ${PROJECT_VERSION_PATCH})
configure_file("${ROOT}/cmake/Version.h.in" "${CMAKE_CURRENT_BINARY_DIR}/generated/Version.h" @ONLY)

add_library(svk_processor OBJECT
    "${SRC}/MidiProcessor.cpp" "${SRC}/PluginProcessor.cpp" "${SRC}/PluginSettings.cpp" "${SRC}/PresetManager.cpp"
    "${SRC}/IO/ReaperWriter.cpp" "${SRC}/Structures/MappingHelper.cpp" "${SRC}/Structures/MidiFilter.cpp"
    "${SRC}/Structures/Mode.cpp" "${SRC}/Structures/ModeMapper.cpp" "${SRC}/Structures/NoteMap.cpp"
    "${SRC}/Structures/Preset.cpp" "${SRC}/data/SvkState.cpp" "${SRC}/data/SvkStateBase.cpp")
target_include_directories(svk_processor PUBLIC "${CMAKE_CURRENT_LIST_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/generated" "${SRC}")
target_compile_options(svk_processor PRIVATE -w)
target_link_libraries(svk_processor PUBLIC circuit_forge_juce)

if(CIRCUIT_FORGE_VARIANT STREQUAL "editor")
    circuit_forge_binary_data(RESOURCES BinaryData "${ROOT}/Resources/FactoryModes.txt")
    circuit_forge_binary_data(WEB_FONTS WebFonts "${CIRCUIT_FORGE}/.toolchains/fonts/DejaVuSans.ttf")
    target_sources(svk_processor PRIVATE ${RESOURCES})
    target_compile_definitions(svk_processor PUBLIC SVK_WEB=1)

    file(GLOB_RECURSE UI CONFIGURE_DEPENDS "${SRC}/UI/*.cpp")
    add_executable(svk_editor editor.cpp "${SRC}/PluginEditor.cpp" ${UI} ${WEB_FONTS})
    target_compile_options(svk_editor PRIVATE -w)
    target_link_libraries(svk_editor PRIVATE svk_processor)
    circuit_forge_editor(svk_editor BUNDLE "${BUNDLE}" PAGE "${CMAKE_CURRENT_LIST_DIR}/index.html")
else()
    target_compile_definitions(svk_processor PUBLIC SVK_HEADLESS=1)
    add_executable(svk_module module.cpp "${CIRCUIT_FORGE}/modules/wclap_juce/plugin.cpp")
    target_link_libraries(svk_module PRIVATE svk_processor)
    circuit_forge_module(svk_module BUNDLE "${BUNDLE}")
    add_custom_command(TARGET svk_module POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy "${ROOT}/UNLICENSE.txt" "${BUNDLE}/LICENSE" VERBATIM)
endif()
