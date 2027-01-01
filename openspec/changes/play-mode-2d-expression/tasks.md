# Tasks: Add 2D Pointer Expression Controller to PLAY Mode

- [x] Explore codebase and Issue #46 requirements
- [x] Create OpenSpec change artifacts (`proposal.md`, `design.md`, `specs/`, `tasks.md`)
- [ ] Add pure header-only `src/model/ExpressionController.h`
- [ ] Wire `ExpressionController` state and Ex-commands into `ProjectCommand.h`, `ModalInputRouter.{h,cpp}`, and `CommandParser.cpp`
- [ ] Add `AudioCommandType::SetExpressionState` and smoothed RT-safe expression application in `AudioTypes.h` and `AudioEngine.{h,cpp}`
- [ ] Add compact `ExpressionHudOverlay` and statusline/workspace integration in `src/ui/` and register in `CMakeLists.txt`
- [ ] Write unit and headless audio integration tests in `tests/test_expression_controller.cpp` and register in `CMakeLists.txt`
- [ ] Update BOTH `docs/wiki/` and task-based docs (`docs/index.md`, `docs/keywords.md`, `docs/workflows/`), including OS palm-rejection limitation
- [ ] Commit, push, open PR referencing #46, and update issue with OpenSpec change reference
