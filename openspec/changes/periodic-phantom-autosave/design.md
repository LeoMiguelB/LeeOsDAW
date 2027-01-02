# Design: Configurable Periodic Phantom Auto-Save (#51)

## Architecture & Data Flow

```mermaid
flowchart LR
    Timer["WorkspaceComponent::timerCallback() (30 Hz, message thread)"] --> Poll["ProjectState::pollAutoSave()"]
    Poll --> Busy{"isRecording() || isExporting()?"}
    Busy -- "Yes" --> Defer["Return Deferred (keep dirty)"]
    Busy -- "No" --> Due{"enabled && dirty && elapsed >= interval?"}
    Due -- "No" --> Skip["Return Skipped"]
    Due -- "Yes" --> Ser["refreshPluginStateCaches() + captureSnapshot()"]
    Ser --> Write["ProjectSerializer::saveToFile(snapshot, autosaves/<name>.leeos)"]
    Write --> Prune["AutoSaveController::pruneOldSnapshots()"]
    Prune --> Clean["lastAutoSavedRevision_ = stateRevision_"]
```

All logic executes strictly on the UI/message thread (or directly in headless unit/integration tests). **Zero** files in `src/engine/` are modified, and **zero** heap allocations, locks, or file I/O occur on the real-time audio thread.

## Target Files & Public Symbols

### 1. New Pure Model: `src/model/AutoSaveController.h` / `src/model/AutoSaveController.cpp`

Compiled into `leeos_engine` (no GUI or audio-device dependencies).

```cpp
namespace leeos
{

struct AutoSaveConfig
{
    bool enabled = true;
    int intervalSeconds = 60;
    int maxSnapshots = 10;
};

struct AutoSaveEntry
{
    std::filesystem::path path;
    std::string filename;
    int64_t mtimeEpochSeconds = 0;
    uintmax_t sizeBytes = 0;
};

enum class AutoSaveTickResult : uint8_t
{
    Disabled,
    Clean,
    DeferredBusy,
    NotDue,
    Due
};

class AutoSaveController
{
public:
    using ClockNowFn = std::function<int64_t()>; // monotonic seconds

    static constexpr int kDefaultIntervalSeconds = 60;
    static constexpr int kMinIntervalSeconds = 5;
    static constexpr int kMaxIntervalSeconds = 3600;
    static constexpr int kDefaultMaxSnapshots = 10;
    static constexpr int kMinMaxSnapshots = 1;
    static constexpr int kMaxMaxSnapshots = 100;

    explicit AutoSaveController(std::filesystem::path configJsonPath = {},
                                std::filesystem::path autosavesDir = {},
                                ClockNowFn clockNow = {});

    void configure(std::filesystem::path configJsonPath,
                   std::filesystem::path autosavesDir);
    void setClockForTest(ClockNowFn clockNow);

    bool loadConfigFromDisk();
    bool saveConfigToDisk() const;

    const AutoSaveConfig& config() const noexcept { return config_; }
    const std::filesystem::path& configJsonPath() const noexcept { return configJsonPath_; }
    const std::filesystem::path& autosavesDir() const noexcept { return autosavesDir_; }

    bool setEnabled(bool enabled, bool persist = true);
    bool setIntervalSeconds(int seconds, bool persist = true);
    bool setMaxSnapshots(int maxSnapshots, bool persist = true);

    AutoSaveTickResult evaluateTick(bool isDirty, bool isBusy) noexcept;
    void markSnapshotWritten() noexcept;
    void resetTimer() noexcept;

    std::filesystem::path makeSnapshotPath(const std::string& currentProjectPath,
                                           int64_t wallEpochSeconds) const;
    int pruneOldSnapshots() const;
    std::vector<AutoSaveEntry> listSnapshots() const;

    static std::string sanitizeProjectStem(const std::string& currentProjectPath);
    static std::string formatUtcTimestamp(int64_t wallEpochSeconds);

private:
    int64_t nowSeconds() const noexcept;

    std::filesystem::path configJsonPath_;
    std::filesystem::path autosavesDir_;
    ClockNowFn clockNow_;
    AutoSaveConfig config_{};
    int64_t lastCheckBaselineSeconds_ = 0;
    bool timerInitialized_ = false;
};

} // namespace leeos
```

Notes:
- `configJsonPath_` holds `<configDir>/autosave.json` with JSON schema `{"version": 1, "enabled": true, "intervalSeconds": 60, "maxSnapshots": 10}`.
- `makeSnapshotPath()` appends a numeric suffix (`-2`, `-3`, ...) if a file with the same timestamp already exists in `autosavesDir_`, preventing collisions when multiple snapshots fire within the same second.
- `pruneOldSnapshots()` inspects regular `.leeos` files in `autosavesDir_`, sorts oldest-first by `(mtime, filename)`, and removes files until `count <= config_.maxSnapshots`.
- `listSnapshots()` returns regular `.leeos` files sorted newest-first by `(mtime, filename)`.

### 2. Commands: `src/model/ProjectCommand.h`

Add under `namespace cmd` and append to the `ProjectCommand` variant:
- `cmd::SetAutoSaveEnabled { bool enabled = true; };`
- `cmd::SetAutoSaveInterval { int seconds = 60; };`
- `cmd::ShowAutoSaveStatus {};`
- `cmd::ListAutoSaves {};`
- `cmd::RecoverAutoSave { int index = 1; };` (1-based index into newest-first snapshot list)

### 3. Ex-Command Parsing: `src/model/CommandParser.cpp`

Parse `:autosave` (case-insensitive subcommands):
- `:autosave` or `:autosave status` -> `cmd::ShowAutoSaveStatus{}`
- `:autosave on` / `:autosave enable` -> `cmd::SetAutoSaveEnabled{true}`
- `:autosave off` / `:autosave disable` -> `cmd::SetAutoSaveEnabled{false}`
- `:autosave interval <sec>` -> validate integer in `[5, 3600]`, return `cmd::SetAutoSaveInterval{sec}`
- `:autosave list` -> `cmd::ListAutoSaves{}`
- `:autosave recover` -> `cmd::RecoverAutoSave{1}`
- `:autosave recover <index>` -> validate integer `>= 1`, return `cmd::RecoverAutoSave{index}`
- Any other form -> usage error: `"Usage: :autosave [on|off|interval <sec>|status|list|recover [index]]"`

### 4. Integration: `src/model/ProjectState.h` / `src/model/ProjectState.cpp`

- Add members:
  - `AutoSaveController autoSave_;`
  - `uint64_t stateRevision_ = 0;`
  - `uint64_t lastAutoSavedRevision_ = 0;`
- Add public methods:
  - `void configureAutoSave(const std::filesystem::path& configJsonPath, const std::filesystem::path& autosavesDir);`
  - `AutoSaveController& autoSaveController() noexcept;`
  - `const AutoSaveController& autoSaveController() const noexcept;`
  - `bool isDirtySinceAutoSave() const noexcept { return stateRevision_ != lastAutoSavedRevision_; }`
  - `bool pollAutoSave();` (returns `true` if a snapshot was written)
  - `bool writeAutoSaveSnapshot(std::string* outPath = nullptr, std::string* outError = nullptr);`
- Mark `cmd::SetAutoSaveEnabled`, `cmd::SetAutoSaveInterval`, `cmd::ShowAutoSaveStatus`, `cmd::ListAutoSaves`, and `cmd::RecoverAutoSave` as non-undoable in `ProjectState::isUndoableCommand()`.
- Revision bumping:
  - Increment `stateRevision_` when `isUndoableCommand(cmd)` runs, and inside `undo()`, `redo()`, `deleteChannel()`, `cloneChannel()`, `moveChannel()`, `createNewPattern()`, and `stopRecordingAndImportClip()`.
  - Reset `lastAutoSavedRevision_ = stateRevision_` on successful `loadFromFile()`.
  - For manual `saveToFile()`, reset `lastAutoSavedRevision_ = stateRevision_` (pending user confirmation in Approvals below).
  - Never update `currentProjectPath_` during `writeAutoSaveSnapshot()`.
- Recovery behavior for `cmd::RecoverAutoSave`:
  - Call `autoSave_.listSnapshots()`; if empty or `index > size()`, set `lastError_` and return.
  - Load snapshot via `loadFromFile(entry.path.string())`.
  - Pending approval: clear `currentProjectPath_` after loading a recovered snapshot so a subsequent `:w` prompts Save As instead of overwriting the autosave file in `autosaves/`.

### 5. Application & Timer Wiring

- `src/main.cpp`: right after `pathsJsonPath` initialization (~line 180), call:
  ```cpp
  state_.configureAutoSave(
      std::filesystem::path(configDir.getChildFile("autosave.json").getFullPathName().toStdString()),
      std::filesystem::path(configDir.getChildFile("autosaves").getFullPathName().toStdString()));
  ```
- `src/ui/WorkspaceComponent.cpp`: in `timerCallback()` (~line 1762, 30 Hz message thread), add:
  ```cpp
  state_.pollAutoSave();
  ```
- `CMakeLists.txt`: add `src/model/AutoSaveController.cpp` to `leeos_engine` and `tests/test_autosave.cpp` to `leeos_tests`.

## Thread & Ownership Boundaries

| Operation | Thread | Notes |
|---|---|---|
| `AudioEngine::processBlock()` | Real-time audio thread | Untouched; zero locks, zero heap allocations, zero file I/O. |
| `isRecording()` / `isExporting()` | Read from message thread | Reads existing atomics (`exportActive_`, recorder active state). |
| `pollAutoSave()`, `writeAutoSaveSnapshot()`, pruning, config save/load | UI / message thread | Only executes JSON serialize + file I/O when dirty, not busy, and interval elapsed. |

## Verification Strategy

- **Unit tests (`tests/test_autosave.cpp`):**
  - Default config (`enabled=true`, `intervalSeconds=60`, `maxSnapshots=10`).
  - Config JSON persistence round-trip (`saveConfigToDisk()` / `loadConfigFromDisk()`), invalid/missing JSON fallback to defaults.
  - Injectable clock seam: verify `NotDue` before interval, `Due` at/after interval, `Disabled` when off, `Clean` when not dirty, `DeferredBusy` when busy.
  - `sanitizeProjectStem()` and `makeSnapshotPath()` for saved paths, untitled (empty) paths, and same-second collision suffixes.
  - `pruneOldSnapshots()` retains newest `maxSnapshots` `.leeos` files and ignores non-`.leeos` files.
  - `CommandParser::parse()` coverage for all `:autosave` subcommands and invalid arguments.
- **Headless integration tests (`tests/test_autosave.cpp`):**
  - Construct `AudioEngine` + `SampleLoader` + `ProjectState` with temp dir; mutate state, advance fake clock past interval, call `pollAutoSave()`:
    - Verify `.leeos` snapshot written to `autosaves/`, deserializes via `ProjectSerializer::loadFromFile()`, and preserves project edits.
    - Verify `currentProjectPath_` is unchanged for both saved and untitled projects.
    - Verify subsequent `pollAutoSave()` with no new edits skips writing.
    - Verify `:autosave off` stops writes, `:autosave on` resumes writes, `:autosave interval 15` updates cadence and persists across a fresh `ProjectState` instance.
    - Verify deferral when recording or exporting is active, and write resumes after clearing.
    - Verify rolling retention prunes oldest snapshots beyond cap (default 10).
    - Verify `:autosave list` and `:autosave recover 1` load the expected snapshot cleanly with no popup request.
- **CI sanitizers:** existing `radsan`, `asan-ubsan`, and `tsan` CI suites cover RT-safety and memory/thread safety. No local builds or test runs in this stage.

## Reference Patterns

- Pure model & config persistence: `src/model/PathsManagerModel.h:76-155`, `src/model/PathsManagerModel.cpp:160-250` (JSON config alongside `paths.json`, directory creation, defaults fallback).
- Project serialization: `src/model/ProjectSerializer.h:27-39`, `src/model/ProjectSerializer.cpp:572-601` (`juce::File::replaceWithText` atomic write).
- Command variants & Ex-commands: `src/model/ProjectCommand.h:1003-1020`, `src/model/CommandParser.cpp:965-990` (`:metronome` / `:countin` exemplar).
- State command dispatch & dirty/undo hook: `src/model/ProjectState.cpp:312-380`, `src/model/ProjectState.cpp:421-445`, `src/model/ProjectState.cpp:4463-4493`.
- App config directory initialization: `src/main.cpp:147-183`.
- Message-thread periodic polling: `src/ui/WorkspaceComponent.cpp:1754-1765`.
- Test harness exemplar: `tests/test_paths_manager.cpp`, `tests/test_engine_and_state.cpp`.

## Edge Cases & Early-Return Paths

- `autosavesDir_` or `configJsonPath_` empty (e.g., default-constructed headless `ProjectState` in existing tests): `pollAutoSave()` returns `false` immediately without touching the filesystem.
- `currentProjectPath_` empty (untitled project): snapshot filename uses `untitled-<timestamp>.leeos`.
- Unreadable/corrupt `autosave.json`: fall back safely to defaults (`enabled=true`, `intervalSeconds=60`, `maxSnapshots=10`).
- Two snapshots written in the same wall-clock second: `makeSnapshotPath()` appends `-2`, `-3`, ... so no snapshot overwrites another.
- Non-`.leeos` files placed manually inside `autosaves/`: ignored by both `listSnapshots()` and `pruneOldSnapshots()`.
- `isRecording()` or `isExporting()` true when interval expires: returns `DeferredBusy`, keeps `stateRevision_ != lastAutoSavedRevision_`, retries on the next eligible poll after busy clears.
- `:autosave recover` with empty `autosaves/` or out-of-bounds index: sets `lastError_` and leaves current project state intact.
- Real-time audio engine (`AudioEngine::processBlock`, including `activePlan == nullptr` early-return paths): **N/A** — untouched by this change.

## Approvals & Open Questions

1. **Snapshot recovery & `currentProjectPath_`:** When the user runs `:autosave recover [index]`, should `currentProjectPath_` be **cleared** (recommended, so a subsequent `:w` prompts Save As and never overwrites the rolling autosave snapshot in `autosaves/`) or set to the snapshot path?
2. **Manual save interaction with dirty-gating:** When the user manually saves via `:w`, should `lastAutoSavedRevision_` also reset to `stateRevision_` (recommended, avoiding a redundant autosave snapshot immediately after an explicit save)?
3. **Minimum allowed interval:** Plan uses `[5, 3600]` seconds (default `60`). Confirm whether a lower minimum (e.g., `1` second) or different maximum is preferred.
4. **Retention cap configurability:** Default cap is `10` rolling snapshots (persisted in `autosave.json`). Confirm whether Ex-command `:autosave max <n>` is desired now or out of scope for #51.
5. **Base branch:** Worktree branch `t3/stage-1-51-phantom-auto-save` was created from `5a7f5c8` (which is ahead of `main` `6710a0c`? Wait: `git log` showed `5a7f5c8` on `t3/stage-1-51-phantom-auto-save`, `t3/stage-1-50-exit-confirmation-prompt`, `t3/stage-1-49-count-in-downbeat-capture`). Confirm target PR base branch is `main` and whether this branch should be rebased/created from `main` before implementation.
