---
title: Keyword Index
description: Fast single-keyword lookup mapping controls, synonyms, shortcuts, and Ex commands to the exact help page.
keywords: [index, search, glossary, lookup, keyword, shortcut, command]
---

# Keyword Index

Remember a single word? Use `Ctrl+F` (or grep) on this page to jump directly to the workflow guide and exact control.

---

| Keyword | Control / Command | Guide |
| :--- | :--- | :--- |
| `0` / `^` / `$` / `beginning` / `end` | Jump to start or end of row, timeline, strip, or list (`0` extends active count; `^` always jumps to start) | [Navigate & Manage Workspace](workflows/navigate-and-customize.md) |
| `16b` / `dither` | 16-bit PCM WAV export with TPDF dithering | [Record & Export](workflows/record-and-export.md) |
| `32f` / `float` | 32-bit IEEE float WAV export | [Record & Export](workflows/record-and-export.md) |
| `808` | Choke overlapping hits (`Cut Self`) & pitch glides (`Slide`) | [Make a Beat](workflows/make-a-beat.md), [Write Melodies & Slides](workflows/write-melodies-and-slides.md) |
| `add` / `delch` / `clonech` / `movech` | `:add [name]`, `:delch [ch]`, `:clonech [ch]`, `:movech <from> <to>` — channel lifecycle across all patterns | [Make a Beat](workflows/make-a-beat.md) |
| `arm` | `:arm ins1..ins16` / `:arm off` — arm mixer insert for recording | [Record & Export](workflows/record-and-export.md) |
| `arrange` / `arrangement` | Song Playlist timeline (`ga`, `:playlist`, `Ctrl-t`) | [Arrange a Song](workflows/arrange-a-song.md) |
| `audio clip` | `:clip audio <trk> <bar> <path> [master\|ins]` (defaults to `master`), OS/Browser drag-and-drop, or `gf` in Playlist | [Arrange a Song](workflows/arrange-a-song.md) |
| `drag and drop` / `drop audio` | Drop `.wav`/`.aiff`/`.flac`/`.ogg` from OS or Browser (`gb`) onto **Playlist** (stacks tracks) or **Channel Rack** (replace/append row) | [Arrange a Song](workflows/arrange-a-song.md), [Make a Beat](workflows/make-a-beat.md) |
| `move clip` / `drag clip` | Mouse-drag existing Playlist clips (`4 px` threshold, grab-offset preserved, undoable `cmd::MovePlaylistClip`) | [Arrange a Song](workflows/arrange-a-song.md) |
| `cliproute` / `clipgain` / `stretch` / `fit` | `:cliproute [clipId] <master\|ins>`, `:clipgain [clipId] <-60..+12>`, `:stretch [clipId] <on\|off> [ratio] [semi] [origBpm]`, `:fit <bars>`, Playlist `T` (`[STRETCH]`), `{`/`}`, right-edge drag | [Arrange a Song](workflows/arrange-a-song.md), [Time-Stretch & Pitch-Shift](workflows/time-stretch-and-pitch.md) |
| `word motion` / `w` / `b` / `e` / `W` / `B` | Counted musical-token (`w`/`b`/`e`) and grid-chunk (`W`/`B`) motions across panes in `NORMAL`/`VISUAL` (Mixer bare `b` stays FX bypass) | [Modes & Keybindings](wiki/Modes-and-Keybindings.md), [Arrange a Song](workflows/arrange-a-song.md) |
| `automation` / `auto` / `pan auto` / `fade` | `:auto [pan] <track> <bar> <bars> <target> <start> <end>`, interactive breakpoint drag/add/delete, Mixer right-click **Create Automation Clip** | [Arrange a Song](workflows/arrange-a-song.md) |
| `bounce` / `export` / `render` / `progress` | `:export [path] [32f\|16b]` / `:export! [32f\|16b]` (async progress screen, `Esc` to cancel) | [Record & Export](workflows/record-and-export.md) |
| `bpm` / `tempo` | `:bpm <20..999>` or drag Transport BPM | [Make a Beat](workflows/make-a-beat.md), [Time-Stretch & Pitch-Shift](workflows/time-stretch-and-pitch.md) |
| `bpm lock` / `origBpm` | `:stretch <id> on 1.0 0 <origBpm>` | [Time-Stretch & Pitch-Shift](workflows/time-stretch-and-pitch.md) |
| `browser` | `gb` or `:browser [dir]` | [Navigate & Manage Workspace](workflows/navigate-and-customize.md) |
| `bus` / `submix` / `group` | `:route ins1 ins5` | [Mix, Route & Sidechain](workflows/mix-and-route.md) |
| `bypass` | `:bypass <strip> <slot>` | [Use & Recover Plugins](workflows/use-plugins.md) |
| `choke` / `cutself` / `cut self` | `c`, `C` button, or `:cutself <ch> [on\|off\|toggle]` | [Make a Beat](workflows/make-a-beat.md) |
| `help` / `F1` / `?` | Open formatted, wrapping Markdown help overlay; scroll rendered rows with counted `j`/`k`, `Ctrl-d`/`Ctrl-u`, `gg`/`G`, mouse wheel, or change pages with `h`/`l`; `:help [page]` | [Navigate & Manage Workspace](workflows/navigate-and-customize.md), [Modes & Keybindings](wiki/Modes-and-Keybindings.md) |
| `chord` | Place overlapping notes at the same tick in Piano Roll | [Write Melodies & Slides](workflows/write-melodies-and-slides.md) |
| `clap` / `vst3` / `lv2` | Scan & host plugins (`:scan`, `:plugin`, `:fx`) | [Use & Recover Plugins](workflows/use-plugins.md) |
| `clip` | `:clip pat` / `:clip audio`, `Enter` in Playlist | [Arrange a Song](workflows/arrange-a-song.md) |
| `copy` / `yank` / `paste` / `drag and copy` | `v` select -> `y` yank -> `[count]p` paste | [Make a Beat](workflows/make-a-beat.md), [Write Melodies & Slides](workflows/write-melodies-and-slides.md), [Arrange a Song](workflows/arrange-a-song.md) |
| `count` | Prefix a number before motions/actions (`4l`, `3p`, `12k`) | [Navigate & Manage Workspace](workflows/navigate-and-customize.md) |
| `crash` / `recover` / `reload` | `gr` or `:reload [target [slot]]` | [Use & Recover Plugins](workflows/use-plugins.md) |
| `cycle` / `feedback` | Automatic DAG loop rejection on `:route`, `:send`, `:sidechain` | [Mix, Route & Sidechain](workflows/mix-and-route.md) |
| `clearpr` | `:clearpr [<ch>]`, `/` → **Clear Piano Roll**, or Channel Rack context menu — clears unified notes, step hits & slides (undoable) | [Write Melodies & Slides](workflows/write-melodies-and-slides.md) |
| `delete` / `clear` | `x` (single item), `v` -> `d`/`x` (block), `:fill clear` / `:clearpr [<ch>]` (unified channel clear) | [Make a Beat](workflows/make-a-beat.md), [Write Melodies & Slides](workflows/write-melodies-and-slides.md) |
| `duck` / `sidechain` | `:sidechain <insU> <insV>` (zero-bleed key input) | [Mix, Route & Sidechain](workflows/mix-and-route.md) |
| `duplicate` / `repeat` | `v` -> `y` -> `3p` | [Make a Beat](workflows/make-a-beat.md), [Arrange a Song](workflows/arrange-a-song.md) |
| `editor` / `gui` / `window` / `attach` / `detach` | `go` opens native CLAP/VST3/LV2 GUI in Attached overlay mode (`Ctrl-Shift-d` or `:editor <attach\|detach\|toggle>` switches Attached ↔ Detached; `Ctrl-Esc` closes); click a main-window pane to restore PLAY input while leaving editor open | [Use & Recover Plugins](workflows/use-plugins.md), [Navigate & Manage Workspace](workflows/navigate-and-customize.md) |
| `esc` / `cancel` / `stuck note` | `Esc` — return to `NORMAL`, All Notes Off | [Navigate & Manage Workspace](workflows/navigate-and-customize.md) |
| `exit pane` / `close pane` / `hide pane` | `gp` / `ga` / `gb` (hide) or `Ctrl-w w/h/j/k/l` (leave focus) | [Navigate & Manage Workspace](workflows/navigate-and-customize.md) |
| `insert plugin` / `decent sampler` | `/` Fuzzy Palette, `:plugin <ch> <query>`, or `:fx <strip> <query>` | [Use & Recover Plugins](workflows/use-plugins.md) |
| `fader` / `volume` / `gain` | `-`/`=`, Mixer `j`/`k`, drag fader, `:vol <target> <dB>` | [Mix, Route & Sidechain](workflows/mix-and-route.md) |
| `fill` / `fillsteps` / `preset` | `F` (every 2 steps), `<count>F`, FL-exact right-click menu (2/4/8), `/` palette (2/4/8 + Clear), or `:fill [<ch>] <every> [<offset>] [add\|toggle]` | [Make a Beat](workflows/make-a-beat.md) |
| `fuzzy` / `search` / `palette` | `/` — search Actions, Plugins, Parameters, Samples | [Navigate & Manage Workspace](workflows/navigate-and-customize.md) |
| `fx` / `effect` / `insert fx` / `fx picker` | Empty FX slot click, right-click **Add FX Plugin...**, Mixer `a`/`Enter` (**Effects** picker with `CLAP`/`VST3`/`LV2` badges), `/` palette, or `:fx <insN\|master> <query>` | [Mix, Route & Sidechain](workflows/mix-and-route.md), [Use & Recover Plugins](workflows/use-plugins.md) |
| `glide` / `portamento` / `slide` | `S` (`Shift+s`) on overlapping note in Piano Roll | [Write Melodies & Slides](workflows/write-melodies-and-slides.md) |
| `grid` / `snap` | `gs` or `:snap [pr\|pl] <val>` | [Write Melodies & Slides](workflows/write-melodies-and-slides.md) |
| `half-time` / `stretch` | `:stretch <clipId> on <ratio> [semi] [origBpm]` | [Time-Stretch & Pitch-Shift](workflows/time-stretch-and-pitch.md) |
| `natural duration` / `1x stretch` | Resize Playlist Audio clip to rounded natural source-segment length; resets stretch ratio to `1.0x` while preserving pitch offset | [Time-Stretch & Pitch-Shift](workflows/time-stretch-and-pitch.md), [Playlist & Stretch Reference](wiki/Playlist-and-Stretch.md) |
| `insert mode` / `step entry` | `i` -> `Space`/`Enter` toggles & advances | [Make a Beat](workflows/make-a-beat.md), [Write Melodies & Slides](workflows/write-melodies-and-slides.md) |
| `instrument` / `synth` | `:plugin <ch> <query>` | [Use & Recover Plugins](workflows/use-plugins.md) |
| `length` / `duration` / `resize` / `prolong` / `shorten` | `<` / `>` (also bulk resize in `VISUAL` mode) | [Write Melodies & Slides](workflows/write-melodies-and-slides.md), [Arrange a Song](workflows/arrange-a-song.md) |
| `load` / `sample` | `gf` picker, `:load [ch] [path]` (WAV, AIFF, FLAC, OGG); `:load!` opens the OS dialog | [Make a Beat](workflows/make-a-beat.md) |
| `picker` / `pick` / `gf` / `find sample` | `gf`, `:pick [ch\|os]`, `:samples` — floating Sample Picker (`FUZZY` / `TREE`), context-aware for **Channel Rack** and **Playlist** | [Make a Beat](workflows/make-a-beat.md), [Arrange a Song](workflows/arrange-a-song.md), [Navigate & Manage Workspace](workflows/navigate-and-customize.md) |
| `audition` / `preview` / `waveform` | Picker preview (`Ctrl-Space`, `Space` in `TREE`, `Ctrl-a`) + 64-bin normalized waveforms inside async Playlist Audio clips | [Make a Beat](workflows/make-a-beat.md), [Arrange a Song](workflows/arrange-a-song.md) |
| `roots` / `library` / `bookmark` | `:roots [list\|add <dir>\|rm <n>]`, `Ctrl-b`, `Ctrl-0..9` in the picker | [Navigate & Manage Workspace](workflows/navigate-and-customize.md) |
| `paste` / `clipboard` / `ctrl-v` | `Ctrl-v` / `Ctrl-Shift-v` / `Shift-Insert` in `COMMAND`, `PALETTE`, `PICKER`; `Ctrl-u` clear, `Ctrl-w` delete word | [Navigate & Manage Workspace](workflows/navigate-and-customize.md), [Make a Beat](workflows/make-a-beat.md) |
| `file dialog` / `os dialog` / `file explorer` | `Ctrl-o` in the picker, `:load!`, `:pick os` | [Make a Beat](workflows/make-a-beat.md) |
| `new channel from sample` | `Shift-Enter` in the picker | [Make a Beat](workflows/make-a-beat.md) |
| `logs` / `diagnostics` | `~/.local/share/LeeOsDAW/logs/leeosdaw.log` & `crash.log` | [Plugins & Workflow](wiki/Plugins-and-Workflow.md) |
| `loop` / `steps` / `pattern length` | `:steps <n>` | [Make a Beat](workflows/make-a-beat.md) |
| `midi` / `qwerty` / `play mode` / `scale lock` / `midirec` / `count-in` | Hardware MIDI always live; `Ctrl-t` / `P` / `:qwerty` toggles plugin-aligned QWERTY piano (`A`–`;` white, `W E T Y U O P` black, `Z`/`X` or `[`/`]` oct, `-`/`=` vel, `Tab`/`Shift+Tab` scale/root, `Ctrl-r`/`:midirec` live MIDI record into Piano Roll); early count-in notes stay audition-only, while downbeat hits inside the final 240-tick (1/16th) pickup window snap to the start tick; click the main window to restore PLAY input from an open plugin editor | [Navigate & Manage Workspace](workflows/navigate-and-customize.md), [Record & Export](workflows/record-and-export.md), [Modes & Keybindings](wiki/Modes-and-Keybindings.md) |
| `mini-preview` / `stepview` | `gv` or `:stepview` | [Make a Beat](workflows/make-a-beat.md) |
| `mixer` / `strip` | `Ctrl-w l` to focus Mixer, `h`/`l` switch strips | [Mix, Route & Sidechain](workflows/mix-and-route.md) |
| `mode` / `pat` / `song` | `:mode pat\|song` or `/` Palette `Toggle Pattern / Song Mode` | [Arrange a Song](workflows/arrange-a-song.md) |
| `mute` | `m` (channel, clip, or mixer strip) | [Mix, Route & Sidechain](workflows/mix-and-route.md), [Arrange a Song](workflows/arrange-a-song.md) |
| `ghost` / `ghost notes` | `gG` or `:ghost [on\|off\|toggle]` — toggle non-editable Piano Roll ghost notes from other channels | [Write Melodies & Slides](workflows/write-melodies-and-slides.md) |
| `history` / `command history` | `Up` / `Down` in `COMMAND` mode (`:` bar, 64-entry cap, draft preservation) | [Navigate & Manage Workspace](workflows/navigate-and-customize.md) |
| `rmsend` / `remove send` | `:rmsend <insU> <insV\|master>` — undoable send/route removal with sole-Master guard | [Mix, Route & Sidechain](workflows/mix-and-route.md) |
| `open` / `save` / `project` | `:w [path]` / `:w!` / `:e [path]` / `:e!` (DAW-managed project folder with `project.leeos` schema v3 + `samples/`, `recordings/`, `exports/`, `backups/`; legacy single-file `.leeos` v1/v2 still load) | [Navigate & Manage Workspace](workflows/navigate-and-customize.md) |
| `autosave` / `backup` / `recover` | `:autosave [on\|off\|interval <sec>\|status\|list\|recover [index]]` (non-destructive rolling snapshots in `<configDir>/autosaves/`, default ON / 60s / cap 10, no startup popup) | [Navigate & Manage Workspace](workflows/navigate-and-customize.md) |
| `pan` / `stereo` | `[[` / `]]`, Mixer pan bar drag (`Alt+click`/double-click resets to center), or `:pan <target> <-1.0..1.0>` | [Mix, Route & Sidechain](workflows/mix-and-route.md) |
| `pane` / `focus` / `split` | `Ctrl-w h/j/k/l/w`, `Ctrl-w < > + - =` | [Navigate & Manage Workspace](workflows/navigate-and-customize.md) |
| `param` / `knob` / `automate param` | `:param <target> <slot> <nameOrIdx> <0..1>` | [Use & Recover Plugins](workflows/use-plugins.md) |
| `pattern` / `patclone` / `patdel` / `patrename` | `]p`/`[p`, `gn`, Transport Bar click/wheel/right-click menu, `:pat <1..64> [name]`, `:patclone`, `:patdel`, `:patrename` | [Arrange a Song](workflows/arrange-a-song.md) |
| `pause` / `stop` / `play` | `Space` (stop & rewind) vs `Ctrl+Space` (pause in place) | [Navigate & Manage Workspace](workflows/navigate-and-customize.md) |
| `pdc` / `latency` / `delay comp` | Automatic multi-path PDC across routes, sends, sidechain | [Mix, Route & Sidechain](workflows/mix-and-route.md) |
| `piano roll` / `pr` | `gp` or `:pr` | [Write Melodies & Slides](workflows/write-melodies-and-slides.md) |
| `pitch` / `semitones` | `:pitch [<ch>] <-48..48>` (sampler), `:stretch <id> on 1.0 <semi>` (audio), or `K`/`J`/`Ctrl-k`/`Ctrl-j` (notes) | [Make a Beat](workflows/make-a-beat.md), [Time-Stretch & Pitch-Shift](workflows/time-stretch-and-pitch.md), [Write Melodies & Slides](workflows/write-melodies-and-slides.md) |
| `playlist` | `ga` or `:playlist` | [Arrange a Song](workflows/arrange-a-song.md) |
| `pre` / `post` / `send` | `:send <insU> <dest> <gainDb> [pre\|post]` | [Mix, Route & Sidechain](workflows/mix-and-route.md) |
| `quantize` | `Q` (`Shift+q`) in Piano Roll `VISUAL` mode | [Write Melodies & Slides](workflows/write-melodies-and-slides.md) |
| `quit` / `exit` / `force quit` / `save and quit` / `unsaved changes` / `dirty` | `:q` / `:quit` (prompts if dirty `*`), `:q!` / `:quit!` (discard), `:wq` (save & quit) | [Navigate & Manage Workspace](workflows/navigate-and-customize.md) |
| `record` / `rec` / `take` | `:rec [path]` (audio take onto Playlist); `Ctrl-r` / `:midirec` (live MIDI record into Piano Roll; early count-in notes remain audition-only, final 240-tick pickup window snaps to the downbeat) | [Record & Export](workflows/record-and-export.md), [Navigate & Manage Workspace](workflows/navigate-and-customize.md) |
| `redo` / `undo` | `u` (undo) / `Ctrl-r` (redo on Mixer/Playlist/Browser, or `/` Palette `Redo`), 128 steps | [Navigate & Manage Workspace](workflows/navigate-and-customize.md) |
| `remove fx` / `rmfx` | `:rmfx <strip> <slot>` | [Use & Recover Plugins](workflows/use-plugins.md) |
| `rename` | `R` (`Shift+r`) or `:rename [ch] <name>` | [Navigate & Manage Workspace](workflows/navigate-and-customize.md) |
| `reverb` / `parallel` | `:send ins2 ins10 -6.0 post` | [Mix, Route & Sidechain](workflows/mix-and-route.md) |
| `route` | `<`/`>` in Channel Rack, or `:route <src> <dest>` | [Mix, Route & Sidechain](workflows/mix-and-route.md) |
| `sandbox` / `isolate` | `:sandbox <per-plugin\|shared\|off>` | [Use & Recover Plugins](workflows/use-plugins.md) |
| `scan` | `:scan [dir]` (crash-isolated `leeos_plugin_scanner`) | [Use & Recover Plugins](workflows/use-plugins.md) |
| `slice` / `split clip` / `chop` / `cut indicator` | `S` (`Shift+s`) on a Playlist clip (left-edge cut line, top notch caret, `Cut @ Bar B.b (S)`, windowed Audio waveforms) | [Arrange a Song](workflows/arrange-a-song.md) |
| `solo` | `s` (channel or mixer strip; propagates through buses) | [Mix, Route & Sidechain](workflows/mix-and-route.md) |
| `stft` / `time-stretch` | `:stretch <clipId> <on\|off> [ratio] [semi] [origBpm]` | [Time-Stretch & Pitch-Shift](workflows/time-stretch-and-pitch.md) |
| `step-notes` / `rack pr sync` / `unified` | Single source of truth: Channel Rack steps are real `C4` (`60`) `isStepOneShot` notes in `PianoRollClip` (zero double-triggering; editable/deletable in PR) | [Write Melodies & Slides](workflows/write-melodies-and-slides.md), [Make a Beat](workflows/make-a-beat.md) |
| `transpose` / `octave` | `K`/`J` (`±1` semi), `Ctrl-k`/`Ctrl-j` (`±12` semi) in `VISUAL` | [Write Melodies & Slides](workflows/write-melodies-and-slides.md) |
| `triplet` | `:snap 1/3` or `:snap 1/6` | [Write Melodies & Slides](workflows/write-melodies-and-slides.md) |
| `UTF-8` / `Unicode filename` | Sample Picker displays Unicode filenames and UI punctuation as intended | [Navigate & Manage Workspace](workflows/navigate-and-customize.md), [Modes & Keybindings](wiki/Modes-and-Keybindings.md) |
| `velocity` | `-` / `=` (`±0.05`) in Piano Roll, or drag stalks in bottom Velocity Lane | [Write Melodies & Slides](workflows/write-melodies-and-slides.md) |
| `highlight` / `visual` / `select` | `v` to anchor block selection in Rack, PR, or Playlist | [Make a Beat](workflows/make-a-beat.md), [Write Melodies & Slides](workflows/write-melodies-and-slides.md) |
| `seek` / `scrub` / `ruler` / `g<Space>` | Click Playlist or Piano Roll top bar/beat ruler (`cmd::SetPlayheadTick`), or press `g<Space>` to seek & play from cursor | [Arrange a Song](workflows/arrange-a-song.md), [Write Melodies & Slides](workflows/write-melodies-and-slides.md) |
| `scroll` / `zoom` / `viewport` | Playlist (`Wheel` tracks, `Shift+Wheel` bars, `Ctrl+Wheel` zoom `{4,8,16,32}`), Piano Roll (`Wheel` pitch, `Shift+Wheel` ticks, `Ctrl+Wheel` zoom), Channel Rack (`Wheel` + cursor follow) | [Arrange a Song](workflows/arrange-a-song.md), [Write Melodies & Slides](workflows/write-melodies-and-slides.md), [Make a Beat](workflows/make-a-beat.md) |
| `speed` / `SPD` / `f` / `alt+h/j/k/l` | `f` cycles smooth movement speed (`1x` -> `4x` -> `8x`, shown as `SPD 4x`/`8x` in Statusline); hold `Alt+h/j/k/l` for momentary `4x` precision scaling across Playlist, Piano Roll, Mixer, and `GRAB` | [Navigate & Manage Workspace](workflows/navigate-and-customize.md) |
| `fx inspector` / `reorder fx` | Right-side 8-slot FX column in Mixer; `g1`–`g8`/`Ctrl-j`/`Ctrl-k` select, `a`/`Enter`/click empty slot adds FX, `b` bypass, `x` remove, `J`/`K` reorder, `go` open, `gr` reload | [Mix, Route & Sidechain](workflows/mix-and-route.md) |
| `undo coalesce` / `drag undo` | Continuous Mixer fader and Transport BPM drags record exactly 1 undo snapshot per gesture | [Mix, Route & Sidechain](workflows/mix-and-route.md), [Navigate & Manage Workspace](workflows/navigate-and-customize.md) |
| `arrows` / `gg` / `G` / `showcmd` | Physical arrow keys map to `h`/`j`/`k`/`l` outside modals; `gg`/`G` jump top/bottom; pending operator prefixes (`g`, `Ctrl-w`, `]`, `[`) show in Statusline | [Navigate & Manage Workspace](workflows/navigate-and-customize.md) |
| `]c` / `[c` | Switch active channel inside Piano Roll without leaving Piano Roll | [Write Melodies & Slides](workflows/write-melodies-and-slides.md) |
| `key-up` / `stuck notes` / `play mode` | `HeldKeyTracker` deduplicates OS key repeat and sends immediate `NoteOff` on release in `PLAY` mode | [Modes & Keybindings](wiki/Modes-and-Keybindings.md) |

- **`:paths` / `:paths [1|2|3]`**: Open the 3-tab Paths Manager modal (`PATHS` mode).
- **`:pluginpaths [list|add [dir]|rm <idx>|toggle <idx>]`**: Manage persistent plugin search directories in `paths.json`.
- **`:scan!`**: Pick a plugin directory with the Unified Directory Picker, save it, and scan it.
- **`:browser!`**: Pick a directory with the Unified Directory Picker and open it in the docked Browser.
- **`paths.json`**: Unified persistent configuration for plugin paths, sample roots, `recordingsDir`, and `exportDir` (migrates `browser_roots.json`).
- **Unified Directory Picker**: Tree-first folder picker (`j`/`k`/`h`/`l`/`/`/`Space`/`Ctrl-Enter`/`Ctrl-o` OS fallback).
- **`zi` / `zo` / `z0` / `zf` / `zz` & `Ctrl-=` / `Ctrl--` / `Ctrl-0`**: Keyboard viewport zoom, reset, fit, and cursor centering across Playlist (`{1, 2, 4, 8, 16, 32}` bars) and Piano Roll.
- **`H` / `L` & `Ctrl-d` / `Ctrl-u`**: Counted mid-tier jumps (`±1 bar` Playlist, `±1 beat` Piano Roll, `±16 steps` Channel Rack; `±1 octave` Piano Roll, half-page Browser/Channel Rack/Sample Picker, `±6 dB` Mixer).
- **`g1`–`g8`, `r`, `M`, `<` / `>`, `C` (Mixer)**: Direct FX slot select moved to `g1`–`g8` (unblocking Vim counts like `20j`); `r` unity `0 dB`, `M` `-inf`, `<`/`>` `±0.25` pan, `C` center pan.
- **`GRAB` mode (`t` / `r` / `M` in Playlist)**: Interactive clip stretch (`t`), resize (`r`; `T` flips Trim ↔ Stretch live), and move (`M`) with live statusline readout, `Enter` 1-step undo commit, and `Esc` clean rollback.

- **2D Expression Controller (`PLAY` mode)** — `Ctrl+E` to toggle capture, `Ctrl+L` to toggle `SPRING`/`LATCH`, `Esc` to release. See [Modes and Keybindings](wiki/Modes-and-Keybindings.md).
