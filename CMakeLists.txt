cmake_minimum_required(VERSION 3.22)

project(LeeOsDAW VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Required for CMake 4.x compatibility with older FetchContent dependencies
set(CMAKE_POLICY_VERSION_MINIMUM 3.5)

set(FETCHCONTENT_BASE_DIR "${CMAKE_SOURCE_DIR}/.deps" CACHE PATH "Shared FetchContent cache directory")

option(LEEOS_ENABLE_RADSAN "Enable Clang Realtime Sanitizer" OFF)
option(LEEOS_ENABLE_ASAN_UBSAN "Enable AddressSanitizer + UndefinedBehaviorSanitizer" OFF)
option(LEEOS_ENABLE_TSAN "Enable ThreadSanitizer" OFF)
set(LEEOS_JUCE_DIR "" CACHE PATH "Optional local path to JUCE 8 source tree")

if(LEEOS_ENABLE_ASAN_UBSAN AND LEEOS_ENABLE_TSAN)
    message(FATAL_ERROR "LEEOS_ENABLE_ASAN_UBSAN and LEEOS_ENABLE_TSAN cannot both be ON")
endif()

if(LEEOS_ENABLE_RADSAN AND (LEEOS_ENABLE_ASAN_UBSAN OR LEEOS_ENABLE_TSAN))
    message(FATAL_ERROR "LEEOS_ENABLE_RADSAN cannot be combined with ASan/UBSan or TSan")
endif()

function(leeos_apply_sanitizers target)
    if(LEEOS_ENABLE_RADSAN)
        if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
            target_compile_options(${target} PRIVATE -fsanitize=realtime)
            target_link_options(${target} PRIVATE -fsanitize=realtime)
            target_compile_definitions(${target} PRIVATE LEEOS_RADSAN_ENABLED=1)
        else()
            message(WARNING "LEEOS_ENABLE_RADSAN requested, but compiler is not Clang (${CMAKE_CXX_COMPILER_ID}); skipping -fsanitize=realtime")
        endif()
    endif()

    if(LEEOS_ENABLE_ASAN_UBSAN)
        target_compile_options(${target} PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
        target_link_options(${target} PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
    endif()

    if(LEEOS_ENABLE_TSAN)
        target_compile_options(${target} PRIVATE -fsanitize=thread -fno-omit-frame-pointer)
        target_link_options(${target} PRIVATE -fsanitize=thread -fno-omit-frame-pointer)
    endif()
endfunction()

include(FetchContent)

if(LEEOS_JUCE_DIR)
    add_subdirectory("${LEEOS_JUCE_DIR}" "${CMAKE_BINARY_DIR}/juce_build")
else()
    FetchContent_Declare(
        JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 8.0.6
        GIT_SHALLOW TRUE
    )
    FetchContent_MakeAvailable(JUCE)
endif()

FetchContent_Declare(
    Catch2
    GIT_REPOSITORY https://github.com/catchorg/Catch2.git
    GIT_TAG v3.7.1
    GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(Catch2)

# Headless real-time audio engine static library (no juce_gui_basics)
add_library(leeos_engine STATIC
    src/engine/EngineFoundation.cpp
    src/engine/TransportClock.cpp
    src/engine/SampleLoader.cpp
    src/engine/SamplerVoicePool.cpp
    src/engine/PatternEvaluator.cpp
    src/engine/MixerDag.cpp
    src/engine/AudioEngine.cpp
    src/model/CommandParser.cpp
    src/model/ModalInputRouter.cpp
    src/model/ProjectState.cpp
)

target_include_directories(leeos_engine
    PUBLIC
        ${CMAKE_SOURCE_DIR}/src
)

target_link_libraries(leeos_engine
    PUBLIC
        juce::juce_audio_formats
        juce::juce_core
)

target_compile_definitions(leeos_engine
    PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_DISPLAY_SPLASH_SCREEN=0
        JUCE_APPLICATION_NAME_STRING="LeeOsDAW"
        JUCE_APPLICATION_VERSION_STRING="0.1.0"
)

target_compile_options(leeos_engine
    PRIVATE
        $<$<CXX_COMPILER_ID:Clang,GNU>:-Wall -Wextra>
)

# Audio/MIDI device controller library (kept separate from headless leeos_engine)
add_library(leeos_device STATIC
    src/engine/DeviceController.cpp
)

target_link_libraries(leeos_device
    PUBLIC
        leeos_engine
        juce::juce_audio_devices
)

target_compile_definitions(leeos_device
    PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_DISPLAY_SPLASH_SCREEN=0
        JUCE_APPLICATION_NAME_STRING="LeeOsDAW"
        JUCE_APPLICATION_VERSION_STRING="0.1.0"
)

target_compile_options(leeos_device
    PRIVATE
        $<$<CXX_COMPILER_ID:Clang,GNU>:-Wall -Wextra>
)

# Docked JUCE UI library (kept separate from headless leeos_engine)
add_library(leeos_ui STATIC
    src/ui/TransportBar.cpp
    src/ui/ChannelRackPane.cpp
    src/ui/MixerPane.cpp
    src/ui/StatuslineBar.cpp
    src/ui/WorkspaceComponent.cpp
)

target_link_libraries(leeos_ui
    PUBLIC
        leeos_device
        juce::juce_gui_basics
)

target_compile_definitions(leeos_ui
    PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_DISPLAY_SPLASH_SCREEN=0
        JUCE_APPLICATION_NAME_STRING="LeeOsDAW"
        JUCE_APPLICATION_VERSION_STRING="0.1.0"
)

target_compile_options(leeos_ui
    PRIVATE
        $<$<CXX_COMPILER_ID:Clang,GNU>:-Wall -Wextra>
)

# Desktop GUI application
juce_add_gui_app(leeos_daw
    PRODUCT_NAME "LeeOsDAW"
)

target_sources(leeos_daw
    PRIVATE
        src/main.cpp
)

target_link_libraries(leeos_daw
    PRIVATE
        leeos_ui
)

target_compile_definitions(leeos_daw
    PRIVATE
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_DISPLAY_SPLASH_SCREEN=0
        JUCE_APPLICATION_NAME_STRING="LeeOsDAW"
        JUCE_APPLICATION_VERSION_STRING="0.1.0"
)

target_compile_options(leeos_daw
    PRIVATE
        $<$<CXX_COMPILER_ID:Clang,GNU>:-Wall -Wextra>
)

# Unit and integration test suite
add_executable(leeos_tests
    tests/TestHelpers.cpp
    tests/HeadlessSessionRunner.cpp
    tests/test_foundation.cpp
    tests/test_clock_and_sampler.cpp
    tests/test_mixer_dag.cpp
    tests/test_vim_router.cpp
    tests/test_engine_and_state.cpp
    tests/test_device_controller.cpp
    tests/test_ui_smoke.cpp
    tests/test_system_soak.cpp
    tests/test_golden_regression.cpp
)

target_link_libraries(leeos_tests
    PRIVATE
        leeos_ui
        Catch2::Catch2WithMain
)

target_compile_definitions(leeos_tests
    PRIVATE
        LEEOS_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_DISPLAY_SPLASH_SCREEN=0
        JUCE_APPLICATION_NAME_STRING="LeeOsDAW"
        JUCE_APPLICATION_VERSION_STRING="0.1.0"
)

target_compile_options(leeos_tests
    PRIVATE
        $<$<CXX_COMPILER_ID:Clang,GNU>:-Wall -Wextra>
)

leeos_apply_sanitizers(leeos_engine)
leeos_apply_sanitizers(leeos_device)
leeos_apply_sanitizers(leeos_ui)
leeos_apply_sanitizers(leeos_daw)
leeos_apply_sanitizers(leeos_tests)

include(CTest)
include(Catch)
catch_discover_tests(leeos_tests)
