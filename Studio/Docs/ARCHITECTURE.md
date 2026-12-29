# Architecture

File formats are in [FORMAT.md](FORMAT.md).

## 1. Parts

| Part | Path | Content |
| --- | --- | --- |
| Core | `Core/Source` | static lib `MSDAWCore`, namespace `daw` (document, edits, formats, DSP, devices, plugin hosts, render engine, session) |
| Console | `Core/Tools` | `MSDAWConsole`, the app without a window/GPU (batch renders, plugin probes, plugin scan) |
| Tests | `Core/Tests` | googletest for Core + style rules of the project (`StyleTests.cpp`) |
| Studio | `Source` | Shalltear module (scene behavior, UI, audio output) |
| Assets | `Assets` | scene, UI document, style sheet |
| Control | `Tools/mcp` | client/MCP server/smoke test of the control channel |
| CI | `../.github` | tests, packages, releases |

Studio -> Core. Core doesn't include engine headers (all of it can be tested without a window/device/GPU).

Folders only include what's below them (checked by `StyleTests.cpp`):

- Core: Base < Time/Model < DSP/Media/Library < Devices < Edit/Input/Host/Engine < Format < Session < Screen < Control/Console
- Studio: Kit < Audio < App < Views < Cards < Windows < Shell

The engine has the window, renderer, UI toolkit, text, input, audio device + mixer, assets, logging, packaging.

## 2. Rules

1. Document is immutable. New versions only through a `Draft` on the main thread
2. Audio thread must not lock, allocate, free, log or touch files. It reads a plan -> returns it when done
3. Everything it needs from the document is in the plan. Other inputs are transport commands + live MIDI
4. A cache keyed by a node must have a reference to that node (a `Draft` edits unshared nodes in place)
5. IDs are never reused in a run (not even after undo)
6. Automation/macros/modulators must not change a parameter's stored value
7. Create/edit/destroy plugin instances only on the main thread
8. Session time = integer frames. Only `TempoMap` converts beats
9. Views draw + forward gestures. Logic like "given this state, compute X" goes into Core (with a test)
10. Colors/text sizes are tokens in `Source/Kit/Theme.h` (variables in the style sheet, constants in canvases)

## 3. Document

### 3.1 Nodes

`Project` -> `Track` (groups have child tracks) -> `Clip`/`Device`/`Curve`. A rack device has `Chain`s with devices.

Nodes are `Ref<T>` (`shared_ptr<const T>`). A new version clones only the path from the root to the edited node (undo step = 1 pointer, "did this change" = pointer compare).

- **Sequence:** notes of a MIDI clip, stored once in the project. Linked clips have the same sequence id
- **Audio clip window:** seconds of source audio in play order. Length in beats follows from tempo/warp/pitch (editing those doesn't rewrite clips)
- **Overlaps:** edits never leave overlapping clips on a lane. Edited clips cut the others, the later of 2 edited clips cuts the earlier one, moved edges stop at a selected neighbor. A tempo change can (unwarped clips get longer in beats). The start of the next clip then cuts the earlier one during playback
- **Curve:** stored in the track/chain/device it automates (moved/copied/deleted with it)

View state (scroll, zoom, folds, loop, marker, grids, device displays) is saved with the project, but isn't part of the document (undo should not move the view). Copies start with the view of their original (`Draft::AddCopy`).

### 3.2 Parameters

Parameter = `{owner id, key}`. Owner is a track/chain/device. Key is a table index for built-in devices (saved by name), the parameter index for VST2, the `ParamID` for VST3.

Priority: modulator > macro > automation > knob.

`OwnerIndex` = owner -> track/chain/device of 1 version. `Controls` builds it once per version (a lookup per parameter should not walk the project).

### 3.3 Time

`TempoMap` turns the tempo + its curve into a piecewise map with an inverse. A tempo change during playback preserves the beat. While the tempo is automated, the BPM knob shows the map's value at the playhead + refuses edits.

1 time signature per project. Tempo can be automated, but not by macros/modulators (the map must be known ahead of time).

### 3.4 History

List of labeled versions (max 200). A drag replaces the current version until it ends (1 step) or gets canceled.

- Wheel turns/arrow keys in a row = 1 step (merge key) until a pause of 1.5 s
- An edit without a change adds no step (`HasSameContents`, a new model field doesn't compile until it's listed in `Edit/Compare.cpp`)
- Facts found later (length of a file, parameters of a loaded plugin, a plugin parameter's value before its 1st edit) rewrite all versions without a step. The last one only versions with the same state cell
- Imports + finished renders wait for drags in the interface (`Session::IsDragging`, a plugin's gesture doesn't count). Saving doesn't end a drag
- **Saving:** the main thread asks plugins for their state + copies it -> the session's disk thread writes the file. Edits meanwhile stay unsaved (`History::BeginSave`/`EndSave`). Settings + the plugin list go through the same thread (files are written in order)
- Plugin state is large -> stored in a cell shared by all versions of a device. Only a replaced state gets a new cell. Edits in a plugin's window are stored as `key -> value` (undoable)

### 3.5 Recording

Notes only. `Recorder` places events in `Update` (the engine knows loop jumps by then), each jump starts a new pass.

- `edits::InsertTake` puts a pass into the MIDI clips under it. A clip grows up to the next one (not if hidden notes would come back), new clips fill gaps, audio under a note is cut
- A running take isn't in the document yet. It counts as an unsaved change (`Session::IsModified`), saved files + recovery copies include it

## 4. Render engine

### 4.1 Plan

`PlanCompiler` turns a document version into a `RenderPlan` (nodes in dependency order, notes/clips in frames, latencies, delays, control steps). Cached per node (editing 1 clip recompiles 1 lane).

Processors/delay lines/meters/voices are runtime objects used by all plans. A new plan is published with an atomic exchange -> picked up at the next block -> the old one goes back through a lock-free queue -> freed on the main thread. If the new plan lacks something that plays (deleted track/device/chain), the old one renders 1 more block first + fades it out. Commands + live MIDI wait for that block.

### 4.2 Block

Max 256 frames (voice block of the engine):

1. Take the new plan, transport commands, live MIDI
2. Split at the loop end. Per part: sequence tracks -> control pass -> render tracks -> sum the master
3. Publish position, meters, live parameter values

Stop/seek/loop wrap release notes (tails ring out). Stop while stopped cuts all sound.

`Hold` fades out the audio thread + locks it out until `Release` (new project, other sample rate, export). MIDI input is dropped meanwhile. Works by the clock without a device (60 ms, or 200 ms without a callback).

### 4.3 Notes

Notes of a track = 1 list sorted by frame. After an edit, a sounding note goes on if a note with its pitch is under the playhead (with that note's end), else it's released. Note-offs come before note-ons on the same frame. Starting inside a note plays it (setting).

Events of a track go into 1 `NoteStream`. Devices read it with separate cursors (as far back as their audio is late), added/removed devices or a changed latency never lose the end of a note.

### 4.4 Control pass

Per 32 frames: curves -> modulators (dependency order) -> macros (outer to inner). The result is a table of driven values, sent to devices as events with a frame. Values for a device behind latency are delayed by that latency.

- Only changed values are sent. A new plan compares stored values once
- Parameters changing latency can't be automated/mapped/modulated
- Random of the modulator uses a saved seed (renders should be identical). A loop wrap restarts modulators with Restart on

### 4.5 Latency

Paths that meet (group/master inputs, rack chains, sidechains) are aligned to the slowest with delay lines. Export drops the total from the start. Drawn playhead = audible position.

- A sidechain loop can't be aligned (uses the previous block of the source)
- Bypass preserves latency
- Mute/solo are applied after the delay line. A muted track sleeps after its tail. Waking/new tracks + chains fade in before their devices (behind the latency the fade would be over before the 1st sound)
- A device that starts runs for its latency first, the dry signal plays until then. New delay lines pass audio until they're filled

### 4.6 Threads

Track = task with a dependency counter (children before groups, sidechain sources before listeners). The audio thread works too. The worker pool only wakes at starts/jumps or if a recent block needed > 12% of its time (peak instead of average, warped clips compute in bursts). Warped tracks compute grains at different times (same samples).

### 4.7 Samples

Files decode once in the background, shared by clips. Each has a min/max pyramid for drawing.

- **Unwarped clips:** windowed sinc, pure function of position
- **Warped clips:** state per track. Grains for Beats/Tones/Texture, phase vocoder for Complex/Complex Pro. Slices shorter than a grain repeat their middle
- Short fades at clip edges (16 frames in, 2 ms out) remove clicks (none between clips continuing each other)

### 4.8 Export

Realtime rendering pauses, a background thread + separate helpers run the same renderer below normal priority (with progress/cancel). 16-bit (dither)/24-bit/float at any sample rate, measures peak + integrated loudness. "Render to New Track" uses the same path + includes what the track needs from outside (sidechain sources, also its group/the master, modulators moving it).

Cancel only sets a flag, `Session::Update` finishes the export. A rendered clip gets its length from the exporter (the file is read in the background).

With a tail, clips after the end aren't audible. The file ends after 1/2 s of silence.

Only `AudioEngine` clamps the output. Float exports can exceed full scale.

## 5. Files

JSON (see [FORMAT.md](FORMAT.md)), written to a temp file (name not longer than the target's) -> renamed. On Windows another app can have the old file open (virus scanner, sync) -> the rename is repeated for up to 1 s. Legacy `.msdaw` files are read-only (saving asks for a new name).

The app folder is `%APPDATA%/MSDAW` on Windows, `$XDG_CONFIG_HOME/MSDAW` or `~/.config/MSDAW` on Linux. Has `Settings.json`, the plugin catalog, recovery copies, renders of unsaved projects. A damaged `Settings.json` is copied to `Settings.damaged.json` before it's replaced. One that can't be read isn't overwritten.

Recovery copies are written once per 30 s while there are unsaved changes (not during a drag in the interface/an export/plugin loads), never to the project file. Named by process number + start time (numbers get reused).

## 6. Plugins

VST2 (separate ABI declaration) + VST3 behind `PluginInstance` (parameters, state, latency, editor, process).

- Real sample rate + block size. VST3 gets sample offset queues, note ids, the full process context, `setProcessing`, `restartComponent`, MIDI mapping. VST2 blocks are split into 64 frames while a parameter is automated
- Plugins load 1 per frame after the project is open, at the earliest 1 frame after the card shows up (a load blocks). A missing one is saved with the same state + automation. Same for a state the plugin couldn't read (until the user changes something in its window)
- Plugins can output notes for the next devices (`makesNotes`) + listen to another track. Mono plugins get both channels mixed. The VST3 sidechain bus is only active with a source (plugins listen to it as soon as it's active)
- **Scan:** 1 `MSDAWConsole` process per file (a crash only marks that file). Results cached by path/size/time. Follows links. Plugins in a folder it can't read stay in the list
- **Edits in a plugin's window:** 1 undo step per gesture. Several parameters in 1 frame = 1 gesture (presets). Changes without an open window (or > 1 s after closing it) aren't edits of the user. Not undoable: hidden/not automatable parameters + preset selectors
- **Stored values:** a parameter has none until its 1st edit or until automation/a macro/a modulator drives it. Then the value from before goes into all versions with the same state cell
- **Rounded values:** the document stores what the user set. The plugin changed a value only if it's neither the last one it was told nor its answer to it
- **Locking out audio:** the main thread claims a plugin to restart it/load a state/flush values/replace its parameter list. A live block is silent meanwhile, an export waits. New names don't need it. Restarts wait for the end of an export (they cut notes + tails)
- **Automation of legacy projects** is bound by name once loading is done (missing plugins are skipped, their curves stay `unresolved`)
- **Deleted plugins** run for up to 2 min (undo finds them). Libs are never unloaded (some crash on unload)
- `LoadGuard`: a plugin that crashed the app on load isn't loaded again until the user agrees

## 7. Studio

1 scene, 1 UI document, 1 `StudioApp` behavior with the `Session` + views.

- Layout, menus, dropdowns, text fields, scrolling come from the engine's toolkit. Timeline, piano roll, graphs, knobs, meters are canvases drawn from the document
- Keyboard uses input events (a tap can be shorter than a frame)
- Core's mix is a voice effect on a silent voice. Effects get steady 256-frame blocks (generators are called in bursts)
- `Screen` in Core has the UI logic (commands + shortcuts, selections, lane layout, dragging, snapping, axes)
- **Frame:** `OnUpdate` runs keys -> toolkit runs mouse callbacks -> `OnLateUpdate` updates the session + all views. A click is visible in the same frame. Callbacks only change state, elements follow in `Update`
- `Update` places containers -> `Kit::Settle` (layout) -> their contents. Without it boxes are from the last frame
- Menu actions run in `OnLateUpdate` (`Studio::Later`, menu is closed by then). `Life::Guard` drops them if the owner is gone
- **Slow jobs** (opening, exporting, plugin windows) go through `Studio::SayThen`. The text is visible in this frame, the job runs before the next frame's input
- Views refresh after each key that ran something (`Studio::onRefresh`). The next key can come in the same frame
- Context menus open on the press (`Kit::SetRightPress`, toolkit's `onRightClick` comes with the release)
- `Kit::Update` repeats the left release the engine drops (outside of the window, after another button was released during the press)
- `StudioApp` applies cursor shapes + `KeepMouse` (the engine does it only for the editor's windows). It also lifts the background frame rate while a plugin window has the focus (the engine doesn't know those windows)
- Controls use a `ValueSource` (a parameter or a number behind functions)
- `TimeCanvas` = ruler/grid/zoom/scrolling/playhead of the arrangement + piano roll
- `Mapper` (picks controls for macros/modulators) + `Readouts` (analyzers) belong to the session (not to cards)
- `Workspace` drops selected notes/devices/points that aren't shown anymore (other clip/track/parameter)
- Edit commands (Delete, Select All) work on `Workspace::area` = the area clicked last. It should be visible (`LeaveHiddenArea`), otherwise Delete removes things the user can't see
- `Hint` = tooltip for drawn things. Toolkit tooltips only work on elements
- `Popup` roots don't inherit styles of the window (use `Kit::Popup`)
- Style sheet: 1 class per rule. The engine reads `.a.b` as `.b` with a higher rank, a comma list as 1 name, ignores `flex-basis` (no errors for all 3). Equal parts = `width: 0` + `flex-grow`
- Drags run in `Kit/Drag` (`UISystem::BeginDragPayload` never reaches scene panels)
- Drops: the engine only asks the innermost element with `onDragOver`. Set it only on canvases taking drops (`Canvas::TakeDrops`)

## 8. Control channel

JSON-RPC 2.0 on `127.0.0.1:8420`, 1 message per line. Off by default (setting or `--control`). `ControlServer` has 1 network thread for all clients (`Stop` wakes it with a connection to the port). `ControlCommands` answers on the main thread, up to 8 ms per frame + up to 2 ms wait for the next line. Sending never blocks. The rest goes out in the next frames, clients with > 64 MB unsent are dropped. A method can ask to be called again in the next frame (`clip.addFile` while the file loads). Connections not starting with `{` are dropped (browsers can send requests to local ports).

`ControlCommands.cpp` has the only list of methods. `rpc.methods` returns it (with the fields of list items), the MCP server makes tools from that. Each call is checked against it before it runs. Menu commands (`app.run`) run after a refresh of the views + only if the menu has them enabled.

## 9. Windows + Linux

1 header per system service (files, processes, threads, sockets, MIDI ports, plugin libs/windows, close requests, file dialogs), 1 implementation per system in the folder's `Platform/Windows` + `Platform/Linux`. CMake compiles only 1 of them.

- **Closing:** the engine closes the window without asking. `CloseGuard` catches the request (window procedure/X11 event hook), `StudioApp` handles it in `OnLateUpdate` (asks about unsaved changes)
- **Files from other apps:** the engine opens the window without file drops. `AcceptFileDrops` turns them on (`WS_EX_ACCEPTFILES`/`XdndAware`). `StudioApp` gets 1 event at the drop, nothing while files are over the window
- **Loops of Windows:** while a window is dragged or a menu is open Windows runs a message loop inside of the engine's pump, the player has no frames there. `StudioApp::RunFrame` runs them (modal tick of the engine), `SystemLoop` reports windows + menus of plugins to the engine. Slow jobs/control calls wait for the end of the loop (a plugin can be on the stack). No frames if the loop started in the middle of a frame (dialog of a plugin during its load)
- **Projects** open on both. Relative paths are saved with `/`, VST3 class ids in the byte order of Windows. A plugin missing at its path is looked up in the catalog (VST3: class id, VST2: file name without extension)
- **MIDI ports** are opened on a thread (drivers can block). It looks for devices every second + retries busy ones
- **Scan processes** end with the app (Windows: job object + hidden desktop, Linux: process group + parent death signal)

Linux only:

- **Plugin windows** use a separate X11 connection. libX11 is loaded at runtime (console works without it). Plugins embed into the window -> XEmbed messages follow (VSTGUI maps its window only after them). X11 can't scale windows, options for it are hidden
- **Keys:** plugin windows grab keys the app can translate (letters, digits, F1-F12, Space etc.) until the plugin has the focus. Never grab modifiers (Alt+F4 would stop working)
- **VST3 run loop:** plugins register timers + files in the host's `IRunLoop`. `EditorWindow::Update` calls them once per frame, `Pump` for apps without frames (console, tests)
- **File dialogs** are `zenity`/`kdialog` processes (`kdialog` 1st on KDE)
- **MIDI** uses the ALSA sequencer through the kernel interface (no libasound)

## 10. Packages

[build.yml](../../.github/workflows/build.yml) runs on each push:

1. `core`: Core tests in Debug/Release on both systems. A skipped test is an error
2. `package`: builds the app with the engine's editor -> packs it -> unpacks + starts the package -> runs `smoke.mjs` (software Vulkan, no sound)
3. `release` (only on `main`): publishes both packages as `build-<run number>` -> deletes older `build-*` releases + tags. Other releases stay. Repeating an old run fails if a newer build is out

Packages of other branches/pull requests are artifacts of the run (for 7 days).

The engine is built from source at the commit in `.github/engine-commit.txt`, then cached. Only trees needed for a package (static for the player, shared for the editor).

## 11. Not supported

- Choice of the audio device/ASIO (engine opens the default output, doesn't report its latency)
- Audio recording (engine has no input)
- Overlapping clips on a lane/crossfades
- Multiple time signatures
