cmake_minimum_required(VERSION 3.22)

set(LEEOS_VERSION "0.2.0" CACHE STRING "LeeOsDAW version string (e.g. 0.2.0 or 0.2.0-rc.1)")
string(REGEX MATCH "^[0-9]+(\\.[0-9]+)*" LEEOS_NUMERIC_VERSION "${LEEOS_VERSION}")
if(NOT LEEOS_NUMERIC_VERSION)
    set(LEEOS_NUMERIC_VERSION "0.2.0")
endif()

project(LeeOsDAW VERSION ${LEEOS_NUMERIC_VERSION} LANGUAGES C CXX)
set(LEEOS_VERSION_STRING "${LEEOS_VERSION}")

include(GNUInstallDirs)

option(LEEOS_BUILD_TESTS "Build the Catch2 unit and integration test suite" ON)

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

FetchContent_Declare(
    md4c
    GIT_REPOSITORY https://github.com/mity/md4c.git
    GIT_TAG release-0.5.2
    GIT_SHALLOW TRUE
)
# Force the cache entry: md4c declares option(BUILD_SHARED_LIBS ON) on
# Linux and, under its old CMake policies, option() overrides a normal
# variable. A shared libmd4c.so is not staged by the leeos_runtime
# install component and breaks AppImage packaging (linuxdeploy cannot
# find libmd4c.so.0), so keep md4c static.
if(DEFINED CACHE{BUILD_SHARED_LIBS})
    set(_LEEOS_BUILD_SHARED_LIBS "$CACHE{BUILD_SHARED_LIBS}")
    set(_LEEOS_BUILD_SHARED_LIBS_WAS_DEFINED TRUE)
endif()
set(BUILD_SHARED_LIBS OFF CACHE BOOL "Build shared libraries" FORCE)
set(BUILD_MD2HTML_EXECUTABLE OFF)
FetchContent_MakeAvailable(md4c)
if(_LEEOS_BUILD_SHARED_LIBS_WAS_DEFINED)
    set(BUILD_SHARED_LIBS "${_LEEOS_BUILD_SHARED_LIBS}" CACHE BOOL "Build shared libraries" FORCE)
else()
    unset(BUILD_SHARED_LIBS CACHE)
endif()
unset(_LEEOS_BUILD_SHARED_LIBS)
unset(_LEEOS_BUILD_SHARED_LIBS_WAS_DEFINED)
unset(BUILD_MD2HTML_EXECUTABLE)
set_property(TARGET md4c PROPERTY INTERFACE_INCLUDE_DIRECTORIES "")

if(LEEOS_JUCE_DIR)
    add_subdirectory("${LEEOS_JUCE_DIR}" "${CMAKE_BINARY_DIR}/juce_build")
else()
    FetchContent_Declare(
        JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 8.0.18-security
        GIT_SHALLOW TRUE
    )
    FetchContent_MakeAvailable(JUCE)
endif()

if(LEEOS_BUILD_TESTS)
    FetchContent_Declare(
        Catch2
        GIT_REPOSITORY https://github.com/catchorg/Catch2.git
        GIT_TAG v3.7.1
        GIT_SHALLOW TRUE
    )
    FetchContent_MakeAvailable(Catch2)
endif()

FetchContent_Declare(
    clap
    GIT_REPOSITORY https://github.com/free-audio/clap.git
    GIT_TAG 1.2.2
    GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(clap)

FetchContent_Declare(
    signalsmith_linear
    GIT_REPOSITORY https://github.com/Signalsmith-Audio/linear.git
    GIT_TAG 0.6.6
    GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(signalsmith_linear)

FetchContent_Declare(
    signalsmith_stretch
    GIT_REPOSITORY https://github.com/Signalsmith-Audio/signalsmith-stretch.git
    GIT_TAG 1.4.0
    GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(signalsmith_stretch)

# Embed the in-DAW help pages (src/ui/help_pages/*.md) at build time as the
# single source of help content; generated TU defines embeddedHelpPageTexts().
file(GLOB LEEOS_HELP_PAGES CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/src/ui/help_pages/*.md")
list(SORT LEEOS_HELP_PAGES)
set(LEEOS_HELP_PAGES_CPP
    "#include \"model/HelpModel.h\"\n\nnamespace leeos\n{\n\nstd::vector<std::string> embeddedHelpPageTexts()\n{\n    return {\n")
foreach(LEEOS_HELP_PAGE IN LISTS LEEOS_HELP_PAGES)
    file(READ "${LEEOS_HELP_PAGE}" LEEOS_HELP_PAGE_CONTENT)
    if(LEEOS_HELP_PAGE_CONTENT MATCHES "LHELP9f3a")
        message(FATAL_ERROR "Help page ${LEEOS_HELP_PAGE} contains the raw-string delimiter")
    endif()
    string(APPEND LEEOS_HELP_PAGES_CPP "        R\"LHELP9f3a(${LEEOS_HELP_PAGE_CONTENT})LHELP9f3a\",\n")
endforeach()
string(APPEND LEEOS_HELP_PAGES_CPP "    };\n}\n\n} // namespace leeos\n")
set(LEEOS_HELP_PAGES_CPP_PATH "${CMAKE_CURRENT_BINARY_DIR}/generated/HelpPagesData.cpp")
file(WRITE "${LEEOS_HELP_PAGES_CPP_PATH}.tmp" "${LEEOS_HELP_PAGES_CPP}")
execute_process(COMMAND "${CMAKE_COMMAND}" -E copy_if_different
    "${LEEOS_HELP_PAGES_CPP_PATH}.tmp" "${LEEOS_HELP_PAGES_CPP_PATH}")

# Headless real-time audio engine static library (no juce_gui_basics)
add_library(leeos_engine STATIC
    src/engine/Logger.cpp
    src/engine/EngineFoundation.cpp
    src/engine/TransportClock.cpp
    src/engine/SampleLoader.cpp
    src/engine/SamplerVoicePool.cpp
    src/engine/PatternEvaluator.cpp
    src/engine/MixerDag.cpp
    src/engine/AudioEngine.cpp
    src/engine/StftStretcher.cpp
    src/engine/AudioRecorder.cpp
    src/engine/OfflineExporter.cpp
    src/engine/TestPluginNode.cpp
    src/engine/PosixPluginHostTransport.cpp
    src/engine/OutOfProcessPluginNode.cpp
    src/engine/PluginSandboxManager.cpp
    src/model/CommandParser.cpp
    src/model/ModalInputRouter.cpp
    src/model/ProjectState.cpp
    src/model/PianoRoll.cpp
    src/model/Playlist.cpp
    src/model/FuzzyPalette.cpp
    src/model/UndoStack.cpp
    src/model/ProjectSerializer.cpp
    src/model/AutoSaveController.cpp
    src/model/PaneLayout.cpp
    src/model/SampleLibraryIndex.cpp
    src/model/SamplePickerModel.cpp
    src/model/PathsManagerModel.cpp
    src/model/BrowserModel.cpp
    src/model/HelpModel.cpp
    src/model/ExitConfirmModel.cpp
    ${LEEOS_HELP_PAGES_CPP_PATH}
)

target_include_directories(leeos_engine
    PUBLIC
        ${CMAKE_SOURCE_DIR}/src
    PRIVATE
        ${md4c_SOURCE_DIR}/src
        ${signalsmith_stretch_SOURCE_DIR}
        ${signalsmith_linear_SOURCE_DIR}/include
)

target_link_libraries(leeos_engine
    PUBLIC
        juce::juce_audio_formats
        juce::juce_core
    PRIVATE
        md4c
)

target_compile_definitions(leeos_engine
    PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_DISPLAY_SPLASH_SCREEN=0
        JUCE_APPLICATION_NAME_STRING="LeeOsDAW"
        JUCE_APPLICATION_VERSION_STRING="${LEEOS_VERSION_STRING}"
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
        $<$<PLATFORM_ID:Linux>:JUCE_JACK=1>
        $<$<PLATFORM_ID:Linux>:JUCE_ALSA=1>
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_DISPLAY_SPLASH_SCREEN=0
        JUCE_APPLICATION_NAME_STRING="LeeOsDAW"
        JUCE_APPLICATION_VERSION_STRING="${LEEOS_VERSION_STRING}"
)

target_compile_options(leeos_device
    PRIVATE
        $<$<CXX_COMPILER_ID:Clang,GNU>:-Wall -Wextra>
)

# Plugin hosting library (CLAP 1.2.2 + JUCE VST3/LV2; kept separate from headless leeos_engine)
add_library(leeos_plugins STATIC
    src/engine/PluginFoundation.cpp
    src/engine/ClapPluginHost.cpp
    src/engine/JucePluginHost.cpp
    src/model/PluginCatalog.cpp
)

target_link_libraries(leeos_plugins
    PUBLIC
        leeos_engine
        clap
        juce::juce_audio_processors
)

target_compile_definitions(leeos_plugins
    PUBLIC
        JUCE_PLUGINHOST_VST3=1
        JUCE_PLUGINHOST_LV2=1
        JUCE_PLUGINHOST_AU=0
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_DISPLAY_SPLASH_SCREEN=0
        JUCE_APPLICATION_NAME_STRING="LeeOsDAW"
        JUCE_APPLICATION_VERSION_STRING="${LEEOS_VERSION_STRING}"
)

target_compile_options(leeos_plugins
    PRIVATE
        $<$<CXX_COMPILER_ID:Clang,GNU>:-Wall -Wextra>
)

# Standalone out-of-process plugin scanner executable
add_executable(leeos_plugin_scanner
    src/scanner/main.cpp
)

target_link_libraries(leeos_plugin_scanner
    PRIVATE
        leeos_plugins
)

target_compile_options(leeos_plugin_scanner
    PRIVATE
        $<$<CXX_COMPILER_ID:Clang,GNU>:-Wall -Wextra>
)

# Isolated out-of-process live plugin host worker executable
add_executable(leeos_plugin_host
    src/host/main.cpp
)

target_link_libraries(leeos_plugin_host
    PRIVATE
        leeos_plugins
        juce::juce_gui_basics
        juce::juce_gui_extra
)

target_compile_definitions(leeos_plugin_host
    PRIVATE
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_DISPLAY_SPLASH_SCREEN=0
)

target_compile_options(leeos_plugin_host
    PRIVATE
        $<$<CXX_COMPILER_ID:Clang,GNU>:-Wall -Wextra>
)

# Docked JUCE UI library (kept separate from headless leeos_engine)
add_library(leeos_ui STATIC
    src/ui/TransportBar.cpp
    src/ui/ChannelRackPane.cpp
    src/ui/MixerPane.cpp
    src/ui/PianoRollPane.cpp
    src/ui/PlaylistPane.cpp
    src/ui/BrowserPane.cpp
    src/ui/FuzzyPaletteOverlay.cpp
    src/ui/IFileDialogBackend.cpp
    src/ui/SamplePickerOverlay.cpp
    src/ui/ExportProgressOverlay.cpp
    src/ui/PathsManagerOverlay.cpp
    src/ui/PluginEditorWindow.cpp
    src/ui/HelpOverlay.cpp
    src/ui/ExpressionHudOverlay.cpp
    src/ui/ExitConfirmOverlay.cpp
    src/ui/StatuslineBar.cpp
    src/ui/WorkspaceComponent.cpp
)

target_link_libraries(leeos_ui
    PUBLIC
        leeos_device
        leeos_plugins
        juce::juce_gui_basics
)

target_compile_definitions(leeos_ui
    PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_DISPLAY_SPLASH_SCREEN=0
        JUCE_APPLICATION_NAME_STRING="LeeOsDAW"
        JUCE_APPLICATION_VERSION_STRING="${LEEOS_VERSION_STRING}"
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

target_link_options(leeos_daw
    PRIVATE
        $<$<PLATFORM_ID:Linux>:-rdynamic>
)

target_compile_definitions(leeos_daw
    PRIVATE
        LEEOS_SCANNER_EXECUTABLE="$<TARGET_FILE:leeos_plugin_scanner>"
        LEEOS_PLUGIN_HOST_EXECUTABLE="$<TARGET_FILE:leeos_plugin_host>"
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_DISPLAY_SPLASH_SCREEN=0
        JUCE_APPLICATION_NAME_STRING="LeeOsDAW"
        JUCE_APPLICATION_VERSION_STRING="${LEEOS_VERSION_STRING}"
)

target_compile_options(leeos_daw
    PRIVATE
        $<$<CXX_COMPILER_ID:Clang,GNU>:-Wall -Wextra>
)

if(LEEOS_BUILD_TESTS)
    # Unit and integration test suite
    add_executable(leeos_tests
        tests/TestHelpers.cpp
        tests/HeadlessSessionRunner.cpp
        tests/test_logger.cpp
        tests/test_foundation.cpp
        tests/test_clock_and_sampler.cpp
        tests/test_mixer_dag.cpp
        tests/test_vim_router.cpp
        tests/test_engine_and_state.cpp
        tests/test_device_controller.cpp
        tests/test_ui_smoke.cpp
        tests/test_system_soak.cpp
        tests/test_golden_regression.cpp
        tests/test_plugin_hosting.cpp
        tests/test_piano_roll.cpp
        tests/test_fuzzy_palette.cpp
        tests/test_piano_roll_and_fx_engine.cpp
        tests/test_phase2_model.cpp
        tests/test_phase2_soak.cpp
        tests/test_phase2_golden.cpp
        tests/test_stft_stretch.cpp
        tests/test_mixer_sends_and_sidechain.cpp
        tests/test_playlist.cpp
        tests/test_playlist_engine.cpp
        tests/test_recording_and_export.cpp
        tests/test_phase3_model.cpp
        tests/test_phase3_soak.cpp
        tests/test_phase3_golden.cpp
        tests/test_plugin_sandbox.cpp
        tests/test_sample_picker.cpp
        tests/test_paths_manager.cpp
        tests/test_help_model.cpp
        tests/test_expression_controller.cpp
        tests/test_usability_invariants.cpp
        tests/test_autosave.cpp
        tests/test_exit_confirmation.cpp
    )

    target_link_libraries(leeos_tests
        PRIVATE
            leeos_ui
            Catch2::Catch2WithMain
    )

    target_compile_definitions(leeos_tests
        PRIVATE
            LEEOS_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
            LEEOS_SCANNER_EXECUTABLE="$<TARGET_FILE:leeos_plugin_scanner>"
            LEEOS_PLUGIN_HOST_EXECUTABLE="$<TARGET_FILE:leeos_plugin_host>"
            JUCE_WEB_BROWSER=0
            JUCE_USE_CURL=0
            JUCE_DISPLAY_SPLASH_SCREEN=0
            JUCE_APPLICATION_NAME_STRING="LeeOsDAW"
            JUCE_APPLICATION_VERSION_STRING="${LEEOS_VERSION_STRING}"
    )

    target_compile_options(leeos_tests
        PRIVATE
            $<$<CXX_COMPILER_ID:Clang,GNU>:-Wall -Wextra>
    )

    leeos_apply_sanitizers(leeos_tests)

    include(CTest)
    include(Catch)
    catch_discover_tests(leeos_tests)
endif()

leeos_apply_sanitizers(leeos_engine)
leeos_apply_sanitizers(leeos_device)
leeos_apply_sanitizers(leeos_plugins)
leeos_apply_sanitizers(leeos_plugin_scanner)
leeos_apply_sanitizers(leeos_plugin_host)
leeos_apply_sanitizers(leeos_ui)
leeos_apply_sanitizers(leeos_daw)

# Install rules for portable bundles, AppImage, and future installers
install(TARGETS leeos_daw leeos_plugin_scanner leeos_plugin_host
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR} COMPONENT leeos_runtime
    BUNDLE DESTINATION . COMPONENT leeos_runtime
)

install(FILES
    ${CMAKE_SOURCE_DIR}/LICENSE
    ${CMAKE_SOURCE_DIR}/THIRD_PARTY_LICENSES.md
    ${CMAKE_SOURCE_DIR}/README.md
    DESTINATION ${CMAKE_INSTALL_DOCDIR}
    COMPONENT leeos_runtime
)

if(UNIX AND NOT APPLE)
    install(FILES ${CMAKE_SOURCE_DIR}/packaging/linux/leeos-daw.desktop
        DESTINATION ${CMAKE_INSTALL_DATAROOTDIR}/applications
        COMPONENT leeos_runtime
    )
    install(FILES ${CMAKE_SOURCE_DIR}/packaging/linux/leeos-daw.svg
        DESTINATION ${CMAKE_INSTALL_DATAROOTDIR}/icons/hicolor/scalable/apps
        COMPONENT leeos_runtime
    )
endif()
