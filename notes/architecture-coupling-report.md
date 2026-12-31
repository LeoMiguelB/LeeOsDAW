# LeeOsDAW Architecture & Coupling Report

**Context**: v0.2.0-rc.2 (commit `d332362`), 40,140 LOC codebase, 3-process architecture.
All OpenSpec changes from late December 2026 are implemented and CI passes 6/6 (default, asan-ubsan, radsan, tsan).

---

## 1. System Topology

```
+---------------------------+     +---------------------------+     +---------------------------+
|     leeos_daw (UI process) |     | leeos_plugin_host (host)  |     | leeos_plugin_scanner      |
|  (X11 + CLAP GUI)         |     |  (Out-of-process)         |     |  (Background scan)        |
+---------------------------+     +---------------------------+     +---------------------------+
         |                           |                           |
         |  IPC (AF_UNIX socket)     |  IPC (AF_UNIX socket)     |  IPC (memfd/SCM_RIGHTS) |
         |  X11 shared display       |  memfd bundles             |  SCM_RIGHTS fd passing    |
         v                           v                           v
+---------------------------+     +---------------------------+     +---------------------------+
|  WorkspaceComponent      |     |  OutOfProcessPluginNode   |   |  PluginSandboxManager      |
|  ModalInputRouter       |     |  ClapPluginHost           |   |  (worker/host comms)      |
|  ProjectState            |     |  PluginNode (base)        |   |  EngineTelemetry          |
|  UndoStack               |     |  ClapGuiComponent         |   |  SpscQueue                |
+---------------------------+     +---------------------------+     +---------------------------+

         \_______________/
           Shared X11 display
```

**Process boundary**: UI → Plugin Host → Plugin Sandbox → Audio Engine. Each process has its own thread graph and state.

---

## 2. Dependency Graph & Hotspots

| Target                | LOC   | Role                                 |
|-----------------------|-------|--------------------------------------|
| `ProjectState.cpp`    | 4,324 | Undo/redo, metronome, plugin state, BPM/stretch coupling |
| `ModalInputRouter.cpp`| 2,754 | Keybind/focus/cursor routing across modes |
| `WorkspaceComponent.cpp`| 1,779 | Fuzzy Palette, plugin editor windows, transport bar |
| `ClapPluginHost.cpp`  | ~1,200| Native CLAP GUI hosting, editor lifecycle |
| `StftStretcher.cpp`   | ~800  | BPM-change stretch/fit + STFT pre-roll |

**Hotspot analysis**: `ProjectState.cpp` is the god-object hub mediating undo, metronome, plugin state, and BPM/stretch coupling. `ModalInputRouter.cpp` is the second hub handling focus/cursor across modal transitions.

---

## 3. Subsystem Communication Diagrams

### 3.1 Input & Command Pipeline

```
WorkspaceComponent
    → ModalInputRouter (keybind routing)
        → ProjectState (undo stack, plugin state, metronome)
            → UndoStack (command encapsulation)
                → AudioEngine (parameter updates)
                    → EngineTelemetry (RT logging)
```

**Key coupling**: `ProjectState` is the single source of truth for:
- Undo stack state
- Metronome enabled/count-in
- Plugin editor attached state
- BPM ↔ stretch durationTicks coupling

**Risk**: Small changes to `ProjectState` can ripple across undo, metronome, plugin hosting, and transport. The `SetBpm` → `durationTicks` cached inverse is an implicit cross-boundary invariant that trips tests under Clang 20's RTSan.

---

### 3.2 RT Audio Boundary

```
AudioEngine
    → SpscQueue (single-producer, single-consumer)
        → TransportClock (time anchoring)
            → EngineTelemetry (lock-free counters)
                → TrashQ (reclamation of freed buffers)
```

**Key mechanisms**:
- **Atomic plan swaps**: The audio thread reads a plan snapshot; the UI thread submits a new plan atomically.
- **TrashQ reclamation**: Deferred buffer frees to avoid lock contention during RT.
- **EngineTelemetry**: Lock-free ring buffer for RT-safe diagnostics (avoids mutex in the audio loop).

**Coupling trap**: The `SpscQueue` is lock-free but depends on the `TransportClock` being set at sample-accurate intervals. If the clock drifts (e.g., during BPM changes), the queue underflows/overflows, causing audible clicks or xruns.

---

### 3.3 Out-of-Process Plugin Sandbox & X11 GUI Bridge

```
+----------------------+     +----------------------+
|  leeos_daw (UI)      |     | leeos_plugin_host    |
|  X11 display :0      |↔AF_UNIX↔|  X11 display :0      |
|  (child X11 window)  |     |  (sandboxed process) |
+----------------------+     +----------------------+
         ↑                           ↑
         |  memfd                   |  SCM_RIGHTS fd
         |  SYS_futex               | CLAP_GUI_CHILD_WINDOW
         |  EWMH atoms              |  CLAP_WINDOW_API_X11
```

**Key mechanisms**:
- **AF_UNIX socket** for control messages (OpenEditor, SetEditorBounds, SetEditorAttached)
- **memfd** bundles for transferring plugin data (preserves file metadata)
- **SCM_RIGHTS** fd passing for shared memory (X11 window handles, CLAP component pointers)
- **SYS_futex** for synchronized window state (always-on-top, transient-parent)
- **EWMH atoms** for window management (NET_WM_WINDOW_TYPE, NETWM_STATE)

**Coupling trap**: ~150 LOC of duplicated X11 EWMH code exists in both `leeos_daw` and `leeos_plugin_host`. Any X11 version mismatch (e.g., X Server 1.20 vs 1.22) breaks the `setAlwaysOnTop` / transient-parent hint pipeline, causing editors to float off-screen or get stuck.

---

### 3.4 Unified Models

- **`PianoRollClip`**: SSOT (Single Source of Truth) for piano-roll data, shared between UI and engine via shared memory.
- **Playlist BPM/stretch**: The playlist's BPM track couples to the stretch algorithm's `durationTicks`; a change in one must update the other.
- **`src/main.cpp` AppImage helper resolution**: Canonicalizes the executable path to find `$APPDIR/usr/bin/` for plugin host resolution (fixes the "Worker executable not runnable" bug).

---

## 4. Coupling Matrix & 4 Root-Cause Traps

| Trap # | Area                     | Description                                                                                     | Evidence |
|--------|--------------------------|--------------------------------------------------------------------------------------------------|----------|
| **1**  | God-object hubs          | `ProjectState` and `ModalInputRouter` are hubs with ~50+ cross-cutting concerns. Tight coupling means changes in one domain (e.g., metronome) affect others (undo, plugin state, BPM). | CI radsan failures (2026-12-31) |
| **2**  | Dual focus/cursor state  | Focus mode (Normal/Instrument/Menu) and cursor mode (arrow/text/select) are tracked independently but synced implicitly via `ModalInputRouter`. Out-of-sync states cause keybinds to target the wrong mode. | Segfaults in UI smoke tests |
| **3**  | Implicit cross-boundary invariants | `SetBpm` updates BPM but does not immediately invalidate the cached `durationTicks`. The invariant "BPM × durationTicks = beatSamples" is only checked on the next UI refresh. | Clang 20 RTSan test failures |
| **4**  | OS/X11/AppImage env coupling | Duplicated ~150-LOC X11 EWMH code in both UI and plugin host. AppImage `$APPDIR` resolution was broken (symlink resolution in `main.cpp:47-58`). | "Worker executable not runnable" bug (fixed in `d332362`) |

---

## 5. Hardening Roadmap (5 Prioritized Steps)

| Step | Target                        | Decoupling Action                                                   | Estimated Effort |
|------|-------------------------------|---------------------------------------------------------------------|------------------|
| **1**  | `ModalInputRouter` → `ProjectState` | Extract `InputContext` struct to isolate keybind routing from undo/plugin state mutations.   | 3 days |
| **2**  | `ProjectState` BPM/stretch   | Make `durationTicks` a computed property from BPM (no cached inverse). Add invariant check on every BPM change. | 2 days |
| **3**  | X11 EWMH duplication          | Extract shared X11 utility library (`libleos-x11`) used by both UI and plugin host.           | 4 days |
| **4**  | Plugin editor detach          | Decouple `SetEditorAttached` payload from X11 window state; use explicit `attached` flag instead of querying X11. | 3 days |
| **5**  | Test coverage                 | Add mock transport in `test_plugin_hosting.cpp`; add Xvfb-based UI smoke tests with explicit state assertions. | 5 days |

**Priority justification**: Steps 1-2 address the root-cause traps that trigger CI failures under Clang 20's RTSan. Step 3 eliminates the duplicated X11 coupling that causes environment-specific segfaults. Steps 4-5 are preventive for future feature work.

---

## 6. Diagram: Full System Topology (Mermaid)

```mermaid
flowchart LR
    subgraph UI ["leeos_daw (UI process)"]
        WC[WorkspaceComponent] --> MIR[ModalInputRouter] --> PS[ProjectState]
        PS --> US[UndoStack] --> AE[AudioEngine]
        PS --> M[Metronome State]
        WC --> PB[Plugin Editor Windows]
        style UI fill:#e3f2fd,stroke:#1976d2
    end

    subgraph HOST ["leeos_plugin_host (host process)"]
        OPH[OutOfProcessPluginNode] --> CPH[ClapPluginHost]
        CPH --> PNO[PluginNode] --> PEW[PluginEditorWindow]
        OPH --> PSM[PluginSandboxManager]
        style HOST fill:#fff3e0,stroke:#fb8c00
    end

    subgraph SANDBOX ["leeos_plugin_scanner (sandbox process)"]
        PSM --> TS[Transport Sandbox]
        PSM --> TL[Telemetry Logger]
        style SANDBOX fill:#f3e5f5,stroke:#8e24aa
    end

    subgraph ENGINE ["Audio Engine"]
        AE --> SQ[SpscQueue] --> TC[TransportClock]
        AE --> ET[EngineTelemetry]
        TC --> TR[TrashQ]
        style ENGINE fill:#e8f5e9,stroke:#388e3c
    end

    WC -.->|X11 shared display| SD[X11 Display :0]
    OPH -.->|AF_UNIX socket| SK[Control Socket]
    OPH -.->|memfd/SCM_RIGHTS| DF[Data Fds]
    PSM -.->|futex sync| FT[Futex]
```

---

## Appendix: Key Files & Line References

| Concern                       | File                                      | Lines       |
|-------------------------------|-------------------------------------------|-------------|
| SetEditorAttached payload     | `src/engine/PluginHostProtocol.h`         | 202-246     |
| SetEditorBounds decode        | `src/engine/PluginHostProtocol.h`         | 411-437     |
| OutOfProcess editor attached  | `src/engine/OutOfProcessPluginNode.cpp`   | 973-981, 1007 |
| ModalInputRouter keybind      | `src/ui/WorkspaceComponent.cpp`           | 887, 1572   |
| Metronome command handling    | `src/model/ProjectState.cpp`              | 2405-2418   |
| `:editor toggle` action       | `src/ui/WorkspaceComponent.cpp`           | 887         |
| AppImage exe path resolution  | `src/main.cpp`                            | 50-69       |
| SpscQueue atomic plan swap    | `src/engine/SpscQueue.h`                  | full        |
| EngineTelemetry lock-free     | `src/engine/EngineTelemetry.h`            | full        |