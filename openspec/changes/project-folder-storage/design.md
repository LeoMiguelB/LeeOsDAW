# Design: Project Folder Storage

## Folder Layout

```mermaid
flowchart TD
    Root["MySong/ (project folder)"]
    Root --> Manifest["project.leeos (JSON, schemaVersion = 3)"]
    Root --> Samples["samples/ (copied-in imported media)"]
    Root --> Recordings["recordings/ (recorded takes)"]
    Root --> Exports["exports/ (bounced mixes and stems)"]
    Root --> Backups["backups/ (reserved for autosaves)"]
```

## Save & Load Flow

```mermaid
sequenceDiagram
    participant Caller as ProjectState / CLI / Test
    participant Ser as ProjectSerializer
    participant FS as Filesystem

    Caller->>Ser: saveToFile(snapshot, path)
    Ser->>Ser: resolveProjectFilePath(path, /*forSave=*/true)
    Ser->>FS: ensureProjectSubfolders(folder)
    loop For each channel & audio clip with samplePath
        Ser->>FS: copyMediaIntoProject(samplePath, folder/samples)
        Ser->>Ser: rewrite samplePath relative to folder
    end
    Ser->>FS: replaceWithText(folder/project.leeos, json)
    Ser-->>Caller: SerializeResult{ok, warnings}

    Caller->>Ser: loadFromFile(path)
    Ser->>Ser: resolveProjectFilePath(path, /*forSave=*/false)
    Ser->>FS: read json
    loop For each channel & audio clip with relative samplePath
        Ser->>Ser: resolve against folder
    end
    Ser-->>Caller: DeserializeResult{snapshot, warnings}
```

## Unit-Test Seams & Headless Boundaries

- `ProjectSerializer` pure helpers take `std::filesystem::path` and operate solely on the filesystem + `ProjectSnapshot`, requiring zero audio/MIDI/GUI setup.
- `PathsManagerModel::resolvedRecordingsDir` / `resolvedExportDir` are pure path resolvers.
- `ProjectState::saveToFile` / `loadFromFile` are directly testable headlessly (and via `HeadlessSessionRunner`).
- All tests use `std::filesystem::temp_directory_path()` isolated directories and clean up after themselves.

## Media Copy & Duplicate Handling

- If `samplePath` is empty: skip.
- If `samplePath` is relative: resolve against `projectFolder` before checking existence.
- If resolved path does not exist: keep original string, append `"Missing sample: <path>"` to `warnings`.
- If resolved path is already inside `projectFolder` (e.g. `samples/` or `recordings/`): convert to relative path using `lexically_relative(projectFolder)`, do not copy.
- Otherwise copy into `projectFolder/samples/<filename>`:
  - If destination does not exist: copy it.
  - If destination exists and has equal byte size: reuse it (avoid duplicating identical media).
  - If destination exists with different size: append `_1`, `_2`, ... before extension until free or matching size.
  - Use generic forward-slash string (`generic_string()`) in JSON for cross-platform portability.

## Backward Compatibility

- Loading a v1 or v2 single `.leeos` file works without migration failure.
- Absolute `samplePath` strings remain valid if they exist on disk.
- Relative `samplePath` strings resolve against `projectFile.parent_path()`.
- When `currentProjectPath` is a `.leeos` file, `PathsManagerModel::resolvedRecordingsDir` uses `parent_path() / "recordings"` and `resolvedExportDir` uses `parent_path() / "exports"` (unless global overrides are set in `paths.json`).
