# Design

## Context

See `proposal.md` for motivation. V1 currently loads live CLAP, VST3, and LV2 plugins directly inside the DAW process (`ClapPluginHost` and `JucePluginHost`) behind `IPluginNode`, while `:scan` already isolates probing in `leeos_plugin_scanner`. `AudioEngine`, `MixerDag`, `ProjectState`, `OfflineExporter`, and `.leeos` v2 serialization already depend only on `IPluginNode` and non-blocking `Logger::pushRtEvent()` diagnostics.

Linux (X11/i3, PipeWire/ALSA, Clang 22 with RADSan/ASan/UBSan/TSan) is the primary target today, while preserving clean Windows portability for future ASIO/WASAPI/HWND builds.

## Goals / Non-Goals

**Goals:**
- Isolate live third-party plugin DSP and GUI crashes outside the main LeeOsDAW process behind the existing `IPluginNode` contract.
- Keep DAW real-time audio callbacks allocation-free, lock-free, and protected by a hard monotonic wait deadline.
- Support `per-plugin` (default), `shared`, and `off` (in-process) isolation modes.
- Keep all OS-specific IPC primitives behind a single `IPluginHostTransport` interface with a 1-to-1 Windows mapping and a deterministic `MockPluginHostTransport` test seam.
- Render sandboxed plugin GUIs as worker-owned floating native windows with reliable `Ctrl-Esc`/close focus return to LeeOsDAW.
- Cache valid plugin state bytes host-side for one-action reload recovery (`gr` / `:reload`).
- Keep offline export deterministic and bit-exact (`< -120 dBFS`) regardless of sandbox mode.

**Non-Goals:**
- Bitwig's `By Manufacturer` and `By Plug-in` grouping modes (deferred; `per-plugin`, `shared`, and `off` cover the primary isolation vs. memory trade-off).
- Cross-process X11 XEmbed or Win32 `SetParent` window reparenting.
- Splitting a single plugin's DSP and GUI into two separate OS processes (the worker hosts one plugin's DSP thread + GUI thread).
- Changing `.leeos` v2 schema or existing `AudioEngine`/`MixerDag` DSP math.
- Implementing `Win32PluginHostTransport.cpp` in this change (interface and mapping are specified so Windows drops in without touching engine/UI code).

## Architecture

```mermaid
flowchart LR
    subgraph DAW["LeeOsDAW Process"]
        AE["AudioEngine (RT Thread)"]
        OPN["OutOfProcessPluginNode<br/>(IPluginNode + State Cache)"]
        PSM["PluginSandboxManager<br/>(per-plugin / shared / off)"]
        UI["WorkspaceComponent (30 Hz)<br/>Health Poll &amp; Reload"]
    end

    subgraph IPC["IPluginHostTransport Seam"]
        SHM["Shared Memory<br/>Linux: memfd_create + mmap<br/>Win32: CreateFileMappingW"]
        SYNC["Bounded RT Sync<br/>Linux: futex (FUTEX_WAIT_BITSET)<br/>Win32: WaitOnAddress"]
        CTRL["Control Socket + Crash Detect<br/>Linux: AF_UNIX SOCK_SEQPACKET<br/>Win32: Named Pipe + WaitForSingleObject"]
    end

    subgraph Worker["leeos_plugin_host Subprocess"]
        WRT["Worker Audio Thread<br/>SCHED_FIFO (fallback SCHED_OTHER)"]
        HOST["ClapPluginHost / JucePluginHost"]
        WUI["Worker MessageManager<br/>Floating DocumentWindow GUI"]
    end

    AE --> OPN
    UI --> PSM
    PSM --> OPN
    OPN <--> SHM
    OPN <--> SYNC
    PSM <--> CTRL
    SHM <--> WRT
    SYNC <--> WRT
    WRT --> HOST
    CTRL <--> WUI
    WUI --> HOST
    CTRL -.->|"POLLHUP / waitpid"| UI
```

### Real-Time Audio Block Exchange

```mermaid
sequenceDiagram
    participant DAW as AudioEngine (RT)
    participant SHM as ShmSlotHeader
    participant WRK as Worker Audio Thread

    DAW->>SHM: Write audioL/R, sidechainL/R, events, param deltas
    DAW->>SHM: Increment reqSeq (release)
    DAW->>WRK: wakeFutex(reqSeq)
    WRK->>SHM: Run IPluginNode::processBlock
    WRK->>SHM: Write outputL/R, latency, ackSeq = reqSeq (release)
    WRK->>DAW: wakeFutex(ackSeq)
    alt ack arrives within 2 ms deadline
        DAW->>SHM: Copy outputL/R to engine buffer
    else timeout or worker dead
        DAW->>DAW: Output silence + pushRtEvent(Timeout/Crashed)
    end
```

### Crash Recovery Lifecycle

```mermaid
stateDiagram-v2
    [*] --> Healthy: LoadPlugin OK (cache initial state)
    Healthy --> Crashed: POLLHUP / exit / hung timeout threshold
    Crashed --> Reloading: User presses gr or :reload
    Reloading --> Healthy: Respawn worker + LoadState OK
    Reloading --> Crashed: Respawn or LoadPlugin fails (log error)
```

## Decisions

### 1. Single OS Transport Seam (`IPluginHostTransport`)
- **Decision:** Put all IPC, shared memory, RT wake/wait, and process lifecycle calls behind `src/engine/IPluginHostTransport.h`.
- **Rationale:** Keeps `OutOfProcessPluginNode`, `PluginSandboxManager`, `ProjectState`, and `AudioEngine` 100% OS-agnostic and unit-testable via `MockPluginHostTransport`.
- **1-to-1 Platform Mapping:**

| Primitive | Linux (`PosixPluginHostTransport`) | Windows (`Win32PluginHostTransport`, future) |
| :--- | :--- | :--- |
| Shared memory | `memfd_create` + `mmap` (FD via `SCM_RIGHTS`) | `CreateFileMappingW(INVALID_HANDLE_VALUE)` + `MapViewOfFile` |
| Bounded RT sync | `SYS_futex` (`FUTEX_WAIT_BITSET` + `CLOCK_MONOTONIC`) | `WaitOnAddress` / `WakeByAddressSingle` |
| Control + crash detect | `socketpair(AF_UNIX, SOCK_SEQPACKET)` + `POLLHUP` | Named Pipe + `WaitForSingleObject(hProcess, 0)` |
| Process spawn/reap | `fork`/`execv` + `waitpid(WNOHANG)` | `CreateProcessW` + `GetExitCodeProcess` |
| Worker RT priority | `pthread_setschedparam(SCHED_FIFO)` (fallback normal) | `AvSetMmThreadCharacteristicsW("Pro Audio")` |

- **Alternatives considered:** `shm_open` (rejected because crashes can leave orphaned `/dev/shm` entries; `memfd_create` is auto-reaped by the kernel). Named Unix paths (rejected in favor of anonymous `socketpair` inherited across `execv`).

### 2. Fixed POD Shared-Memory Layout (`PluginHostProtocol.h`)
- **Decision:** Versioned POD struct `ShmSlotHeader` containing `alignas(64)` futex sequence words (`reqSeq`, `ackSeq`), `SlotState` (`Idle`, `Ready`, `Processing`, `Crashed`), `sampleRate`, `numSamples`, `eventCount`, `hasSidechain`, `reportedLatencySamples`, `paramCount`, fixed stereo buffers (`audioL`, `audioR`, `sidechainL`, `sidechainR` sized to `kDefaultMaxBlockSize`), `PluginEvent[128]`, and atomic normalized parameter mirror (`paramValues[256]`). Control channel uses length-prefixed/framed POD headers (`ControlMsgKind`: `LoadPlugin`, `Prepare`, `SaveState`, `LoadState`, `OpenEditor`, `CloseEditor`, `SetParam`, `Ping`, `Shutdown`, `EditorClosed`, `WorkerError`, `LatencyChanged`) plus raw state payload bytes.
- **Rationale:** Zero heap allocations and zero serialization on the RT path. `shared` mode maps an array of slots in one `memfd` per worker; `per-plugin` mode uses 1 slot per worker.

### 3. Worker-Owned Floating Native GUI Windows
- **Decision:** `leeos_plugin_host` runs its own JUCE `MessageManager` and opens each plugin's editor inside a worker-owned floating `DocumentWindow` (setting `FONTCONFIG_FILE=/etc/fonts/fonts.conf` on Linux when unset, respecting `AudioProcessorEditor::isResizable()` so tiling WMs like `i3` auto-float fixed-size plugin GUIs). Closing the window or pressing `Ctrl-Esc` hides/destroys the editor and sends `EditorClosed` over the control socket so LeeOsDAW restores keyboard focus to Normal mode.
- **Rationale:** Eliminates cross-process X11 XEmbed reparenting, focus-trap, and HiDPI bugs while mapping identically to Windows HWND top-level windows.
- **Alternatives considered:** X11 XEmbed (rejected due to fragile focus/scaling behavior on `i3` and Wayland/XWayland).

### 4. Isolation Modes & State Caching
- **Decision:** Support `per-plugin` (default), `shared`, and `off` via `:sandbox <per-plugin|shared|off>`. Changing mode applies to newly loaded plugins (or reloads when explicitly invoked). Host caches `lastKnownStateBytes_` on load completion, editor close, `:param` flush timer, and project save (`:w`).
- **Rationale:** Gives maximum crash isolation by default (`per-plugin`) while retaining lower RAM mode (`shared`) and zero-IPC debugging mode (`off`). Matches Bitwig/REAPER core trade-offs without unnecessary complexity.

### 5. Offline Bounce Determinism
- **Decision:** When `OfflineExporter` bounces a project containing sandboxed plugins, `OutOfProcessPluginNode` uses a generous synchronous wait deadline (e.g., `500 ms` per block instead of the live `2 ms` deadline) and fails the export explicitly if a worker crashes instead of silently dropping frames.
- **Rationale:** Guarantees deterministic bit-exact (`< -120 dBFS`) offline renders under CPU load without masking crashes inside bounced WAVs.

### 6. Real-Time & Sanitizer Strategy
- **Unit-test seam:** `MockPluginHostTransport` implements `IPluginHostTransport` in-memory with deterministic timeout, crash, and latency injection — zero OS sockets, zero subprocesses, zero display server.
- **Subprocess test seam:** `leeos_plugin_host` supports `--self-test-crash-audio`, `--self-test-crash-gui`, and `--self-test-hang-audio` so `ctest` exercises real OS crash detection, silence fallback, logging, and reload recovery deterministically.
- **RADSan boundary:** Clang Realtime Sanitizer (`-fsanitize=realtime`) flags raw blocking OS syscalls such as `SYS_futex`. Therefore:
  - `AudioEngine::processBlock()` and `OutOfProcessPluginNode` marshaling logic stay verified under RADSan using `MockPluginHostTransport` (`LEEOS_NONBLOCKING`, zero allocations, zero mutexes).
  - The raw `SYS_futex` wait inside `PosixPluginHostTransport::signalAndWaitRt()` is isolated to that single `.cpp` function (outside `MockPluginHostTransport`), verified for zero races under `tsan`, zero leaks/UB under `asan-ubsan`, and bounded latency under `default`.

## Testability & Verification Matrix

| Layer | Boundary / Harness | What Is Verified |
| :--- | :--- | :--- |
| Unit | `MockPluginHostTransport` + `OutOfProcessPluginNode` | SHM framing, `PluginEvent`/sidechain copy, zero RT allocs (`RtAllocGuard`), deadline timeout -> silence + `RtDiagKind::PluginWorkerTimeout`, cached state restore on reload |
| Transport Integration | `PosixPluginHostTransport` + `leeos_plugin_host` | `memfd_create` mapping, `futex` round-trip latency, `AF_UNIX` control framing, `POLLHUP`/`waitpid` crash detection, clean teardown (no zombie processes) |
| Crash Survival | `leeos_plugin_host --self-test-crash-audio / --self-test-crash-gui / --self-test-hang-audio` | DAW survives audio/GUI `SIGSEGV`/`SIGABRT` and hangs, marks slot `CRASHED`, logs error, plays other channels uninterrupted, reloads cleanly |
| UI & Vim Parity | Offscreen `WorkspaceComponent` + `CommandParser` + `ModalInputRouter` | `:sandbox`, `:reload`, `gr`, `CRASHED` badge rendering in Channel Rack/Mixer/Statusline, `EditorClosed` focus restore |
| Headless System Soak | `HeadlessSessionRunner` (2-min accelerated @ 48 kHz) | Mid-playback worker crash + reload while other channels + STFT stretch + automation keep rendering finite audio |
| Deterministic Regression | Phase 1, 2, 3 golden binary fixtures (`< 1e-6f`) | Existing golden null tests remain bit-exact; offline bounce parity between `off` and `per-plugin` modes matches `< -120 dBFS` |
| Sanitizers | `default`, `radsan`, `asan-ubsan`, `tsan` | 100% pass across all presets (with RADSan covering `AudioEngine` + `MockPluginHostTransport`, TSan covering real SHM/futex/control threads, ASan/UBSan covering IPC framing) |
| Live Plugin Smoke | Opt-in `[.host_decent]` | Running even crashing `DecentSampler 1.23.5` in `per-plugin` sandbox keeps LeeOsDAW alive and reports `CRASHED` cleanly |

## Risks / Trade-offs

- **IPC wake latency at small buffer sizes (`64`/`128` samples)** → Use `memfd_create` + userspace `futex` (sub-microsecond uncontended wakeup) and request `SCHED_FIFO` on the worker audio thread so audio thread scheduling stays deterministic.
- **Worker crash during `shared` mode affects all plugins in that worker** → Default to `per-plugin` mode; document clearly in `docs/wiki/Plugins-and-Workflow.md` when `shared` mode trades isolation for RAM.
- **Zombie subprocesses or orphaned workers on DAW crash** → Use `PR_SET_PDEATHSIG(SIGTERM)` on Linux (and `waitpid` in destructor/reaper) so workers terminate automatically if LeeOsDAW dies unexpectedly.
- **GUI focus restoration across tiling WMs (`i3`) and Wayland** → Worker sends `EditorClosed` over control socket on close or `Ctrl-Esc`; LeeOsDAW calls `grabKeyboardFocus()` and returns to `Normal` mode.
- **Stale cached state if plugin mutates internal preset silently** → Refresh cached state bytes on initial load, editor close, periodic idle poll (when plugin reports dirty or every few seconds off-RT), and `:w` save.
- **Worker startup adds a short delay on first plugin load (~50–150 ms)** → Spawn off the RT thread and keep `off` mode available for instant zero-IPC testing.

## Open Questions

- None blocking V2 implementation; default live RT deadline (`2 ms` for live callbacks, `500 ms` for offline bounce) can be tuned via constant after real-world PipeWire/ALSA benchmarking.
