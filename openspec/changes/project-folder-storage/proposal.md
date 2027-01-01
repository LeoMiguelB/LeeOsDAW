# Proposal: Project Folder Storage

## Why

Today a LeeOsDAW project is a single `.leeos` JSON file (`schemaVersion = 2`, with v1 migration on load).
Samples are referenced by raw absolute path strings, recordings and exports fall back to global `paths.json` directories (`recordingsDir` / `exportDir`), and there is no per-project home for recorded takes, imported samples, bounces, backups/autosaves, or plugin state.
Moving a project directory or sharing it with another machine breaks sample references.

Issue: #35 (related: #34 export progress screen).

## Spike: Layout Options Compared

| Option | Pros | Cons | Verdict |
| --- | --- | --- | --- |
| **Folder-per-project with subfolders** | Human-readable, git/backup friendly, atomic file writes for individual assets, works cleanly with streaming/recording without re-archiving, trivial move/rename, zero decompression cost on load. | Not a single file on disk when dragging in a file manager. | **Chosen** |
| Zip container | Single file to share. | Expensive to rewrite on every save/record, cannot easily stream live audio recordings into the archive, poor git/diff behavior, corruption risks entire project. | Rejected |
| Sidecar media dir next to `.leeos` | Minimal change to `.leeos` path. | Easy to orphan the sidecar dir when moving/renaming the `.leeos` file; mixes multiple projects in one parent folder. | Rejected |

## Decisions

1. **Entry point**: Keep `<ProjectName>.leeos` (JSON) inside `<ProjectName>/`.
   - Default project folder layout:
     ```text
     <ProjectName>/
       project.leeos        # or <ProjectName>.leeos (manifest JSON, schemaVersion = 3)
       samples/             # copied-in imported samples
       recordings/          # recorded audio takes
       exports/             # bounced mixes / stems (aligns with #34)
       backups/             # autosaves / backup snapshots (reserved)
     ```
   - `ProjectSerializer` writes `project.leeos` when given a directory path (or `<dir>/<stem>.leeos` if a `.leeos` file path inside that folder is given).
   - Actually, keeping **both** readable:
     - If `:w /path/to/MySong` (a directory or path without `.leeos` extension): treated as a project folder; creates `MySong/`, subfolders (`samples/`, `recordings/`, `exports/`, `backups/`), and writes `MySong/MySong.leeos` (or `MySong/project.leeos` if it already exists).
     - If `:w /path/to/MySong/MySong.leeos` (a `.leeos` file path): writes to that file and ensures sibling subfolders (`samples/`, `recordings/`, `exports/`, `backups/`) exist inside its parent folder.
     - On `:e /path/to/MySong` (folder): resolves `project.leeos` first, otherwise the first `*.leeos` file inside the folder.
     - On `:e /path/to/legacy.leeos` (single file): still loads cleanly (v1/v2 backward compatible).
2. **Media storage (copy-in vs reference-in-place)**:
   - On save into a project folder, any existing channel/clip `samplePath` is resolved and **copied into `samples/`** (unless it is already inside the project folder's `samples/` or `recordings/`).
   - Serialized `samplePath` inside `project.leeos` is stored **relative to the project folder** (e.g., `samples/kick.wav` or `recordings/take1.wav`).
   - Duplicate filenames in `samples/` are handled deterministically: if destination exists with the same file size and content (or same canonical path), reuse it; otherwise append `_1`, `_2`, ... before the extension.
   - Missing source files during save are left as-is (not copied) and reported in `warnings`.
3. **Load and relink / missing media**:
   - When loading from a project folder (or single file), relative `samplePath` values are resolved against the project folder (`parent_path()`).
   - Absolute legacy `samplePath` values continue to work as-is.
   - Missing resolved media produces explicit warnings in `DeserializeResult::warnings` (and `ProjectState::lastStatusMessage_`).
4. **PathsManager integration**:
   - `resolvedRecordingsDir(currentProjectPath)` points to `<projectFolder>/recordings`.
   - `resolvedExportDir(currentProjectPath, browserDir)` points to `<projectFolder>/exports` when a project path is set and no global override is configured.
5. **Migration path (v1/v2 -> v3)**:
   - `schemaVersion` bumps from `2` to `3` (additive, backward compatible).
   - Existing v1 and v2 single `.leeos` files still load without error.
   - Re-saving a legacy v1/v2 file inside a folder upgrades it to v3 with relative media paths.
   - **What breaks**: nothing for existing single-file readers; external tools assuming `samplePath` is always absolute will need to resolve relative paths against the `.leeos` file's parent directory.
6. **`:w` / `:e` and native dialogs**:
   - Native Save/Open dialogs continue to work with `*.leeos` files; saving via dialog ensures the project folder subfolders exist and uses the new folder layout.

## What Changes

- `src/model/ProjectSerializer.h` / `.cpp`:
  - Bump `kCurrentSchemaVersion` to `3`.
  - Add folder-resolution helpers (`resolveProjectFilePath`, `projectFolderForFile`, `ensureProjectSubfolders`, `copyMediaIntoProject`, `resolveSamplePath`).
  - Save copies existing external sample files into `samples/` (with deterministic dedupe) and writes relative paths.
  - Load resolves relative paths against the `.leeos` parent folder and warns on missing media.
- `src/model/ProjectState.cpp`:
  - Resolve relative `samplePath` on load (and warn on missing samples).
  - Track `currentProjectPath_` as the resolved `.leeos` file path.
- `src/model/PathsManagerModel.cpp`:
  - `resolvedExportDir` returns `<projectFolder>/exports` when no global `exportDir_` override is set.
- `tests/test_engine_and_state.cpp`:
  - Round-trip save/load in a project folder.
  - Move-folder-then-reload keeps samples intact.
  - Legacy single-file load still works.
  - Missing media produces warnings.
- Documentation:
  - Update `docs/wiki/` and task-based docs (`docs/index.md`, `docs/keywords.md`, `docs/workflows/`).

## Non-Goals

- Full autosave/backup daemon (folder `backups/` is created and reserved for a follow-up ticket).
- Interactive missing-media relink dialog UI (warnings are emitted; relink UI is a follow-up).
- Rewriting plugin binary state outside base64 JSON in this ticket.
