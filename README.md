# Hotsuma Vita: an unofficial PS Vita port of Shinobi (2002)

<p align="center"><img src="docs/cover.jpg" alt="Shinobi cover art" width="400"></p>

Version 0.0.1 (alpha).

An unofficial fan port of Shinobi (PlayStation 2, 2002, USA version SLUS-20459) to the PlayStation Vita. It is not
affiliated with or endorsed by SEGA or Overworks. This repository holds no game code or game data: the port is built from your
own disc dump, and the game's files are read from that dump at run time.

How it works: the PS2 game code (EE) is statically recompiled to C; the VU1 microcode is recompiled too; the
GS, IOP, SPU2, IPU and DMA hardware are reimplemented or emulated on the Vita. This is not a fully native port.

<p align="center">
<img src="docs/screens/01.jpg" width="32%">
<img src="docs/screens/02.jpg" width="32%">
<img src="docs/screens/03.jpg" width="32%"><br>
<img src="docs/screens/04.jpg" width="32%">
<img src="docs/screens/05.jpg" width="32%">
<img src="docs/screens/06.jpg" width="32%"><br>
<img src="docs/screens/07.jpg" width="32%">
<img src="docs/screens/08.jpg" width="32%">
<img src="docs/screens/09.jpg" width="32%"><br>
<img src="docs/screens/10.jpg" width="32%">
<img src="docs/screens/11.jpg" width="32%">
<img src="docs/screens/12.jpg" width="32%">
</p>

## What you need
- A PS Vita (or PS TV) with HENkaku/Enso. No plugins are needed.
- Your own copy of Shinobi (USA) on disc, and a PC to dump it.

## Dumping your own disc
1. Make an ISO image of your Shinobi (USA) disc with any disc imaging tool (for example ImgBurn on Windows, or
   `dd if=/dev/sr0 of=shinobi.iso bs=2048` on Linux).
2. Copy the ISO to `ux0:data/shinobi/` on the Vita. Any file name ending in `.iso` works.
3. Install the vpk with VitaShell. If no ISO is found, the game shows where it goes.

## Controls
| Vita | PS2 |
|---|---|
| D-pad, left stick, right stick | D-pad, left stick, right stick |
| Cross, Circle, Square, Triangle | the same buttons |
| L, R | L1, R1 |
| Front touch, top half: left / right | L2 / R2 |
| Rear touch: left / right half | L3 / R3 (can be turned off) |
| START, SELECT | START, SELECT |

## Settings
Hold L + R while the game starts to open the settings screen:
- Widescreen 16:9 (wider view; the round HUD is kept round, menus stretch)
- Movies on/off
- Mono sound (both speakers play the whole mix)
- Rear touch = L3 / R3 on/off

Each setting is a file in `ux0:data/shinobi/` (WIDE.txt, NOMOVIE.txt, MONO.txt, NOREAR.txt); the screen only creates or
deletes them. Saves go to the emulated memory card in `ux0:data/shinobi/mc0/`.

Optional plugins: none are needed. CapUnlocker's 4th CPU core is detected (using it is not tested yet); an overclock
plugin's clock is read back and logged. Neither is required, and the table below uses neither.

## Performance
Target: 60 FPS, the PS2 original's rate, on a stock Vita (444 MHz CPU, 3 cores, normal GPU clock, native 960x544).
Measured with the built-in test bot playing each area, 16:9 on. Below 60 is slowdown and is listed as a known issue.

Vita model: (fill in). Clock: 444 MHz, no plugins. Average over all measured areas: 55.2 FPS.
Measured on the build just before 0.0.1; its one later change made the two areas checked again about 1.5% faster.

| Level | Area 0 | Area 1 | Area 2 | Area 3 |
|---|---|---|---|---|
| 1 | 59.1 | 58.3 | 58.5 | 56.9 |
| 2 | 47.3 | 46.1 | 44.3 | 46.6 |
| 3 | 58.2 | 53.2 | 58.7 | 57.3 |
| 4 | 54.0 | 50.3 | 59.3 | 59.0 |
| 5 | 58.8 | 58.3 |  | 59.4 |
| 6 | 59.3 | 57.8 |  | 54.0 |
| 7 | 51.4 | 55.4 |  | 55.9 |
| 8 | 59.4 |  | 59.3 | 49.8 |

Levels 5, 6 and 7 have no area 2, and level 8 has no area 1.

## Known issues
- Several areas run below 60 FPS (see the table). Level 2 is limited by the GPU (pixel fill of its mist layers);
  the others by the CPU.
- Level 4 area 2 and level 5 area 0 stutter during play: about 20 short pauses of around 0.15 s each. Under investigation.
- Not yet checked by hand on the Vita: a full playthrough, every boss, saving progress after a level.

## Building from source
Needs VitaSDK, Python 3, a C compiler for the PC test build, and your own disc dump. Everything made from the game is generated on
your machine from your own files and must never be shared: `gen/`, `host/kftrs.h`, `host/vurec.c`, `host/vurec_neon.c`, `vu/`.
1. Copy `SLUS_204.59` from your disc into `disc/`. Create `local.env` (not in git) with your paths:
   `export VITASDK="$HOME/vitasdk"` and `export SHINOBI_ISO="/path/to/your/disc.iso"`.
2. `tools/ffmpeg.sh <ffmpeg-7.1.1 source dir>` builds the static FFmpeg parts used for movies into `third_party/ffmpeg`.
3. `./re.sh` recompiles the game code from `disc/SLUS_204.59` into `gen/`.
4. `python3 -I tools/mkkftrs.py > host/kftrs.h` (needs `gen/`).
5. VU code: `python3 -I tools/vurec.py host/vurec.c vu/vuimg_*.bin` (and the NEON version into `host/vurec_neon.c`). The `vu/` images
   are dumped from the game by PC runs over every area (`VUDUMP=1`, merged with `tools/vumerge.py`). This is not scripted yet for a fresh
   checkout, so for now this step needs help from the developers.
6. `./mk.sh host` builds the PC test build; `RELEASE=1 ./mk.sh vita` builds `build/shinobi.vpk` without the test tools.

## Thanks
Drawing on the Vita goes through [vitaGL](https://github.com/Rinnegatamante/vitaGL) by Rinnegatamante, with its shader compiler
[vitaShaRK](https://github.com/Rinnegatamante/vitaShaRK) and [math-neon](https://github.com/Rinnegatamante/math-neon). This port would
not draw a single frame without them: thank you. Also built with [VitaSDK](https://vitasdk.org). The widescreen HUD follows the work in
[Shinobi-PS2-Recomp](https://github.com/TheRealAfsan/Shinobi-PS2-Recomp).

## Credits
Every outside piece this port uses or adapts, and where it came from:
- Recompilation: done with AI assistance ([Claude](https://www.anthropic.com/claude), by Anthropic).
- Vita drawing: [vitaGL](https://github.com/Rinnegatamante/vitaGL) by Rinnegatamante, LGPL-3.0 (linked from VitaSDK).
- Shader compiling for vitaGL: [vitaShaRK](https://github.com/Rinnegatamante/vitaShaRK) by Rinnegatamante, LGPL-3.0.
- Fast float maths for vitaGL: [math-neon](https://github.com/Rinnegatamante/math-neon) by Lachlan Tychsen-Smith, Vita build by
  Rinnegatamante, MIT.
- Shader compiler extension used by vitaShaRK: [SceShaccCgExt](https://github.com/bythos14/SceShaccCgExt) by bythos14, LGPL-2.1.
- Hooks used by SceShaccCgExt: [taiHEN](https://github.com/yifanlu/taiHEN) by yifanlu, MIT.
- Toolchain: [VitaSDK](https://vitasdk.org).
- Widescreen HUD (which HUD pieces to move, anchoring each to its screen side, leaving the boss bar alone, narrowing X in the 2D
  vertex copies): [Shinobi-PS2-Recomp](https://github.com/TheRealAfsan/Shinobi-PS2-Recomp) by TheRealAfsan,
  `devilkings-fork/ps2xRuntime/src/lib/ps2_hud_mod.cpp` and `scripts/runner_patches.py` (section 18), commit
  06b9761a20617d8cad2b48817f146a67aea1e1a8, GPL-3.0. Reimplemented in `host/host.c` (`hud_*`).
- 16:9 widescreen value (AdjustDisplayGameAspect horizontal scale 1.0 -> 0.75): [PCSX2 patches](https://github.com/PCSX2/pcsx2_patches),
  `patches/SLUS-20459_BFCC3E7E.pnach` by nemesis2000, commit efd872286d9b2ae77530b82fbc56a3110caad960.
- Movie decoding on the Vita: [FFmpeg](https://ffmpeg.org) 7.1.1 (mpeg1video decoder, mpegvideo parser, libavutil),
  LGPL-2.1-or-later, built static by `tools/ffmpeg.sh`.
- Movie decoding on the PC test build: [pl_mpeg](https://github.com/phoboslab/pl_mpeg) by phoboslab, commit
  c871f2be022ece7ef4f64230b4fb8e1fb9eb6023, MIT (`third_party/pl_mpeg.h`).
- Music and voices: the ADX decoder in `host/snd.c` was written from the format notes of
  [vgmstream](https://github.com/vgmstream/vgmstream).
- Reference for checking the picture during development: [PCSX2](https://pcsx2.net).
- Settings screen font: Noto Sans Mono Bold, Copyright 2022 The Noto Project Authors
  (https://github.com/notofonts/latin-greek-cyrillic), [SIL Open Font License 1.1](https://scripts.sil.org/OFL), rasterised into
  `host/font.h`.

## License
GPL-3.0 (see LICENSE), with source, because parts are adapted from GPL-3.0 projects. The libraries above keep their own licenses.

Shinobi is a trademark of SEGA. This is a non-commercial fan project.
