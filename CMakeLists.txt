cmake_minimum_required(VERSION 3.20)

cmake_policy(SET CMP0091 NEW)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

project(ts3_voice_enhancer
    VERSION 1.0.0
    DESCRIPTION "Strictly native C++17 real-time per-user voice clarity, leveling and limiter plugin for TeamSpeak 3 (API 26)"
    LANGUAGES CXX
)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(TS3VE_BUILD_PLUGIN "Build TeamSpeak 3 native plugin DLL (Windows x64)" ON)
option(TS3VE_BUILD_TESTS "Build standalone unit tests and DSP benchmarks" ON)

function(ts3ve_configure_target target_name)
    if(MSVC)
        target_compile_options(${target_name} PRIVATE
            /W4
            /WX-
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
    src/dsp/NoiseGate.cpp
    src/dsp/AutoLeveler.cpp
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
endif()
