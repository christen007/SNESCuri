# SNESCuri

A standalone Windows editor for making Super Nintendo games. Import your art, place your hero,
press **Play**, and get a real `.sfc` ROM that runs in any SNES emulator.

![icon](docs/icon.png)

## Milestone 1 features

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
- Drag PNGs or `.snesproj` files from Explorer onto the window.

## Getting the app

Every push to GitHub builds `SNESCuri.exe` automatically (Actions tab > latest run > Artifacts >
`SNESCuri-windows-x64`). Unzip and run `SNESCuri.exe`. The zip includes the Meadow example project.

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
5. Press **F5**.

Art tips are in Help > SNES Art Limits Cheat Sheet, and in `docs/ARCHITECTURE.md`.

## Command line

```
snescuri-cli build MyGame.snesproj -o MyGame.sfc
```

## License notes

Bundles Dear ImGui (MIT) and stb_image (public domain / MIT).
