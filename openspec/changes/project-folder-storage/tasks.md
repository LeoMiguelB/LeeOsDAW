# Tasks: Project Folder Storage

## 1. Implementation

- [x] Bump `ProjectSerializer::kCurrentSchemaVersion` to `3`.
- [x] Add folder-resolution helpers to `ProjectSerializer`:
  - `resolveProjectFilePath(path, forSave)`
  - `projectFolderForFile(projectFilePath)`
  - `ensureProjectSubfolders(folder)`
  - `resolveSamplePath(projectFolder, storedPath)`
- [x] Update `ProjectSerializer::saveToFile` to ensure subfolders (`samples/`, `recordings/`, `exports/`, `backups/`), copy external media into `samples/` with duplicate handling, and serialize relative sample paths.
- [x] Update `ProjectSerializer::loadFromFile` to resolve folder paths (directory or `.leeos` file), resolve relative `samplePath` values against the project folder, and emit warnings for missing media.
- [x] Update `ProjectState::saveToFile` / `loadFromFile` to store the resolved `.leeos` path in `currentProjectPath_` and warn on missing samples for channels and audio clips.
- [x] Update `PathsManagerModel::resolvedExportDir` to default to `<projectFolder>/exports` when no global override is configured.

## 2. Verification (written for CI; do not run locally)

- [x] Unit test: save/load round-trip in a project folder creates subfolders and writes relative paths.
- [x] Unit test: move project folder to a new location and reload keeps sample references valid.
- [x] Unit test: legacy single-file v2 load still works.
- [x] Unit test: missing media on load emits warning.
- [x] Unit test: `PathsManagerModel::resolvedExportDir` resolves to `<projectFolder>/exports`.

## 3. Documentation

- [x] Update `docs/wiki/` page(s) describing project storage.
- [x] Update task-based docs (`docs/index.md`, `docs/keywords.md`, `docs/workflows/`) if applicable.
