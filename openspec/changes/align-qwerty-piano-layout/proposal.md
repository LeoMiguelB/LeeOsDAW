# Proposal: Align DAW QWERTY Piano Layout with Plugin Layout

## Problem
LeeOsDAW's built-in QWERTY Piano (`PLAY` mode, `Ctrl+T` / `P` / `:qwerty`) uses a 2-row FL-style chromatic mapping (`Z` row lower octave, `Q` row upper octave). Plugins with typing-keyboard views (Chopper, Drummer) use a single piano-row layout (`A S D F G H J K L ;` white keys, `W E T Y U O P` black keys, `Z`/`X` octave down/up). Switching between the DAW and plugins causes muscle-memory conflicts.

## Scope
- Change chromatic mapping in `QwertyPianoConfig::mapKeyToMidiNote` to the plugin piano-row layout (`A`=0 .. `;`=16).
- Add `Z` / `X` octave down / up in `PLAY` mode when in `Chromatic` scale mode, while keeping existing `[` / `]` / `Left` / `Right` octave bindings in all modes and keeping scale-locked presets on their existing two-row layout.
- Update `QwertyPianoConfig::formatStatusBadge` to compute the chromatic range from `'a'` to `';'` (`C4-E5` at default octave 4).
- Update docs (`docs/wiki/Modes-and-Keybindings.md`, `docs/workflows/navigate-and-customize.md`, `docs/keywords.md`, `src/ui/help_pages/03_keyboard_shortcuts.md`).
- Update deterministic unit tests in `tests/test_vim_router.cpp`.

## Out of Scope
- Changing plugin keyboard mappings (Chopper, Drummer).
- Changing scale-locked key rows.
- Running local builds/tests (CI executes them).

## Reference
- GitHub Issue: #37
