# SNESCuri architecture and roadmap

SNESCuri is a standalone Windows editor that turns ordinary art (and later music) into a playable
Super Nintendo ROM (.sfc). It works like a small game engine: you author content in the editor,
and a prebuilt SNES runtime engine plays it.

## How a ROM is made

```
PNG art ──► Asset pipeline (C++) ──► SNES data (tiles, palettes, maps, sprite frames)
MIDI + WAV ──► Music converter ─────► audio RAM image (driver + song + BRR samples)
                                          │
runtime/runtime.s ──► runtime.bin ────────┤  (bank 0: 65816 engine, assembled once)
runtime/spc_driver.s ─► spc_driver.bin ───┤  (SPC700 sound driver, assembled once)
                                          ▼
                                 ROM builder: packs data into banks 1-5,
                                 writes title + checksum ──► game.sfc
```

The editor never compiles 65816 code. The engine is generic and data-driven: the editor writes a
data header at `$02:F000` that tells the engine where everything is and how the game behaves.
New gameplay features = new engine code + new header fields + new editor panels.

### ROM layout (256 KB LoROM)

| Bank | Address | Contents |
|------|---------|----------|
| 0 | `$00:8000` | Runtime engine, internal header (`$FFC0`), vectors |
| 1 | `$01:8000` | Background tiles, 4bpp (up to 1024 tiles / 32 KB) |
| 2 | `$02:8000` | CGRAM: 256 colors (BG palettes 0-7, sprite palette 8) |
| 2 | `$02:8200` | BG1 tilemap (up to 64x64 entries) |
| 2 | `$02:F000` | Game data header (see `runtime/runtime.s`) |
| 3 | `$03:8000` | Sprite (OBJ) tiles |
| 4-5 | `$04:8000` | Audio RAM image, uploaded to the SPC700 at boot (header +56 holds its length) |

### VRAM layout at runtime

| Word address | Contents |
|---|---|
| `$0000-$3FFF` | BG1 tiles |
| `$4000-$4FFF` | BG1 tilemap |
| `$6000-$6FFF` | Sprite tiles (OBSEL name base 3) |

### Music

The 65816 uploads the audio image to SPC700 RAM `$0200` with the boot-ROM handshake, then the SNESCuri
driver runs on its own. Audio RAM: driver `$0200`, sample directory `$0C00`, instrument table `$0D00`,
song header `$0E00`, event stream `$0E04`, BRR samples after it, up to `$FFBF`.

The converter does the hard work offline so the driver stays tiny (417 bytes): it reads the MIDI tempo map,
resolves instruments (GM program families and a GM drum kit, or user choices), assigns notes to the 8 DSP
voices (stealing the oldest when needed), precomputes DSP pitch and volume values (velocity, CC7, CC11,
CC10 pan, pitch bend with RPN range, sustain pedal), and writes a compact stream of note-on/off,
pitch/volume and wait events at 200 ticks per second. Loop point: marker `loopStart` or CC111.

`snes::music::DriverWrites` reproduces the driver's DSP register writes in C++, and the editor preview feeds
them to an S-DSP model (BRR decoding, ADSR envelopes, pitch). `tests/test_music_sim.py` runs the real
driver on a simulated SPC700 and checks that it makes the same writes in the same order.

## Code map

| Path | What it does |
|---|---|
| `src/core/Snes.*` | Color conversion, palette packing, tile dedupe with flips, tilemaps, sprite sheets, 4bpp encoding |
| `src/core/Rom.*` | Builds the .sfc: copies the engine, packs data, header, checksum |
| `src/core/Project.*` | `.snesproj` load/save (JSON) and the shared asset build step |
| `src/core/Midi.*` | Standard MIDI file reader and tempo map |
| `src/core/Audio.*` | BRR encoder/decoder, WAV import, built-in instruments, GM mapping |
| `src/core/Music.*` | MIDI to SNES song conversion, audio RAM image, driver mirror, S-DSP preview |
| `src/editor/` | Dear ImGui docking editor (Win32 + Direct3D 11); music UI in `EditorMusic.cpp` |
| `runtime/spc_driver.s` | The SPC700 sound driver |
| `tools/spc700asm.py` | The project's own SPC700 assembler |
| `runtime/runtime.s` | The SNES engine, 65816 assembly |
| `tools/asm65816.py` | The project's own 65816 assembler for the engine |
| `tools/snes_sim.py` | Test bench: 65816 + PPU + SPC700 simulator for exported ROMs |
| `tools/snescuri_cli.cpp` | Command-line exporter (same pipeline as the editor) |
| `tests/` | Core unit tests and end-to-end ROM simulation test |

## Conversion rules (Milestone 1)

- Every pixel snaps to SNES 15-bit color (32 levels per channel).
- Backgrounds: 8x8 tiles; each tile gets one of 8 palettes of 15 colors + transparent. Tiles with more
  than 15 colors are reduced (closest colors merged). Palettes are packed greedily; tiles that do not fit
  are remapped to the closest palette and reported in the log.
- Identical tiles, including horizontally/vertically mirrored ones, are stored once.
- Sprite sheets: one row per direction (Down, Left, Right, Up), 1-4 frames per row, 16x16 or 32x32.
  Transparency from PNG alpha, or the top-left pixel as a color key.

## Roadmap

1. **Milestone 1 (this version):** editor shell, background + player sprite import, top-down template,
   .sfc export, Play in emulator, hot reload of source art.
2. **Milestone 2: levels and logic.** Collision layer painted in the viewport, multiple levels with doors,
   NPC and object sprites, the event system (on touch / on button / on enter level -> show text, move,
   play sound, change level, set flag), a text box engine and font import.
3. **Milestone 3: music (first version done).** MIDI import, built-in instruments, WAV instruments,
   SPC700 driver, editor preview. Still to come: sound effects triggered by game events, echo/reverb,
   per-level music, SoundFont (.sf2) import, .spc export.
4. **Milestone 4: more templates.** Side-scrolling platformer (gravity, jumping, slopes), shoot-'em-up,
   a second background layer for parallax, HUD layer.
5. **Later:** larger ROM sizes, Mode 7 title screens, save RAM, undo/redo, tile and map painting inside
   the editor.

## Verification

- `tests/test_core.cpp`: conversion round-trips (what the SNES shows equals the quantized source), palette
  limits, sprite layout, ROM header and checksum.
- `tests/test_rom_sim.py`: builds the Meadow example, boots it in the simulator, drives the D-pad and checks
  movement, animation, camera follow and edge clamping.
- `tests/test_music_sim.py`: boots the Meadow ROM, checks the audio upload, runs the SPC700 driver past
  the loop point and compares every DSP register write with the C++ mirror.
- The simulator is a test harness, not a full emulator. Always confirm in bsnes or Mesen.
