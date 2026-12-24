cmake_minimum_required(VERSION 3.20)

cmake_policy(SET CMP0091 NEW)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

project(ts3_voice_enhancer
    VERSION 1.1.0
    DESCRIPTION "Strictly native C++17 studio voice clarity, spectral denoise, leveling & dynamics plugin for TeamSpeak 3 (API 26)"
    LANGUAGES CXX
)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(FetchContent)

option(TS3VE_BUILD_PLUGIN "Build TeamSpeak 3 native plugin DLL (Windows x64)" ON)
option(TS3VE_BUILD_CLI "Build offline WAV voice enhancement CLI tool" ON)
option(TS3VE_BUILD_TESTS "Build standalone unit tests and DSP benchmarks" ON)

function(ts3ve_configure_target target_name)
    if(MSVC)
        target_compile_options(${target_name} PRIVATE
            /W4
            /WX
            /utf-8
            /permissive-
            /Zc:__cplusplus
            /EHsc
            /fp:precise
        )
        target_compile_definitions(${target_name} PRIVATE
            WIN32_LEAN_AND_MEAN
            NOMINMAX
            UNICODE
            _UNICODE
            _CRT_SECURE_NO_WARNINGS
            TS3VE_VERSION_STRING="${PROJECT_VERSION}"
            TS3VE_VERSION_MAJOR=${PROJECT_VERSION_MAJOR}
            TS3VE_VERSION_MINOR=${PROJECT_VERSION_MINOR}
            TS3VE_VERSION_PATCH=${PROJECT_VERSION_PATCH}
        )
    else()
        target_compile_options(${target_name} PRIVATE -Wall -Wextra -Wpedantic)
    endif()
endfunction()

# Shared pure C++17 DSP core (zero TeamSpeak SDK dependency, reusable for v1.1 outgoing mic)
add_library(ts3ve_dsp STATIC
    src/dsp/DspPresets.cpp
    src/dsp/BiquadFilter.cpp
    src/dsp/SpectralDenoiser.cpp
    src/dsp/NoiseGate.cpp
    src/dsp/DeEsser.cpp
    src/dsp/AutoLeveler.cpp
    src/dsp/VoiceCompressor.cpp
    src/dsp/SoftLimiter.cpp
    src/dsp/VoiceChain.cpp
    src/dsp/StreamPool.cpp
)
target_include_directories(ts3ve_dsp PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
)
ts3ve_configure_target(ts3ve_dsp)

# Core native services (helpers, logger, zero-dependency JSON, persistent settings)
add_library(ts3ve_core STATIC
    src/common/Utf8.cpp
    src/common/Win32Helpers.cpp
    src/common/Logger.cpp
    src/settings/MiniJson.cpp
    src/settings/Settings.cpp
    src/settings/SettingsStore.cpp
)
target_include_directories(ts3ve_core PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
)
target_link_libraries(ts3ve_core PUBLIC
    ts3ve_dsp
    user32
    shell32
    ole32
)
ts3ve_configure_target(ts3ve_core)

if(TS3VE_BUILD_PLUGIN)
    set(TS3_SDK_DIR "${CMAKE_CURRENT_SOURCE_DIR}/external/ts3client-pluginsdk" CACHE PATH "Path to TeamSpeak 3 Client Plugin SDK")
    if(NOT EXISTS "${TS3_SDK_DIR}/include/ts3_functions.h")
        FetchContent_Declare(
            ts3client_pluginsdk
            GIT_REPOSITORY https://github.com/teamspeak/ts3client-pluginsdk.git
            GIT_TAG        4aa90a53aa150cbf81e13bc97e68c0431b26499f
        )
        FetchContent_MakeAvailable(ts3client_pluginsdk)
        set(TS3_SDK_DIR "${ts3client_pluginsdk_SOURCE_DIR}")
    endif()

    if(NOT EXISTS "${TS3_SDK_DIR}/include/ts3_functions.h")
        message(FATAL_ERROR "TeamSpeak 3 Client Plugin SDK headers not found at ${TS3_SDK_DIR}/include")
    endif()

    add_library(ts3_voice_enhancer SHARED
        src/teamspeak/TeamSpeakApiAdapter.cpp
        src/plugin/ClientRegistry.cpp
        src/plugin/PluginLifecycle.cpp
        src/plugin/PluginExports.cpp
        src/ui/SettingsWindow.cpp
        src/ui/UiThread.cpp
        resources/ts3_voice_enhancer.rc
    )
    target_include_directories(ts3_voice_enhancer PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
        "${TS3_SDK_DIR}/include"
        "${TS3_SDK_DIR}/src"
    )
    target_link_libraries(ts3_voice_enhancer PRIVATE
        ts3ve_core
        comctl32
        gdi32
        user32
        shell32
        ole32
        advapi32
    )
    ts3ve_configure_target(ts3_voice_enhancer)
    set_target_properties(ts3_voice_enhancer PROPERTIES
        OUTPUT_NAME "ts3_voice_enhancer"
        PREFIX ""
    )
endif()

if(TS3VE_BUILD_CLI)
    add_executable(ts3ve_cli
        src/cli/WavIo.cpp
        src/cli/Main.cpp
    )
    target_link_libraries(ts3ve_cli PRIVATE ts3ve_dsp)
    ts3ve_configure_target(ts3ve_cli)
endif()

if(TS3VE_BUILD_TESTS)
    enable_testing()

    add_executable(ts3ve_dsp_tests tests/DspTests.cpp)
    target_link_libraries(ts3ve_dsp_tests PRIVATE ts3ve_dsp)
    ts3ve_configure_target(ts3ve_dsp_tests)
    add_test(NAME DspTests COMMAND ts3ve_dsp_tests)

    add_executable(ts3ve_json_tests tests/MiniJsonTests.cpp)
    target_link_libraries(ts3ve_json_tests PRIVATE ts3ve_core)
    ts3ve_configure_target(ts3ve_json_tests)
    add_test(NAME MiniJsonTests COMMAND ts3ve_json_tests)

    add_executable(ts3ve_settings_tests tests/SettingsTests.cpp)
    target_link_libraries(ts3ve_settings_tests PRIVATE ts3ve_core)
    ts3ve_configure_target(ts3ve_settings_tests)
    add_test(NAME SettingsTests COMMAND ts3ve_settings_tests)

    add_executable(ts3ve_wav_tests
        tests/WavIoTests.cpp
        src/cli/WavIo.cpp
    )
    target_link_libraries(ts3ve_wav_tests PRIVATE ts3ve_dsp)
    ts3ve_configure_target(ts3ve_wav_tests)
    add_test(NAME WavIoTests COMMAND ts3ve_wav_tests)

    if(TS3VE_BUILD_CLI)
        add_test(NAME CliSelfTest COMMAND ts3ve_cli --self-test --preset broadcast --out "${CMAKE_CURRENT_BINARY_DIR}/cli_selftest_out.wav")
        add_test(NAME CliInvalidPresetTest COMMAND ts3ve_cli --self-test --preset unknown_preset_xyz)
        set_tests_properties(CliInvalidPresetTest PROPERTIES WILL_FAIL TRUE)
    endif()

    if(TS3VE_BUILD_PLUGIN)
        add_executable(ts3ve_plugin_smoke_tests tests/PluginSmokeTests.cpp)
        target_include_directories(ts3ve_plugin_smoke_tests PRIVATE
            "${CMAKE_CURRENT_SOURCE_DIR}/src"
            "${TS3_SDK_DIR}/include"
            "${TS3_SDK_DIR}/src"
        )
        ts3ve_configure_target(ts3ve_plugin_smoke_tests)
        add_dependencies(ts3ve_plugin_smoke_tests ts3_voice_enhancer)
        add_test(NAME PluginSmokeTests COMMAND ts3ve_plugin_smoke_tests "$<TARGET_FILE:ts3_voice_enhancer>")
    endif()
endif()
