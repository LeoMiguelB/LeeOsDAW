# Tasks: Song Export Progress Screen

- [x] Create OpenSpec proposal, design, and task list.
- [x] Add `ExportProgress`, `ExportResult::cancelled`, and progress/cancel seam to `OfflineExporter`.
- [x] Add async export lifecycle (`startExportAsync`, `pollExport`, `cancelExport`, `exportSnapshot`) to `ProjectState`.
- [x] Create `ExportProgressOverlay` and register in `CMakeLists.txt`.
- [x] Wire `ExportProgressOverlay`, `pollExport()`, and `Esc` cancel into `WorkspaceComponent`.
- [x] Add headless unit tests for progress determinism & mid-render cancel, plus UI smoke test.
- [x] Update `docs/wiki/`, `docs/workflows/`, `docs/index.md`, `docs/keywords.md`, and `README.md`.
- [ ] Commit, push branch, open PR referencing #34, and comment OpenSpec link on #34.
