# Tasks

## 1. Protocol, Diagnostics & Cross-Platform Transport Seam

- [x] 1.1 Add `RtDiagKind::PluginWorkerTimeout` and `RtDiagKind::PluginWorkerCrashed` to `src/engine/Logger.h` and `src/engine/Logger.cpp`, and verify `test_logger` logs both event kinds cleanly.
- [x] 1.2 Create `src/engine/PluginHostProtocol.h` defining versioned POD `ShmSlotHeader` (`reqSeq`/`ackSeq` cache-line-aligned words, `SlotState`, audio/sidechain buffers, `PluginEvent[128]`, atomic parameter mirror `[256]`) and framed control message structs; verify `static_assert(std::is_trivially_copyable_v<...>)` and fixed-size layout invariants compile cleanly.
- [x] 1.3 Create `src/engine/IPluginHostTransport.h` and in-memory `MockPluginHostTransport` (supporting latency, timeout, and crash injection) plus unit tests in `tests/test_plugin_sandbox.cpp`; verify `ctest --test-dir build -R "plugin_sandbox"` passes with zero OS sockets or subprocesses.

## 2. POSIX Shared-Memory & Futex Transport

- [x] 2.1 Implement `src/engine/PosixPluginHostTransport.h` and `src/engine/PosixPluginHostTransport.cpp` (`memfd_create` + `mmap` FD sharing via `SCM_RIGHTS`, `SYS_futex` `FUTEX_WAIT_BITSET` with `CLOCK_MONOTONIC` bounded deadline, `socketpair(AF_UNIX, SOCK_SEQPACKET)`, `fork`/`execv`, `waitpid(WNOHANG)`, `PR_SET_PDEATHSIG(SIGTERM)`), gated for POSIX in `CMakeLists.txt` with a documented Win32 drop-in interface mapping (`Win32PluginHostTransport`).
- [x] 2.2 Add `PosixPluginHostTransport` round-trip, bounded-timeout, and dead-child `POLLHUP` integration tests in `tests/test_plugin_sandbox.cpp`; verify zero zombie processes and bounded wait returns on timeout.

## 3. Isolated Worker Executable (`leeos_plugin_host`)

- [x] 3.1 Create `src/host/main.cpp` and add the `leeos_plugin_host` target in `CMakeLists.txt` reusing `ClapPluginHost` and `JucePluginHost`, running a dedicated `SCHED_FIFO` (fallback `SCHED_OTHER`) audio thread over SHM futex, managing worker-owned floating `DocumentWindow` editors (with Linux `FONTCONFIG_FILE` fallback, `isResizable()` preservation, and `Ctrl-Esc`/close `EditorClosed` IPC), and implementing `--self-test-crash-audio`, `--self-test-crash-gui`, and `--self-test-hang-audio`.
- [x] 3.2 Add subprocess worker integration tests in `tests/test_plugin_sandbox.cpp` covering `LoadPlugin`, `Prepare`, stereo + sidechain audio processing, `SaveState`/`LoadState`, and each `--self-test-*` fault mode; verify all tests pass under `default`.

## 4. `OutOfProcessPluginNode` & `PluginSandboxManager`

- [x] 4.1 Implement `src/engine/OutOfProcessPluginNode.h/.cpp` implementing `IPluginNode` with host-side `lastKnownStateBytes_` caching, `PluginHealthState` (`Healthy`, `Crashed`, `Reloading`), non-blocking live RT deadline (`2 ms`) silence fallback + `Logger::pushRtEvent`, generous offline bounce deadline (`500 ms`, failing explicitly on crash), and latency propagation into `ownLatencySamples()`.
- [x] 4.2 Implement `src/engine/PluginSandboxManager.h/.cpp` supporting `SandboxMode::PerPlugin` (default), `SandboxMode::Shared`, and `SandboxMode::Off`, handling worker lifecycle, health polling, crash logging to `leeosdaw.log`, and respawn + state-restore reload.
- [x] 4.3 Add unit and crash-survival tests in `tests/test_plugin_sandbox.cpp` verifying `RtAllocGuard` (`0` RT allocations) using `MockPluginHostTransport`, `per-plugin` crash isolation between two plugins, `shared` mode grouping, `off` mode bypass, audio/GUI crash survival, hung-worker silence fallback, and cached-state reload recovery.

## 5. Commands, Router, ProjectState & Persistence Integration

- [x] 5.1 Extend `src/model/ProjectCommand.h`, `src/model/CommandParser.cpp`, and `src/model/ModalInputRouter.cpp` with `:sandbox <per-plugin|shared|off>`, `:reload`, and Normal-mode `gr` binding on Channel Rack and Mixer FX slots; add parser and router unit tests (including fuzz coverage) in `tests/test_vim_router.cpp` and `tests/test_phase3_model.cpp`.
- [x] 5.2 Wire `PluginSandboxManager` into `src/model/PluginCatalog.cpp`, `src/model/ProjectState.h/.cpp`, and `src/main.cpp` (defaulting to `per-plugin`, passing `LEEOS_PLUGIN_HOST_EXECUTABLE` from `CMakeLists.txt`, polling health at 30 Hz, refreshing state cache on load/editor-close/`:w`, propagating `EditorClosed` focus restore, and preserving `.leeos` v2 JSON compatibility); verify integration tests pass in `tests/test_engine_and_state.cpp`.

## 6. UI Crash Indicators, Reload UX & Wiki Docs

- [x] 6.1 Update `src/ui/ChannelRackPane.cpp`, `src/ui/MixerPane.cpp`, `src/ui/StatuslineBar.cpp`, and `src/ui/WorkspaceComponent.cpp` to display visible `CRASHED` badges on affected plugin rows/strips, show crash alerts in the statusline, clear badges on `gr`/`:reload`, and restore Normal-mode focus on worker `EditorClosed` IPC; verify offscreen UI smoke tests in `tests/test_ui_smoke.cpp` cover `CRASHED` badge rendering, `:sandbox`, `:reload`, `gr`, and focus restore.
- [x] 6.2 Update `docs/wiki/Plugins-and-Workflow.md`, `docs/wiki/Ex-Commands-Reference.md`, `docs/wiki/Modes-and-Keybindings.md`, `docs/wiki/Home.md`, and `README.md` with Mermaid diagrams only (no ASCII art) documenting V2 isolation modes, `:sandbox`, `:reload`, `gr`, worker-owned floating GUIs, and crash recovery; verify all wiki links resolve cleanly.

## 7. End-to-End Verification & Sanitizer Matrix

- [x] 7.1 Add a headless 2-minute accelerated system soak test in `tests/test_plugin_sandbox.cpp` (or `HeadlessSessionRunner`) exercising mid-playback worker crash + reload while other channels, STFT stretch, and automation continue rendering finite audio.
- [x] 7.2 Verify Phase 1, 2, and 3 golden regression null tests remain `< 1e-6f`, and verify offline bounce parity between `off` and `per-plugin` modes nulls `< -120 dBFS`.
- [x] 7.3 Update opt-in `[.host_decent]` in `tests/test_plugin_hosting.cpp` to also verify LeeOsDAW survives a crashing VST3 inside `per-plugin` sandbox and reports `CRASHED` cleanly.
- [x] 7.4 Build and pass all four CMake presets (`default`, `radsan`, `asan-ubsan`, `tsan`), ensuring `AudioEngine::processBlock` + `OutOfProcessPluginNode` with `MockPluginHostTransport` pass Clang RADSan cleanly and real `PosixPluginHostTransport` + `leeos_plugin_host` pass `default`, `asan-ubsan`, and `tsan` with zero races, leaks, or UB in project code.

## Workflow follow-up

- Sync delta specs and archive `out-of-process-plugin-sandbox` once implementation and all verification checks pass.
