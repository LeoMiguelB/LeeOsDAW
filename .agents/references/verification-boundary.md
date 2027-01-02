# LeeOsDAW Verification Boundary & Subsystem Usability Checklist

Canonical reference defining what automated CI verification must catch versus what remains permanently human-only, plus a mechanical subsystem checklist so low-thinking models can draft and audit usability contracts without guessing.

## 1. Verification Boundary

### Automated in CI (Required — Never Defer to Human)

All builds and automated tests remain **CI-only** (do not build or run tests locally unless explicitly required by the task or user). CI runs on Linux with `xvfb` + `openbox` + `ccache` + sanitizers, which covers all quantifiable usability contracts:

- **Timing & latency contracts:** Exact sample/tick alignment on transport transitions (e.g., downbeat after count-in), live monitoring onset (`<= 1` audio block), loop-boundary wrap, and offline export tail length.
- **Audio sanity contracts:** Rendered buffers are non-silent when audio is expected, peak magnitude `<= 1.0` (no unintended clipping), no DC offset, and no single-sample click/pop discontinuities at start, stop, or loop boundaries.
- **Real UI focus & layout contracts:** Focus round-trips (opening and closing modals or plugin editors, then verifying keyboard input still reaches the expected pane/mode), valid offscreen rendering (`paintEntireComponent`), UTF-8 text handling, and non-overlapping layout bounds.
- **State-machine & feature-boundary contracts:** Interactions across transport states (`stopped`, `count-in`, `playing`, `recording`, `exporting`), early-return paths (such as `activePlan == nullptr`), and cancellation (`Esc` / cancel button returning cleanly to the prior state).

### Permanently Human-Only (Do Not Attempt to Automate)

Agents must **never** claim to have verified items in this list. When a change touches one of these areas, provide a concise Human Smoke Script (Section 4) in the PR body and flag it for manual verification using a CI-built AppImage (`install-main-build`):

- **Real-time physical feel & OS audio hardware latency:** Playability, groove, and round-trip latency with a physical MIDI controller or QWERTY keyboard over ALSA, JACK, or PipeWire.
- **Third-party VST3/CLAP plugin host quirks:** Real vendor plugin windowing, OS focus stealing, DPI scaling, and non-standard offline bounce behaviour.
- **Subjective ergonomics, visual polish, and timbre:** Whether a workflow feels fast and intuitive to a musician, whether visual hierarchy looks clean at a glance, or whether synthesized audio (such as metronome clicks) sounds pleasant.

---

## 2. Subsystem Usability Invariants (Mechanical Lookup Table)

During Stage 1 (planning / Pre-Implementation Gate), identify every subsystem touched by the ticket and pull the matching invariants below verbatim into the spec and test plan. Mark any genuinely inapplicable invariant `N/A` with a one-line reason.

### A. Transport, Recording & Live MIDI

- **Downbeat alignment:** Injecting a MIDI `NoteOn` at the exact downbeat sample after count-in records the note within the specified tolerance (default `<= 1` audio block) of beat 1.
- **Live monitoring onset:** Live MIDI or QWERTY input produces audible output within `<= 1` audio block in every armed state (stopped, count-in, playing, recording).
- **Count-in handoff:** Live input played during count-in is heard and does not drop, stick, or corrupt beat 1 recording.
- **Loop & stop boundaries:** Notes held across a loop wrap or transport stop receive clean `NoteOff`s with no stuck notes.

### B. Audio Engine, DSP & Offline Export

- **Early-return & idle paths:** Smoothers, meters, and expression state still advance when `activePlan == nullptr` or transport is stopped.
- **Audio sanity:** Rendered audio is non-silent (when signal is expected), peak `<= 1.0`, no NaN/Inf, no DC offset, and no boundary click/pop.
- **Offline bounce lifecycle:** Offline export enables non-realtime mode (`setNonRealtime(true)`) before restoring plugin state, renders deterministic output, and cleanly restores realtime state on completion or cancellation.
- **Real-time thread safety:** Zero heap allocations and zero locks on the audio thread (verified by code audit and `radsan` / `tsan` CI runs).

### C. UI Panes, Overlays, Focus & Plugin Windows

- **Focus round-trip:** Opening and closing any modal, overlay, or plugin editor window returns keyboard focus to the expected pane/mode (e.g., PLAY mode QWERTY notes still fire).
- **Real event & layout bounds:** Interactive widgets stay within parent bounds, do not unintentionally overlap sibling controls, and handle real `KeyPress` / `MouseEvent` dispatch cleanly.
- **Rendering & text:** Offscreen `paintEntireComponent` succeeds cleanly; non-ASCII / UTF-8 labels render without corruption or clipping.
- **Cancellation & escape:** Dismissing an overlay or cancelling an async UI operation (`Esc` or cancel control) leaves UI focus and project state consistent.

### D. Modal Keybindings & Ex-Commands

- **Mode transitions:** Entering and exiting Normal, PLAY, Visual, and Command (`:`) modes leaves no stale modifier or pending key state.
- **Mouse / Vim parity:** Equivalent mouse gestures and Vim keybindings emit identical `ProjectCommand` effects.
- **Invalid input handling:** Unknown Ex-commands or out-of-range arguments fail gracefully without mutating project state.

### E. Project State, Persistence & Undo/Redo

- **Save / reload round-trip:** Saving and reloading a project reproduces identical model state and audio output (including schema version handling).
- **Undo / redo symmetry:** Undoing a user action restores the exact prior state; redoing reapplies it cleanly without side effects.

---

## 3. Low-Thinking Model Operating Protocol

1. **Stage 1 (Pre-Implementation Gate / Spec):**
   - Look up every affected subsystem in Section 2 and copy the applicable invariants verbatim into the gate or OpenSpec design.
   - Check Section 1 (Permanently Human-Only). If any item applies, draft a 3–5 step Human Smoke Script using Section 4; otherwise write `NONE`.
   - Stop for user sign-off on `feat`, `ui`, `spike`, `poc`, or any novel UX nuance not covered by Section 2. This keeps human Stage 1 review to a quick check of edge cases rather than writing the spec from scratch.
2. **Stage 2 (Implementation & Pre-PR Audit):**
   - Implement every Stage 1 invariant as an automated CI test (do not run builds/tests locally unless explicitly required).
   - Fill out the Usability & Verification Boundary Audit table in `.agents/skills/preflight-audit/SKILL.md` Part 2.
   - If Human-Only items apply, include the Human Smoke Script in the PR description and mark the PR as awaiting human smoke verification before merge.

---

## 4. Human-Only Smoke Script Template

Include this block in the PR body whenever a change touches a Permanently Human-Only area:

```markdown
### Human Smoke Check (Not Verifiable by CI)

- **Boundary reason:** <e.g., Real-time MIDI feel on ALSA/JACK | Third-party VST3 focus | Subjective UI ergonomics>
- **Steps (3–5 max):**
  1. <Concrete setup / launch action>
  2. <Exact user input or gesture>
  3. <Expected feel, timing, sound, or visual result>
```
