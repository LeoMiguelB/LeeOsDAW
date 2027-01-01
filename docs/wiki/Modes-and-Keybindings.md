# Modes & Keybindings

LeeOsDAW uses a clean, 7-mode Vim-inspired keyboard system. Look at the colored badge in the bottom-left corner of the **Statusline** to see which mode you're in at any time.

---

## The Golden Rule: `Esc` Is Your Safety Net

Pressing **`Esc`** from *any* mode always:
1. Returns you immediately to **`NORMAL`** mode.
2. Cancels any half-typed count, `Ctrl-w` or `g` prefix, visual selection, `:` command, or `/` fuzzy search.
3. Sends **All Notes Off** if you were in `PLAY` mode so a note never gets stuck.

---

## Mode State Diagram

```mermaid
stateDiagram-v2
    [*] --> NORMAL
    NORMAL --> INSERT : "i (Step / Note Entry)"
    NORMAL --> PLAY : "P / Shift+p (QWERTY Piano)"
    NORMAL --> VISUAL : "v (Block Select)"
    NORMAL --> COMMAND : ": (Ex Command Bar)"
    NORMAL --> PALETTE : "/ (Fuzzy Search)"
    NORMAL --> PICKER : "gf / :pick / :load"

    INSERT --> NORMAL : Esc
    PLAY --> NORMAL : "Esc (All Notes Off)"
    VISUAL --> NORMAL : "Esc / y / d / x / K / J / Ctrl-k / Ctrl-j / Q"
    COMMAND --> NORMAL : "Enter / Esc"
    PALETTE --> NORMAL : "Enter / Esc"
    PICKER --> NORMAL : "Enter / Esc / Ctrl-o (OS Dialog)"
```

---

## The 8 Modes at a Glance

| Mode Badge | How to Enter | What It's For |
| :---: | :---: | :--- |
| **`NORMAL`** | Default / `Esc` | Navigate all 5 panes, toggle steps/notes/clips, slice & trim Playlist clips, adjust levels/pan, mute/solo, undo/redo, paste, switch `PAT`/`SONG` mode, open overlays. |
| **`INSERT`** | `i` | Rapid entry in **Channel Rack** (toggle step & advance right), **Piano Roll** (place note & advance right by grid snap), or **Playlist** (place active Pattern clip & advance right by Playlist snap; `x` deletes clip). |
| **`PLAY`** | `P` (`Shift+p`) | Turn your computer keyboard into a 2-octave chromatic piano for the focused channel. |
| **`VISUAL`** | `v` | Select a rectangular block of steps (**Channel Rack**), notes (**Piano Roll**), or clips (**Playlist**) to yank, delete, transpose, or quantize. |
| **`COMMAND`** | `:` | Type Ex commands (`:bpm 130`, `:cliproute ins5`, `:clipgain -3.5`, `:stretch on 1.5`, `:rmsend ins1 ins5`, `:ghost toggle`, `:export! 16b`, `:w!`, `:e`). Press `Up`/`Down` to browse 64-entry command history (draft preserved). |
| **`PALETTE`** | `/` | Fuzzy-search and run any **Action**, **Plugin**, **Parameter**, or **Sample** instantaneously. |
| **`HELP`** | `F1` / `?` (NORMAL) / `:help [page]` | In-DAW centred help overlay (no separate OS window): scrollable help pages with Vim motions; closing restores the exact prior mode/focus. |
| **`PICKER`** | `gf` / `:pick` / `:load` | Neovim-style floating **Sample Picker** modal with `FUZZY` multi-token search, `TREE` browsing, live waveform/audio audition, persistent library roots, and `Ctrl-o` native OS dialog fallback. |

---

## Pane Switching (`Ctrl-w`), `g` Prefix & Transport Shortcuts

### Switching Between Docked Panes (`Ctrl-w`)
Works in **`NORMAL`** and **`VISUAL`** modes (or click any pane with the mouse):

| Keys | Action |
| :--- | :--- |
| `Ctrl-w w` | Cycle forward through all visible panes (`Browser` -> `Channel Rack` -> `Piano Roll` -> `Playlist` -> `Mixer` -> wrap) |
| `Ctrl-w h` | Move focus left to the previous visible pane |
| `Ctrl-w l` | Move focus right to the next visible pane |
| `Ctrl-w j` | Walk down the visible center stack (`Channel Rack` -> `Piano Roll?` -> `Playlist?`) |
| `Ctrl-w k` | Walk up the visible center stack (`Playlist?` -> `Piano Roll?` -> `Channel Rack`) |
| `Ctrl-w <` / `>` | Narrow / widen focused pane (or drag mouse splitter) |
| `Ctrl-w -` / `+` | Shrink / grow height of focused center-stack pane |
| `Ctrl-w =` | Equalize all pane split ratios to balanced defaults |

### Global `g` Prefix, Transport & History Shortcuts (`NORMAL` Mode)

| Keys | Action |
| :--- | :--- |
| `gp` | Toggle and focus the **Piano Roll** pane for the active channel |
| `gf` | Open the floating Neovim-style **Sample Picker** modal targeting the focused Channel Rack channel, or the focused **Playlist** track & bar when Playlist is focused |
| `gb` | Toggle and focus the docked **Browser** pane |
| `ga` | Toggle and focus the docked **Playlist** (Arrangement) pane |
| `go` | Open the native **Plugin Editor GUI** (CLAP/VST3/LV2; defaults to Attached overlay centered over the DAW; `Ctrl-Shift-d` or `:editor toggle` switches Attached ↔ Detached; `Ctrl-Esc` or close returns focus in `NORMAL` mode) |
| `gr` | **Reload** a crashed or active sandboxed plugin on the focused Channel Rack channel or Mixer FX slot from cached state |
| `gs` | Cycle timeline **Grid Snap** (`bar`, `1/2`, `1/4`, `1/8`, `1/16`, `1/32`, `1/3`, `1/6`, `none`) on the active pane |
| `gv` | Toggle **Channel Rack** Piano Roll mini-preview vs. raw step-button grid (`:stepview`) |
| `gF` | **Fill preset**: hits every **2** steps on the focused channel (same as bare `F`; use `<count>F` or `:fill` for other intervals) |
| `R` (`Shift+r`) | Prefill `:rename <ch> ` in the Command Bar for the focused channel |
| `gg` / `G` | Jump to top / bottom row of the focused pane (`<count>G` jumps to 1-based row) |
| `g<Space>` | **Seek & play** from the current cursor tick (`Playlist`, `Piano Roll`, or `Channel Rack`) |
| `Arrow keys` | Map `Left`/`Right`/`Up`/`Down` to `h`/`l`/`k`/`j` outside text-entry modals |
| `0` / `^` | Jump to **start** of row/timeline/strip/list (`0` extends count if a count is active) |
| `$` | Jump to **end** of row/timeline/strip/list (also extends selection in `VISUAL` mode) |
| `Ctrl-t` | Toggle **`PLAY`** mode (FL Studio–style QWERTY Piano) from any non-text-input mode |
| `u` | **Undo** last editing command (up to 128 history steps) |
| `Ctrl-r` | Toggle **MIDI Recording** on Channel Rack / Piano Roll / `PLAY` mode; **Redo** undone command on Mixer / Playlist / Browser |
| `/` | Open the **`PALETTE`** (Fuzzy Search) overlay |

---

## Counted Motions & Actions

In **`NORMAL`** (and **`VISUAL`**) mode, type a number (`1`–`9999`) before a supported key to repeat it. Your pending count appears in the statusline as `count: N`.

Examples:
- `4l` — Move right 4 steps (Channel Rack), 4 grid snaps (Piano Roll), or 4 bars (Playlist)
- `12k` — Move up 12 semitones (1 octave) in Piano Roll
- `2j` — Move down 2 channels/tracks (or lower mixer fader by `1.0 dB`)
- `3p` — Paste your yanked pattern, Piano Roll notes, or Playlist clips 3 times in a row
- `6=` — Boost volume by `+3.0 dB` (`6 × 0.5 dB`)
- `4[` — Pan left by `-0.20` (`4 × 0.05`)
- `3>` — Extend note length by 3 grid snaps (Piano Roll) or extend clip length by 3 bars (Playlist)

---

## `NORMAL` Mode Cheat Sheet

### Transport & Mode Entry
| Key | Action |
| :--- | :--- |
| `Space` | Play / **Stop & rewind** to `1:1:1` (sends All Notes Off, matching FL Studio) |
| `Ctrl+Space` | Play / **Pause in place** (holds playhead tick for resume; sends All Notes Off) |
| `Ctrl-t` / `P` (`Shift+p`) | Toggle / enter **`PLAY`** mode (FL Studio–style QWERTY Piano) |
| `Ctrl-r` | Toggle **MIDI Recording** (Channel Rack / Piano Roll / `PLAY`) or **Redo** (Mixer / Playlist / Browser) |
| `i` | Enter **`INSERT`** mode |
| `v` | Enter **`VISUAL`** mode (anchors at current cursor) |
| `:` | Enter **`COMMAND`** mode |
| `/` | Enter **`PALETTE`** mode (Fuzzy Search) |
| `?` | Open **`HELP`** overlay (also `F1` from any mode, `:help [page]`) |

### Pane-Aware Navigation & Editing

| Key | **Channel Rack** | **Piano Roll** | **Playlist** | **Mixer** | **Browser** | Count? |
| :--- | :--- | :--- | :--- | :--- | :--- | :---: |
| `h` / `l` | Move left / right across steps | Move left / right by grid snap (`240` ticks default) | Move left / right by Playlist snap (`1 bar` = `3840` ticks default) | Select previous / next strip (`M`, `1`..`16`) | *(no-op)* | Yes |
| `w` / `b` / `e` | Next / prev active step (fallback: 4-step beat) / end of active run | Next / prev note start (snaps pitch; fallback: bar) / note end | Next / prev clip start (fallback: bar) / clip end | `w`: +4 strips; **`b`: FX slot bypass (preserved)** | `w`/`b`: ±5 rows | Yes |
| `W` / `B` | Jump ±4 steps (1 beat) | Jump ±1 bar (`3840` ticks) | Jump ±4 bars | Jump ±4 strips | Jump ±5 rows | Yes |
| `j` / `k` | Move down / up across channels | Move pitch **down** / **up** by 1 semitone | Move down / up across Playlist tracks (`1..16`) | Nudge fader **down** (`-0.5 dB`) / **up** (`+0.5 dB`) | Move selection down / up | Yes |
| `Enter` | Toggle step (or open **Piano Roll** if row shows mini-preview) | Toggle note at cursor (including unified Channel Rack step hits) | Place / remove clip of active Pattern at cursor (uses active pattern length) | *(no-op)* | Activate / open selected directory or load sample | No |
| `x` | Clear step at cursor | Delete note **overlapping** cursor | Delete clip **overlapping** cursor | **Remove** selected FX slot (`cursor_.fxSlot`) | *(no-op)* | No |
| `b` | *(no-op)* | *(no-op)* | *(no-op)* | Toggle **bypass** on selected FX slot | *(no-op)* | No |
| `1`–`8` / `Ctrl-j` / `Ctrl-k` | *(count prefix)* | *(count prefix)* | *(count prefix)* | Select FX slot `1`–`8` / step FX slot down/up | *(count prefix)* | No |
| `J` / `K` (`Shift+j/k`) | *(no-op)* | Transpose note overlapping cursor `-1`/`+1` semitone (supports count) | *(no-op)* | **Reorder** selected FX slot down / up | *(no-op)* | Piano Roll |
| `]c` / `[c` | *(no-op)* | Switch active Piano Roll channel next / prev | *(no-op)* | *(no-op)* | *(no-op)* | No |
| `]p` / `[p` | Cycle live pattern next / prev (wraps, never creates empty patterns) | Same (global) | Same (global) | Same (global) | Same (global) | Yes |
| `gn` | Create new empty pattern in lowest free slot (undoable) | Same (global) | Same (global) | Same (global) | Same (global) | No |
| `p` | Paste yanked step block | Paste yanked Piano Roll notes | Paste yanked Playlist clips | *(no-op)* | *(no-op)* | Yes |
| `S` (`Shift+s`) | *(no-op)* | Toggle FL-style **Slide** flag on note at cursor | **Slice** clip at cursor position into two clips | *(no-op)* | *(no-op)* | No |
| `m` | Toggle **Mute** on channel | Toggle **Mute** on active channel | Toggle **Mute** on clip at cursor | Toggle **Mute** on strip | *(no-op)* | No |
| `s` | Toggle **Solo** on channel | Toggle **Solo** on active channel | *(no-op)* | Toggle **Solo** on strip | *(no-op)* | No |
| `c` | Toggle **Cut Self** on channel | *(no-op)* | *(no-op)* | *(no-op)* | *(no-op)* | No |
| `F` (`Shift+f`) / `gF` | **Fill preset**: hits every **2** steps on the focused channel (FL-style; `3F` = every 3, `4F` = every 4). Guarded on mini-preview rows (shows status hint for `Enter` / `gv`) | *(no-op)* | *(no-op)* | *(no-op)* | *(no-op)* | Yes |
| `-` / `=` (or `+`) | Nudge channel gain `±0.5 dB` | Nudge note velocity `±0.05` | *(no-op)* | Nudge strip fader `±0.5 dB` | `h`/`-`/`Backspace` ascends directory | Yes |
| `[[` / `]]` | Nudge channel pan `±0.05` (workspace-wide bracket prefix) | Nudge active channel pan `±0.05` | Nudge target pan `±0.05` | Nudge strip pan `±0.05` | Nudge target pan `±0.05` | Yes |
| `Space` / `Enter` | `Enter` toggles step (or opens Piano Roll on mini-preview) | Toggle note | Toggle clip | *(no-op)* | `Space` / single-click auditions audio; `Enter` / double-click loads or descends; `l` descends dirs | No |
| `<` / `>` | Cycle target mixer insert (`M` ↔ `I1`..`I16`) | Shrink / extend note duration by 1 grid snap | Shrink / extend clip duration by 1 Playlist snap (or **time-stretch Audio clips** when Stretch mode `T` is ON) | *(no-op)* | *(no-op)* | Piano Roll & Playlist |
| `T` / `{` / `}` | *(no-op)* | *(no-op)* | `T`: toggle **`[STRETCH]`** mode; `{` / `}`: always **stretch** Audio clip shorter / longer | *(no-op)* | *(no-op)* | `{` / `}` |

---

## `INSERT` Mode (Fast Step & Note Entry)

Press `i` from `NORMAL` mode to enter **`INSERT`** mode.

| Key | In **Channel Rack** | In **Piano Roll** |
| :--- | :--- | :--- |
| `Space` or `Enter` | Toggle step at cursor **and advance 1 step right** (wraps at pattern end) | Toggle note at cursor **and advance right 1 grid snap** (wraps at pattern end) |
| `h` / `l` | Move cursor left / right 1 step | Move cursor left / right 1 grid snap |
| `j` / `k` | Move cursor down / up 1 channel | Move pitch cursor down / up 1 semitone |
| `x` | Clear step at cursor (no advance) | Delete note at cursor (no advance) |
| `Esc` | Return to `NORMAL` mode | Return to `NORMAL` mode |

---

## `VISUAL` Mode (Block Copy, Delete, Transpose & Quantize)

Press `v` from `NORMAL` mode to drop an anchor at the current cursor position.

| Key | In **Channel Rack** | In **Piano Roll** | In **Playlist** |
| :--- | :--- | :--- | :--- |
| `[count]h` / `l` / `j` / `k` | Expand/shrink rectangular step selection | Expand/shrink time & pitch note selection | Expand/shrink track & timeline clip selection |
| `[count]w` / `b` / `e` / `W` / `B` | Extend selection by active-step token or 4-step beat | Extend selection by note token (snaps pitch) or 1 bar | Extend selection by clip token or 4 bars |
| `0` / `^` / `$` | Extend selection to start / end of row | Extend selection to start / end of pattern | Extend selection to start / end of song |
| `[count]<` / `>` | *(no-op)* | **Shorten / prolong** all highlighted notes (stays in `VISUAL`) | **Shorten / prolong** all highlighted clips (stays in `VISUAL`) |
| `[count]F` | **Fill preset** inside the selection: hits every `<count>` steps (default **2**) starting at the selection's first step, all selected channels (stays in `VISUAL`) | *(no-op)* | *(no-op)* |
| `y` | **Yank (copy)** selected steps -> `NORMAL` | **Yank (copy)** selected notes -> `NORMAL` | **Yank (copy)** selected clips -> `NORMAL` |
| `d` or `x` | **Clear** all selected steps -> `NORMAL` | **Delete** all selected notes -> `NORMAL` | **Delete** all selected clips -> `NORMAL` |
| `K` / `J` (`Shift+k/j`) | *(no-op)* | **Transpose** selection `+[count]` / `-[count]` semitones (**stays in `VISUAL`**) | *(no-op)* |
| `Ctrl-k` / `Ctrl-j` | *(no-op)* | **Transpose** selection `+12` / `-12` semitones (**stays in `VISUAL`**) | *(no-op)* |
| `[count]-` / `[count]=` | *(no-op)* | **Nudge velocity** on selected notes `±0.05 * count` (**stays in `VISUAL`**) | *(no-op)* |
| `Q` (`Shift+q`) | *(no-op)* | **Quantize** selected notes to current grid snap -> `NORMAL` | *(no-op)* |
| `Space` | Play / Stop transport | Play / Stop transport | Play / Stop transport |
| `Ctrl-w h/j/k/l/w` | Switch focused pane | Switch focused pane | Switch focused pane |
| `Esc` | Cancel selection -> `NORMAL` | Cancel selection -> `NORMAL` | Cancel selection -> `NORMAL` |

> **Tip:** Visual selections work across multiple tracks in the **Playlist** too! Select a 4-bar chorus spanning Tracks 1–4 (`v`, `3j`, `3l`, `y`), jump to Bar 17, and press `p` to drop the entire chorus back in.

---

## `PLAY` Mode (FL Studio–Style 2-Row QWERTY Piano & Live MIDI Recording)

Press **`Ctrl-t`** (from any non-text-input mode) or **`P`** (`Shift+p`) in `NORMAL` mode — or run `:qwerty` / pick `"Toggle QWERTY Piano Mode (Ctrl+T)"` in `/` — to turn your computer keyboard into a full FL Studio–style 2-row polyphonic MIDI controller for the focused channel. OS key auto-repeat is deduplicated and physical key releases dispatch immediate `NoteOff` events (via `HeldKeyTracker` + exact key-down note tracking) so sustained synth and 808 notes never hang. Pressed keys highlight in real time on the **Piano Roll** left keyboard strip, and the statusline shows `PLAY [Oct C4-E6 | Vel 100 | Chromatic | REC]`.

| Key (`PLAY` Mode) | Action |
| :--- | :--- |
| `Ctrl-t` / `Esc` | Exit `PLAY` mode, send **All Notes Off**, and finalize any in-progress recorded MIDI notes |
| `Space` / `Ctrl+Space` | Play/Stop (or Pause in place) while jamming or recording |
| `Ctrl-r` | Toggle **Live MIDI Recording** (`:midirec`) into the active channel's `PianoRollClip` (quantized to Piano Roll snap when snap != `none`; undoable) |
| `[` / `Left` and `]` / `Right` | Shift base octave down / up (`0..8`, default `4 = C4`; cleanly releases held notes first) |
| `Down` / `-` and `Up` / `=` | Step live velocity `-10` / `+10` (clamped `10..127`, default `100`) |
| `Tab` / `Shift+Tab` | Cycle **Scale Lock** preset (`Chromatic`, `Major`, `Minor`, `Harmonic Minor`, `Pentatonic Major`, `Pentatonic Minor`, `Blues`, `Dorian`, `Mixolydian`) / cycle **Root Note** (`C..B`) |

### Upper Row (Chromatic Default, Oct 4): `C5` (72) to `E6` (88)

```mermaid
flowchart LR
    subgraph UpperOctave["Upper Row — C5 (MIDI 72) to E6 (MIDI 88)"]
        direction LR
        q["q<br/>C5"]:::white --> k2["2<br/>C#5"]:::black --> w["w<br/>D5"]:::white --> k3["3<br/>D#5"]:::black --> e["e<br/>E5"]:::white --> r["r<br/>F5"]:::white --> k5["5<br/>F#5"]:::black --> t["t<br/>G5"]:::white --> k6["6<br/>G#5"]:::black --> y["y<br/>A5"]:::white --> k7["7<br/>A#5"]:::black --> u["u<br/>B5"]:::white --> i["i<br/>C6"]:::white --> k9["9<br/>C#6"]:::black --> o["o<br/>D6"]:::white --> k0["0<br/>D#6"]:::black --> p["p<br/>E6"]:::white
    end

    classDef white fill:#f6f8fa,stroke:#57606a,color:#24292f;
    classDef black fill:#24292f,stroke:#111111,color:#ffffff;
```

### Lower Row (Chromatic Default, Oct 4): `C4` (60) to `E5` (76)

```mermaid
flowchart LR
    subgraph LowerOctave["Lower Row — C4 (MIDI 60) to E5 (MIDI 76)"]
        direction LR
        z["z<br/>C4"]:::white --> s["s<br/>C#4"]:::black --> x["x<br/>D4"]:::white --> d["d<br/>D#4"]:::black --> c["c<br/>E4"]:::white --> v["v<br/>F4"]:::white --> g["g<br/>F#4"]:::black --> b["b<br/>G4"]:::white --> h["h<br/>G#4"]:::black --> n["n<br/>A4"]:::white --> j["j<br/>A#4"]:::black --> m["m<br/>B4"]:::white --> comma[",<br/>C5"]:::white --> l["l<br/>C#5"]:::black --> dot[".<br/>D5"]:::white --> semi[";<br/>D#5"]:::black --> slash["/<br/>E5"]:::white
    end

    classDef white fill:#f6f8fa,stroke:#57606a,color:#24292f;
    classDef black fill:#24292f,stroke:#111111,color:#ffffff;
```

When a **Scale Lock** preset (non-Chromatic) is active, the lower white-key row (`z x c v b n m , . /`) and upper white-key row (`q w e r t y u i o p`) map consecutively across scale degrees from `rootNote` at `baseOctave` and `baseOctave + 1`, so every keypress is guaranteed in-key.

> **Note:** Hardware MIDI keyboards work at all times—even in `NORMAL`, `INSERT`, `VISUAL`, `COMMAND`, or `PALETTE` mode.

---

## `COMMAND` Mode (`:`), `PALETTE` Mode (`/`) & `PICKER` Mode (`gf`)

### `COMMAND` Mode (Ex Command Bar)
Press `:` from `NORMAL` mode to type an Ex command in the statusline:
- **Printable keys:** Append characters (control-modified letters never leak as literal text)
- **`Ctrl-v` / `Ctrl-Shift-v` / `Shift-Insert`:** Paste from the OS clipboard (decodes `file://` URIs, strips newlines, auto-quotes spaced paths after a trailing space)
- **`Ctrl-w` / `Ctrl-u`:** Delete previous word / clear entire prompt line
- **`Backspace`:** Delete last character
- **`Enter`:** Execute command and return to `NORMAL` (errors show in red in the statusline)
- **`Esc`:** Cancel and return to `NORMAL`

See every command in **[Ex Commands Reference](Ex-Commands-Reference.md)**.

### `PALETTE` Mode (Keyboard-Centric Selector Window)
Opened by pressing **`/`** (general mode) or **`a`** (Mixer FX / Channel Rack Instrument picker):
- Context title header shows the active target (`Command & Plugin Selector`, `Select FX Plugin -> Insert N`, or `Select Instrument -> Ch N`).
- **`Tab` / `Shift+Tab`:** Cycle filter tabs (`All` -> `Effects` -> `Instruments` -> `Actions`) when opened in general mode.
- **`Ctrl-j` / `Ctrl-k` / `Ctrl-n` / `Ctrl-p` / `Up` / `Down`:** Move selection by one row.
- **`Ctrl-d` / `Ctrl-u`:** Scroll by half a page (mouse wheel also scrolls).
- Right-aligned shortcut/format pills (`[Space]`, `[ga]`, `[CLAP]`, `[VST3]`, `[LV2]`) and a footer keybind legend are shown on every screen.
- When no plugins exist in Effects-only or Instruments-only mode, displays `"No plugins found — run :paths or :scan! to add plugin folders"`.
Press `/` from `NORMAL` mode to fuzzy-search Actions, Plugins, Parameters, and Samples:
- **Printable keys:** Filter matches in real time
- **`Ctrl-v` / `Ctrl-Shift-v` / `Shift-Insert`:** Paste clipboard text into the query
- **`Ctrl-w` / `Ctrl-u`:** Delete previous word / clear query
- **`Backspace`:** Delete last query character
- **`Enter`:** Execute the selected match (`param:` entries open `COMMAND` mode prefilled with `:param <ch> 0 <paramName> `).
- **Mouse support:** Hover highlights a match row and left-click activates it immediately.
- **Statusline feedback:** Displays the live `/ <fuzzyQuery>` query in `PALETTE` mode and any pending `showcmd` operator prefix (`g`, `Ctrl-w`, `]`, `[`) in `NORMAL` mode.
- **Expanded actions:** Includes Playlist toggle, Pattern/Song mode toggle, New Pattern (`gn`), Clone Active Pattern (`:patclone`), Next/Prev live Pattern (`]p`/`[p`), Recording toggle, and WAV export prefill.
- **`Esc`:** Close overlay and return to `NORMAL`

### `PICKER` Mode (Floating Neovim-Style Sample Picker)
Press **`gf`**, run `:pick` / `:samples`, or run `:load` with no path argument to open the floating Sample Picker modal (defaults to **`TREE`** mode when no library roots are configured and the index is empty):
- **`Tab`:** Toggle between **`FUZZY`** mode (recursive multi-token search across persistent library roots) and **`TREE`** mode (directory hierarchy navigation)
- **`Space`:** Types a literal space in `FUZZY` mode (for multi-token queries like `snare tight`); auditions the selected sample in `TREE` mode when the inline `/` filter is inactive
- **`Ctrl-Space`:** Audition the highlighted sample in *any* mode without overwriting the target channel (2 ms fade-out on stop/replace, live waveform playhead)
- **`Ctrl-a`:** Toggle Auto-Audition on/off when moving selection
- **`Ctrl-j` / `Ctrl-k` / `Ctrl-n` / `Ctrl-p` / `↑` / `↓` / Mouse Wheel:** Navigate and scroll results (`j`/`k`, `l` descends dirs / auditions audio files, `Enter` loads, `h`/`-` parent, `0`/`$`, `/` filter in `TREE` mode)
- **`Ctrl-0`..`Ctrl-9`:** Switch root scope (`[0] All`, `[1..9]` saved roots in `browser_roots.json`)
- **`Ctrl-b`:** Bookmark the current `TREE` folder as a library root, or open the OS folder dialog
- **`Ctrl-o`:** Open the non-blocking native OS file dialog fallback
- **`Ctrl-v` / `Ctrl-Shift-v` / `Shift-Insert`:** Paste a file or directory path to jump straight to it (or paste text into the query)
- **`Ctrl-w` / `Ctrl-u`:** Delete previous word / clear query or filter
- **`Enter` / `Ctrl-Enter` / `Shift-Enter`:**
  - **Channel target:** Load into target channel & close / load & stay open / create a new channel named from the file stem & load.
  - **Playlist target (`gf` from focused Playlist):** Drop Audio clip at cursor routed to `Master` & close / drop clip, advance to next track & stay open / drop clip on next track & close.
- **Playlist Mouse Drag-to-Move:** Drag any clip (`4 px` threshold) to move it across tracks and snapped bars with grab-offset preservation and undoable `cmd::MovePlaylistClip`; pure clicking a clip selects it without deleting.
- **`Esc`:** Clear inline `TREE` filter first, or close the modal and stop audition

---

**Navigation:** [Wiki Home](Home.md) | [Getting Started](Getting-Started.md) | [Piano Roll](Piano-Roll.md) | [Playlist & Stretch](Playlist-and-Stretch.md) | [Plugins & Workflow](Plugins-and-Workflow.md) | [Recording & Export](Recording-and-Export.md) | [Ex Commands Reference](Ex-Commands-Reference.md) | [Mixer & Signal Flow](Mixer-and-Signal-Flow.md)

## `HELP` Mode (In-DAW Help Overlay)

Press `F1` (from any mode), `?` in `NORMAL` mode, or run `:help [page]` (1-based page number). Help opens as a centred overlay inside the DAW window — no separate OS window — with every line of the page reachable by scrolling. Pages come from `src/ui/help_pages/*.md` (embedded at build time).

| Key | Action |
| :--- | :--- |
| `j` / `k`, `Up` / `Down` | Scroll by one line (counts supported, e.g. `5j`) |
| `Ctrl-d` / `Ctrl-u` | Half-page down / up |
| `gg` / `G` | Top / bottom |
| `h` / `l`, `[` / `]` | Previous / next help page |
| Mouse wheel | Scroll by line |
| `q` / `Esc` / `F1` | Close; restores the exact mode/focus active before opening |

While `HELP` is open it swallows all keys — nothing leaks to the panes underneath.

## `PATHS` Mode & Unified Directory Picker

```mermaid
flowchart LR
    Trigger[":paths / Browser Paths btn / Palette"] --> PM["PATHS Mode (3 Tabs)"]
    PM -->|"a / Enter"| DP["Unified Directory Picker (Tree)"]
    DP -->|"Enter on ./ or Space / Ctrl-Enter"| Confirm["Confirmed Directory"]
    DP -->|"Ctrl-o"| OS["Native OS Folder Dialog"]
    OS --> Confirm
    Confirm --> PM
```

- **Paths Manager (`PATHS` mode)**:
  - `Tab` / `Shift+Tab` / `1` / `2` / `3`: switch between `[1] Plugin Paths`, `[2] Sample Roots`, and `[3] Recordings & Export`.
  - `j` / `k` / `0` / `$`: navigate rows.
  - Tab 1 (`Plugin Paths`): `Space` toggle enabled, `a` add via Directory Picker, `d`/`x` remove custom, `s`/`Enter` scan all enabled, `S` scan highlighted, `B` view/clear quarantined plugin blacklist.
  - Tab 2 (`Sample Roots`): `a` add, `d`/`x` remove, `r` re-index library, `Enter` open in Browser.
  - Tab 3 (`Recordings & Export`): `a`/`Enter` change folder via Directory Picker, `d`/`x`/`Backspace` reset to default.
  - `Esc`: return to `NORMAL` mode (or exit the Blacklist sub-view first).
- **Unified Directory Picker (`DirectorySelect` mode)**:
  - `j` / `k` / `0` / `$`: navigate rows (`../`, `./`, sorted subdirectories).
  - `l` or `Enter` on a subdirectory: descend into it.
  - `h` / `-` / `Backspace`: ascend to parent.
  - `Enter` on `./`, or `Space` / `Ctrl-Enter` on any row: confirm directory.
  - `/` inline filter, `Ctrl-v` paste path, `Ctrl-1..9` root jumps, `Ctrl-o` native OS folder dialog fallback.

## 10. Universal Zoom, Coarse Jumps, Mixer Shortcuts & Playlist Grab

- **Keyboard Zoom (`Playlist` & `Piano Roll`, Normal & Visual)**:
  - `zi` / `Ctrl-=` / `Ctrl-+`: zoom in
  - `zo` / `Ctrl--`: zoom out
  - `z0` / `Ctrl-0`: reset default zoom (`8` bars in Playlist, `1` bar in Piano Roll)
  - `zf`: fit full song / pattern range
  - `zz`: center viewport on cursor
  - Pending `z` is shown in the statusline `showcmd` buffer.
- **Snap-Change Cursor Re-Snapping**: changing grid snap via `gs` or `:snap` to any non-`none` division rounds `playlistTick` / `noteTick` to the nearest grid line `((tick + S/2) / S) * S` and updates any active Visual selection endpoint. Switching *to* `none` preserves the exact cursor tick.
- **Mid-Tier & Half-Page Jumps (Normal & Visual, counted)**:
  - `H` / `L`: `±1 bar` (`Playlist`), `±1 beat` (`Piano Roll`), `±16 steps` (`Channel Rack`)
  - `Ctrl-d` / `Ctrl-u`: `±1 octave` (`Piano Roll`), half-page scroll (`Browser`, `Channel Rack` up to 32 channels, `Sample Picker` in both Fuzzy & Tree modes — query clear is now `Ctrl-x`), `±6.0 dB` coarse fader (`Mixer`)
  - `g`-prefix in Visual mode: `gs` cycles grid snap and `gg` jumps to top while keeping Visual active.
- **Mixer Counts & Extreme Shortcuts (`Mixer`, Normal)**:
  - **Direct FX slot selection moved to `g1`–`g8`** so Vim numeric counts (`20j`, `12k`, `20]]`) accumulate unobstructed.
  - `r`: reset fader to `0.0 dB`; `M`: drop fader to `-60.0 dB` (`-inf`).
  - `<` / `>`: coarse pan `±0.25` (counted); `C`: center pan (`0.0`).
- **Interactive `GRAB` Mode (`PlaylistGrab`)**:
  - `t`: Grab-Stretch Audio clip right edge
  - `r`: Grab-Resize right edge (`T` flips Trim ↔ Stretch live on Audio clips)
  - `M`: Grab-Move clip across tracks & timeline
  - Any Vim motion (`h`/`l`, `H`/`L`, `w`/`b`/`e`, `W`/`B`, `0`/`^`/`$`, plus `j`/`k`/`gg`/`G` in Move) + `gs` updates the clip live with a statusline readout (`[GRAB STRETCH 1.25x · 2.0b]`, `[GRAB MOVE Trk N · Bar B]`). `Enter` commits as 1 atomic undo step; `Esc` cleanly rolls back clip & cursor without polluting undo/redo history.


### 2D Pointer Expression Controller (`PLAY` mode)

Inside `PLAY` mode, LeeOsDAW supports an optional 2D pointer expression controller driven by relative mouse/trackpad movement. Because `PLAY` mode is an explicit modal performance state, `Esc` always guarantees immediate release of pointer capture and restores normal OS cursor control (alongside All Notes Off).

- **`Ctrl+E`**: Toggle 2D Expression Capture on/off (only inside `PLAY` mode).
- **`Ctrl+L`**: Toggle release mode between `SPRING` (returns to neutral center on release) and `LATCH` (holds last position).
- **`Esc`**: Immediately releases pointer capture and exits `PLAY` mode.

The normalized 2D space `(X, Y)` spans `[-1, +1]` centered at `(0, 0)`:

- **Vertical (`Y`, near `X = 0`)**: Volume / Expression (`0 dB` unity at center, boost up to `+6 dB` upward, smooth attenuation downward with mute only at the extreme bottom).
- **Horizontal (`X`, near `Y = 0`)**: Axis B (selectable secondary target, audible while `Y` stays near center).
- **Diagonal (`|X|` and `|Y|` outside the cardinal deadzone)**: Axis C (emergent third parameter that stays at `0` on pure cardinal sweeps and blooms smoothly in diagonal zones).

> **Known OS Limitation — Palm Rejection:** Laptop operating systems commonly enable "Disable touchpad while typing", suppressing trackpad movement for ~200–500 ms after letter keypresses. Expression sweeps are therefore best performed after triggering/sustaining playback or with an external mouse (which is unaffected).
