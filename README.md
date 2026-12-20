# narc-recomp

Native Windows and PS Vita builds of **NARC** (Xbox, 2005), with a Nintendo Switch port
in progress, made by statically recompiling the original Xbox executable to C with [xboxrecomp](https://github.com/sp00nznet/xboxrecomp).
The game's x86 code is lifted function by function and linked against xboxrecomp's
runtime, which stands in for the Xbox kernel, the NV2A GPU (on Direct3D 11), the
audio hardware and the controller ports.

**You need your own disc dump.** No game files, game assets or generated code are
in this repository, and none ever will be.

## Status

Playable from boot into tutorial gameplay:

- Boot movies, title screen, menus, the intro, the mission briefing and the tutorial
  level all run.
- About 30 fps in gameplay with the default fast mode, which is the game's own
  frame cap.
- An Xbox controller and mouse and keyboard work at the same time, merged into one
  pad.
- Saving and loading go to an emulated hard drive, and settings stored in the save
  (such as INVERT CAM) come back when you load it.

Beyond the tutorial is largely untested.

## Requirements

- Windows 10 or 11, 64-bit.
- A GPU with Direct3D 11.
- Visual Studio 2022 or later with the C/C++ workload, and CMake 3.20 or later.
- Python 3, to run xboxrecomp's recompiler.
- xboxrecomp, cloned next to this repository (`..\xboxrecomp`), on the
  `feat/nv2a-d3d11-backend` branch of the private BreadManRising/xboxrecomp fork.
  Upstream [sp00nznet/xboxrecomp](https://github.com/sp00nznet/xboxrecomp) doesn't
  have these fixes yet, so NARC won't build or run correctly against it.
- Your own legally dumped NARC XDVD files: `default.xbe` and the `Data` folder.

## Building

1. Put your disc files in `..\xboxrecomp\game_files` (or anywhere, and point the
   `NARC_GAME_FILES` CMake variable at them).
2. Generate the recompiled code into `src\recomp\gen` with xboxrecomp's pipeline;
   its README walks through the steps. NARC's indirect-call seeds are in `seeds\`.
   The generated code is ignored by git.
3. Build:

   ```
   cmake -S . -B build
   cmake --build build --config Release
   ```

   The build links `build\Release\game` to your game files folder.

## Running

```
powershell -ExecutionPolicy Bypass -File run_narc.ps1
```

`run_narc.ps1` starts the Release build in the play configuration: the Direct3D 11
back end in fast mode, vertex programs on the GPU, movies, and the controller and
mouse and keyboard together. Its output goes to `last_run.log`.

The exe also runs on its own (double-click), with the same settings built in. It looks
for the disc files in a `game` folder beside it and writes `narc.log` there.
`tools\package_narc.ps1` assembles a self-contained play folder with a desktop
shortcut. That folder contains your game files, so keep it out of git.

Saves go to `%LOCALAPPDATA%\xboxrecomp`.

## Controls

See [CONTROLS.md](CONTROLS.md) for the full key map and `mkb.ini` for mouse
settings and rebinding.

**Aiming tip:** NARC's default camera is inverted (pushing up looks down). For
normal aiming, set **Options → Controls → INVERT CAM: ON** from the pause menu.
The game keeps this setting in your save, so save the game afterwards (pause →
SAVE/LOAD) and it comes back whenever you load that save.

## Known issues and next steps

- **60 fps:** NARC paces itself to 30 fps. Lifting the cap runs the game faster, but
  some effects are tied to the frame count (the barricade beacon flashes faster), and
  fractional frames are dropped. A 60 fps mode needs frames aligned to vblank and a
  fix for those effects first.
- **Fast mode is not bit-exact.** It uses the GPU's own rasterisation and texture
  sampling. The exact mode (`-Set "RECOMP_NV2A_FAST=0"`) matches the CPU reference
  rasteriser and is what the frame replay tests validate.
- The loading screen shows black for a few seconds before a level fades in.
- Two camera files (`.CAM`) the game asks for aren't on the disc dump used here. The
  game carries on without them.
- **Vita port: stopped.** Code size (about 15 MB of ARM) and memory (about
  130–190 MB) would fit, but speed doesn't. A benchmark on a real Vita ran NARC's
  hottest functions about 32× slower than on the PC, which puts the game thread
  alone at about 15 fps, with nothing left for GPU or audio emulation. See
  [the benchmark results](https://github.com/BreadManRising/xboxrecomp/blob/feat/nv2a-d3d11-backend/docs/technical/opt-mode.md#vita-hardware-benchmark-narc-2026-12-01)
  in the private xboxrecomp fork.

## License

This repository's own code is MIT licensed (see [LICENSE](LICENSE)). The license
covers only the code in this repository:

- **NARC's game code and assets are not included and not covered.** The game is
  Midway's. You supply your own disc files, and the recompiled code generated from
  them stays on your machine.
- **xboxrecomp keeps its own license** (MIT, with some LGPL-2.1-or-later parts; see
  below and its NOTICE file).

## Credits

- [xboxrecomp](https://github.com/sp00nznet/xboxrecomp) by sp00nz, the toolkit
  this project is built on, is MIT licensed. Some parts of xboxrecomp (the APU and
  NV2A register code taken from [xemu](https://github.com/xemu-project/xemu)) are
  LGPL-2.1-or-later; its NOTICE file lists them. Those licenses apply to xboxrecomp
  as you clone it, and nothing here changes them.
- NARC is a Midway game (2005). This repository contains none of its code, data or
  assets. You supply the game; the build lifts the code locally on your machine.
- This repository holds only the project's own sources: the launcher and test
  scripts, the game-specific runtime glue (`src\`), the recompiler seeds and the
  build files.
