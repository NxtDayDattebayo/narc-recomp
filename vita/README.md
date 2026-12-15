# NARC on the PS Vita (bring-up)

Title ID **NARC00001** (or **NARC00002**, a second build that installs
next to it: `-DNARC_VITA_TITLEID=NARC00002`; its files are in
`ux0:data/NARC00002/`, its LiveArea name is "NARC (NARC00002)"). The real
game loop drawn on the Vita's GPU (sceGxm, xboxrecomp
`docs/technical/nv2a-gxm-backend.md`), sound from the emulated APU on
sceAudioOut, the Vita's buttons as the Xbox pad, and per-frame game-thread
timings in the log.

## The picture: libshacccg.suprx

The GPU back end compiles its shaders on the console with Sony's runtime
shader compiler, which has to be on the Vita as
`ur0:data/libshacccg.suprx` (or `ur0:data/external/libshacccg.suprx`). The
ShaRKF00D homebrew puts it there (it extracts it from the PlayStation Mobile
runtime on the console). Without it the status screen says
`gpu: GXM: no shader compiler (...)` and the game runs as before with the null
GPU: everything works, nothing is drawn. Compiled shaders are kept in
`ux0:data/NARC0000x/shader_cache/`, so each one compiles once (the log has a
`[GXM] compiled a ... shader` line for each). `RECOMP_NV2A_GXM=0` in
`config.ini` turns the back end off.

## Status screen and exit

While the game's own picture is not on screen (no shader compiler, the GPU
back end off, or before the first frame), the screen shows a status page,
updated four times a second: the boot stage, uptime, flips, the game
thread's ms per frame, the scene (`MIDIDENT`, `POVLOGO`, `FRONTHUI`, ...), the
audio path, the GPU back end (`gpu:`), and the last 40 log lines. While a movie plays (the Midway and
Point of View logos, the New Game cutscene, the attract demo) the screen shows
the movie itself, 4:3 at full height, with one status line over it. **Hold
START + SELECT for 3 s** to exit
cleanly (`[EXIT]` in the log). The Vita does not dim or sleep while it runs.

The log is written a line at a time with sceIo, no buffering: the first
line, `[BOOT] ... main entered`, is written before anything else, so an
empty log means the program never reached main. `[STAGE]` lines mark each
step of boot (config, XBE load, guest memory, APU, kernel init, kernel
bridge, dispatch table, game entry, first frame); `[THREAD]` each thread
start; `[HB]` a heartbeat every 2 s with the stage, scene and flips.

## Build (WSL, vitasdk)

```
export VITASDK=~/vitasdk PATH=~/vitasdk/bin:$PATH
cmake -S /mnt/p/Roberts Game Projects/recomps/PCPorts/narc-recomp -B ~/narc-vita/build_port \
      -DCMAKE_TOOLCHAIN_FILE=$VITASDK/share/vita.toolchain.cmake -DCMAKE_BUILD_TYPE=Release
make -C ~/narc-vita/build_port -j16          # -> narc.vpk, and narc_recomp (the ELF)
# the second title ID, in its own tree:
cmake -S /mnt/p/Roberts Game Projects/recomps/PCPorts/narc-recomp -B ~/narc-vita/build_port2 \
      -DCMAKE_TOOLCHAIN_FILE=$VITASDK/share/vita.toolchain.cmake -DCMAKE_BUILD_TYPE=Release \
      -DNARC_VITA_TITLEID=NARC00002
make -C ~/narc-vita/build_port2 -j16
```

What the Vita build uses (all automatic for `VITA`):

- the generated `--opt` code with every native on (`tools\regen_narc.ps1`),
  `RO_ASSUME_NO_PC24`, `-ffp-contract=off`;
- `RECOMP_GUEST_BLOCK`: guest memory is one 128 MB `sceKernelAllocMemBlock`
  block (RAM + contiguous window), device registers by call;
  `RECOMP_GUEST_SPLIT`: if the 128 MB block is refused, RAM and the window
  are two 64 MB blocks instead (the log says `guest block split`);
- `RECOMP_REG_CTX`: the guest registers are one struct per thread reached
  through the thread register (`include/xbox/recomp_regs.h`), not
  thread-locals; the runtime's other thread-locals go through our own
  `__emutls_get_address` (plat_vita.c), never pthreads;
- `plat_vita.c`: SceLibKernel threads (core affinity), lightweight mutexes and
  conditions, event flags, semaphores, sceIo, `sceKernelGetProcessTimeWide`;
- `-d ATTRIBUTE2=12` (the extended memory budget), a 1 MB main stack, a 64 MB
  newlib heap; every malloc/free is counted (`allocs` in the frame log).

## Files on the Vita: `ux0:data/NARC00001/` (or `NARC00002/`)

| Path | What |
|---|---|
| `game/default.xbe` | from the dump (`game_files\default.xbe`) |
| `game/Data/` | the whole `Data` folder from the dump (2.8 GB) |
| `config.ini` | settings (copy `vita\config.ini`; see below) |
| `UDATA/` | saves (made on first run) |
| `log.txt` | the log, rewritten each run |
| `shader_cache/` | compiled GPU shaders (made on first run; safe to delete) |

Not needed: `jarvos.xbe` and `classic/` (the bonus arcade game),
`extracted_tex/`, `narc_audio/`, `narc_vita/` and the `.wav`/`.json` files
in `game_files` (analysis output, not disc files).

## Settings: `config.ini`

The Vita has no environment variables: `RECOMP_` switches are read from
`ux0:data/NARC00001/config.ini` (`NAME=value`, `#` comments). The important
ones are in `vita\config.ini`: `RECOMP_FRAME_LOG`, `RECOMP_NATIVE=none` (all
natives off, for the on/off comparison), `RECOMP_HANG_DUMP`,
`RECOMP_CORE_GAME/GPU/AUDIO`, `RECOMP_APU_OUT` (on by default:
`RECOMP_APU_OUT=0` for silence).

## Controls

Left/right stick: left/right stick. Cross circle square triangle: A B X Y.
R: right trigger (shoot), L: left trigger. D-pad: d-pad. START: Start.
SELECT alone: Back (START + SELECT held 3 s exits). SELECT+L: White, SELECT+R: Black, SELECT+cross: left
stick click, SELECT+circle: right stick click.

## Reading the log

`[FRAME] flips 1201-1260 US_TUTOR: wall 33.4  blocked 15.1  spin 4.0  work 14.3 ms/frame (max 18.2)  allocs 0.0/frame`

`work` is the game thread's own time per frame; `blocked` is time in waits
and sleeps, `spin` is D3D's KickOff waiting on the GPU. The tag is the last
level/front-end/movie file opened (`MIDIDENT`/`POVLOGO` logos, `FRONTHUI`
title and menus, `US_TUTOR` the tutorial). `allocs` must stay 0 once a
stage is running.

`[HANG]` blocks: a stall of `RECOMP_HANG_DUMP` seconds without a frame
writes every guest thread's state (what it waits on, IRQL, the DPC queue).

## Crash dumps

A crash leaves `ux0:data/psp2core-<time>-<id>-eboot.bin.psp2dmp`. Read it with
[vita-parse-core](https://github.com/xyzz/vita-parse-core) and the ELF from the
same build (`narc_recomp`, staged as `P:\Roberts Game Projects\recomps\VitaPorts\narc\narc_recomp`):

```
pip install pyelftools
git clone https://github.com/xyzz/vita-parse-core ~/vita-parse-core
python3 ~/vita-parse-core/main.py psp2core-....psp2dmp ~/narc-vita/build_port/narc_recomp
```

It prints the crashing thread's registers and a stack symbolized against the
ELF (generated functions keep their `sub_XXXXXXXX` names, so the guest
function is named).
