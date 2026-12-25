# File formats

Code is in `Core/Source/Format`, the design in [ARCHITECTURE.md](ARCHITECTURE.md).

Both project formats use `.msdaw`. Files starting with `{` are JSON projects, files starting with `PROJECT_BEGIN` are legacy projects.

---

## 1. Project (version 1)

UTF-8 JSON with tabs, shortest round-trip form for numbers. Written to a temp file in the same folder (same name, last character `~`) -> renamed.

Fields with a default value aren't written (except device values). Readers ignore unknown fields, clamp values to the valid range (beats/seconds up to 1 million) + report skipped things. Files with a higher version aren't opened.

```json
{
	"format": "MSDAW project",
	"version": 1,
	"bpm": 140,
	"signature": [4, 4],
	"master": { },
	"tracks": [ ],
	"sequences": [{"id": 9, "notes": [[0, 0.5, 60, 100]]}],
	"view": { }
}
```

**IDs** connect parts of 1 file. Tracks/chains/devices/sequences have one, clips/notes/points don't. Loading creates new ids.

### Track

| Field | Meaning |
| --- | --- |
| `id`, `name`, `color` | color is `#RRGGBB` |
| `group` | true = children in `tracks`, no `clips` |
| `volume`, `pan`, `mute`, `solo` | dB, -1..1 |
| `automation` | curves of `Volume`/`Pan` (master also `BPM`) |
| `unresolved` | curves of a legacy project waiting for a plugin (see 2.4) |
| `devices`, `clips`, `tracks` | lists |
| `view` | `folded`, `height`, `automation` (lane open), `shown` (parameter reference) |

**Curve:** `{"param": "Volume", "points": [[beat, value, tension]]}`. Values in the parameter's unit, no tension if 0. Curves of plugins also have a `key`.

**Parameter reference** (macro, modulator target, shown lane): `owner` (id of a track/chain/device), `param` (name), `key` (only plugins).

### Clip

Common: `name`, `start` (beat), `enabled`, `grid` (`[numerator, denominator, automatic]`).

- **Notes:** `sequence` (id), `length`, `offset` in beats. Clips with the same sequence are linked. Note = `[start, duration, pitch, velocity]` (beats from the start of the sequence)
- **Audio:** `file` (absolute), `relative` (from the project's folder with `/`, tried 1st), `length`, `offset`, `fileLength` in **seconds of the file, in play order**, `reversed`, `gain` (dB), `semitones`, `cents`, `fadeIn`, `fadeOut` (beats), `warp` (`enabled`, `mode` 0 Beats, 1 Tones, 2 Texture, 3 Re-Pitch, 4 Complex, 5 Complex Pro, `bpm`, `envelope`, `grainMs`, `fluctuation`, `formants`)

A missing sample is searched by name in the project's folder. `fileLength` is updated once the file is read (0 = not known yet).

### Device

Common: `id`, `name`, `enabled`, `view` (named numbers of the display), `automation`.

- **Built-in:** `type` + `values` by parameter name. Never change type ids, parameter names or the order of choices
- **`Rack`:** `rack` with `color`, `macroCount`, `macros` (`index`, `title`, `color`), `mappings` (`macro`, reference, `minimum`, `maximum`), `chains` (at least 1: `id`, `name`, `color`, fader, `automation`, `devices`)
- **`Modulator`:** `seed` (random shape), `lanes` (2x `levels`, `heights`, `curves`, 16 steps each), `targets` (reference, `minimum`, `maximum`, `enabled`)
- **`AutoSidechain`/plugins with a sidechain input:** `source` (track id), `sourceName`
- **Plugin:** `plugin` with `format` (`VST2`, `VST3`), `path`, `class` (VST3, 32 hex digits in the byte order of Windows), `name`, `instrument`, `scaling` (`native`, `scaled`), `makesNotes` (notes of the plugin go to the next devices), `panel` (keys on the card), `values` (`[key, 0..1]`, edits newer than the state), `state`, `controllerState` (Base64), `program` (VST2: state = 1 program, not the bank)
    - If `path` doesn't exist, the plugin is looked up in the catalog (VST3: `class`, VST2: file name without extension)
    - Key = parameter index for VST2, `ParamID` for VST3. `legacyPanel`/`legacyValues` have parameter positions until the plugin loads

### View

`pixelsPerBeat`, `scrollBeat`, `scrollY`, `grid`, `selection`/`loop` (`[start, end]` in beats), `loopEnabled`

## 2. Legacy project (versions 0-8)

Read only. 1 statement per line (keyword, then numbers + `"quoted"` names). Quotes inside a name aren't escaped. LF/CRLF line endings. Paths may be in the system code page.

### 2.1 File

`PROJECT_BEGIN`, header lines, tracks, `MASTER_BEGIN` + 1 track block + `MASTER_END`, `PROJECT_END`.

Header: `VERSION`, `BPM`, `PLAYHEAD_BEAT` (ignored), `LOOP_EN`, `LOOP_START_BEAT`, `LOOP_END_BEAT`, `VIEW_PPB`, `VIEW_SEL_START`, `VIEW_SEL_END`, `VIEW_SCROLL_X`/`_Y` (px), `VIEW_GRID_NUM`, `VIEW_GRID_DEN`, `VIEW_GRID_AUTO`.

### 2.2 Track

`TRACK_BEGIN` ... `TRACK_END`, then `PARENT_IDX n` if inside a group (index in the saved order).

- `ID`, `NAME`, `COLOR` (ABGR as a decimal number, 0 = none), `VOL`, `PAN`, `MUTE`, `SOLO`, `GROUP`, `COLLAPSED`
- `PROCESSOR <type>` ... `PROCESSOR_END`
- `CLIP_GRID_NEXT n d` before a clip, `CLIP_BEGIN MIDI|AUDIO` ... `CLIP_END`
- `AUTO_BEGIN "parameter"`, `PT beat value tension`, `AUTO_END`

Clip: `CLIP_NAME`, `START`, `DUR`, `OFFSET` (beats), `ENABLED`. MIDI: `SEQ id` (same id = linked, 0/none = not linked), `NOTE pitch velocity start duration`. Audio: `PATH`, `WARP`, `WARP_MODE`, `SEG_BPM`, `TRANSPOSE`, `TRANSPOSE_FINE`, `GRAIN_MS`, `FLUX`, `TRANSIENT_ENV`, `FORMANTS`, `REVERSED` (offset already mirrored).

Beats of an audio window -> file seconds: `60 / BPM` (times the pitch ratio if the clip isn't stretched). BPM is the project's (`SEG_BPM` if warped).

### 2.3 Device

Optional `PROC_SCALING` (0 default, 1 native, 2 scaled) and `PROC_PANEL i j ...` (parameter positions), then the body.

- Built-in: device lines, then `PARAMS_BEGIN`, `P "name" value`, `PARAMS_END`
  - `SC_SOURCE id`, `SC_SOURCE_NAME`
  - `EQ_VIEW band set analyzer range`, `EQ_OVERSAMPLE`
  - `ANALYZER_VIEW view channel trigger`, `ANALYZER_SCALE tilt floor ceiling window hold`
  - `MOD_LEVELS`, `MOD_HEIGHTS`, `MOD_CURVES` (`lane` + 16 values), `MOD_TARGET track "path" "parameter" min max enabled`
  - `RACK_NAME`, `RACK_COLOR`, `RACK_MACRO_COUNT`, `RACK_VIEW macros chains devices chain`, `MACRO i "title" color`, `MMAP i "path" "parameter" min max`, `CHAIN_BEGIN` (`CHAIN_ID`, `_NAME`, `_COLOR`, `_MUTE`, `_SOLO`, `_VOL`, `_PAN`, devices) `CHAIN_END`
- `VST`: `VST_BEGIN`, `PATH`, `CHUNK` (bank) or `CHUNK_PROG` (Base64), `P index value`, `VST_END`
- `VST3`: `VST3_BEGIN`, `PATH`, `CLASSID`, `CHUNK` (component), `CTRL_CHUNK` (controller), `P index value`, `VST3_END`. Values are ignored if there is a state

A path has positions (`device.chain.device...` on a track, `chain.device...` in a rack). Empty = the track's fader.

### 2.4 Import changes

- Automation is resolved by name (track fader 1st, then devices in chain order). A plugin that isn't loaded yet may own the curve -> such curves wait in `unresolved`. Missing plugins are skipped once the others are loaded
- `Chain <id> Volume`/`Pan` go to the chain with that id
- Clips of a group move to a new track inside it (with the devices they need + their automation)
- Bypass isn't saved (all devices are on)

## 3. MIDI files

Types 0/1/2, ticks per beat or SMPTE. Tracks with notes are read with names (optionally merged into 1 clip). Only notes, names, the 1st tempo + the end mark (= length) are read. Export writes 1 track with 960 ticks per beat.
