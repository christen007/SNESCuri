# SNESCuri

A standalone Windows editor for making Super Nintendo games. Import your art, place your hero,
press **Play**, and get a real `.sfc` ROM that runs in any SNES emulator.

![icon](docs/icon.png)

## Features

- Dockable editor (Viewport, Outliner, Details, Content Browser, Sprite Animator, VRAM, Output Log)
  in an SNES grey-and-purple theme, with a light "Console" variant.
- **Backgrounds:** import a PNG up to 512x512. It is converted to SNES tiles and palettes and the
  viewport shows exactly what the console will display. Hover any pixel to see its tile and palette.
- **Player sprite sheets:** 16x16 or 32x32 frames, 4 directions, 1-4 frames each, optional mirroring.
  Live walk-cycle preview.
- **Top-down template:** the exported game lets you walk the hero around the level with the D-pad,
  with walk animation and a camera that follows and stops at the edges.
- **Play (F5):** exports the ROM and opens it in your emulator. Set the emulator in Edit > Preferences,
  or leave it blank to use whatever Windows opens `.sfc` files with.
- **Hot reload:** save your PNG in Aseprite or Photoshop and the editor reimports it.
- **Music:** import a General MIDI file and it becomes real SNES music. Each channel gets a built-in SNES
  instrument automatically (piano, strings, bass, flute, drum kit and more), or pick one yourself, or use
  your own WAV recordings. Preview exactly how it will sound on the SNES inside the editor, see the 64 KB
  audio RAM budget, and set the loop point with a `loopStart` marker (or CC111) in your MIDI.
- Drag PNGs, MIDI, WAV or `.snesproj` files from Explorer onto the window.

## Getting the app

**[Download SNESCuri for Windows (zip)](https://github.com/christen007/SNESCuri/releases/latest/download/SNESCuri-windows-x64.zip)**

Extract the zip, open the `SNESCuri` folder and run `SNESCuri.exe`. If SmartScreen warns you, choose
**More info > Run anyway** (the app is not code-signed yet). Every push to `main` rebuilds this download
automatically; see the [Releases page](https://github.com/christen007/SNESCuri/releases/latest).

To build it yourself: Visual Studio 2022 with "Desktop development with C++", then

```
cmake -S . -B build -A x64
cmake --build build --config Release
```

## Making a game

1. File > New Project, pick a folder.
2. Toolbar > **Background**: choose your level PNG.
3. Toolbar > **Player Sprite**: choose your sheet (rows: Down, Left, Right, Up).
4. Drag the hero in the viewport to set the start position.
5. Toolbar > **Music**: choose a `.mid` file. Tweak instruments in the **Music** panel and press Play there
   to preview.
6. Press **F5**.

Art tips are in Help > SNES Art Limits Cheat Sheet, and in `docs/ARCHITECTURE.md`.

## Command line

```
snescuri-cli build MyGame.snesproj -o MyGame.sfc
snescuri-cli render-music MyGame.snesproj preview.wav
```

## License notes

Bundles Dear ImGui (MIT) and stb_image (public domain / MIT).
