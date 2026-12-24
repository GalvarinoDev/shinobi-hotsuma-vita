# Hotsuma Vita: an unofficial PS Vita port of Shinobi (2002)

<p align="center"><img src="docs/cover.jpg" alt="Shinobi cover art" width="400"></p>

Version 0.0.2 (alpha).

A port of the sequel, Nightshade, is still being made. It will be available at
https://github.com/GalvarinoDev/nightshade-hibana-vita

An unofficial fan port of Shinobi (PlayStation 2, 2002, USA version SLUS-20459) to the PlayStation Vita. It is not
affiliated with or endorsed by SEGA or Overworks. There is no game code or game data in this repository. You build the port from
your own disc dump, and it reads the game's files from that dump while it runs.

The PS2 game code (EE) and the VU1 microcode are statically recompiled to C, and some of the busiest parts of both are rewritten for
the Vita. The GS, IOP, SPU2, IPU and DMA hardware is reimplemented or emulated, so this is not a fully native port.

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
<p align="center"><img src="docs/controls.png" alt="Shinobi's controls on the Vita"></p>

| Vita | PS2 |
|---|---|
| D-pad, left stick, right stick | D-pad, left stick, right stick |
| Cross, Circle, Square, Triangle | the same buttons |
| L, R | L1, R1 |
| Front touch, top half: left / right | L2 / R2 |
| D-pad Up / Down, in play only | L2 (cast ninjutsu) / R2 (switch lock-on target); can be turned off. D-pad Left / Right still choose the ninjutsu |
| Rear touch, not its edges | R2 (off by default, see the settings) |
| START, SELECT | START, SELECT |

## Settings
Hold L + R while the game starts to open the settings screen:
- Widescreen 16:9 (wider view; the round HUD stays round, menus stretch)
- Movies on/off
- Mono sound (both speakers play the whole mix)
- D-pad Up / Down as L2 / R2 in play on/off (off = as on the PS2)
- Rear touch = R2 on/off
- Camera: invert left/right and invert up/down, each on its own (off by default). Menus are not affected
- Faster level 2 mist (off by default): draws level 2's mist at half size and adds it to the picture once. That level runs
  faster, but the mist edges are a little softer

Each setting is a file in `ux0:data/shinobi/` (WIDE.txt, NOMOVIE.txt, MONO.txt, NODPADLR.txt, REAR.txt, INVX.txt,
INVY.txt, HMIST.txt); the screen only creates or deletes them. Saves go to the emulated memory card in `ux0:data/shinobi/mc0/`.

Two kinds of plugin are optional. The game detects CapUnlocker's 4th CPU core (using it is not tested yet), and with an overclock
plugin it reads back the clock and logs it. The table below was measured without either.

## Performance
The target is 60 FPS, the PS2 original's rate, on a stock Vita (444 MHz CPU, 3 cores, normal GPU clock, native 960x544).
Anything below that is slowdown.

These numbers come from a PCH-1100 (first model, OLED screen, 3G version) at 444 MHz, with no overclock or extra-memory plugins and
16:9 on. The built-in test bot played each area once, for about two minutes. The average over all 28 areas is 59.1 FPS, up from 55.2
in 0.0.1.

| Level | Area 0 | Area 1 | Area 2 | Area 3 |
|---|---|---|---|---|
| 1 | 60.0 | 59.8 | 59.6 | 59.8 |
| 2 | 58.0 | 56.0 | 57.8 | 59.1 |
| 3 | 60.0 | 59.0 | 59.7 | 59.8 |
| 4 | 59.2 | 57.3 | 60.0 | 60.0 |
| 5 | 59.8 | 59.6 |  | 60.0 |
| 6 | 60.0 | 59.8 |  | 58.6 |
| 7 | 57.4 | 59.5 |  | 59.3 |
| 8 | 60.0 |  | 60.0 | 56.7 |

Levels 5, 6 and 7 have no area 2, and level 8 has no area 1. The test bot's own path search sometimes pauses the game, mostly in level 4
area 2 and level 5 area 0 (about 0.15 s each time). The bot is not in the normal package.

## Known issues
- Several areas run below 60 FPS, and level 2 area 1 is the slowest. Most of the lost time in the slowest ones is CPU work: turning the game's PS2 drawing lists into something the Vita can draw.
- The picture can freeze for about half a second, once or twice an hour in long test runs. This version has a
  likely fix. It ran for an hour without a freeze, but that is too short to be sure.
- Level 3 area 0 has some static in the sound, most likely because the mix gets too loud and clips.
- Nobody has checked these by hand on the Vita yet: a full playthrough, every boss, saving progress after a level.

## Building from source
You need VitaSDK, Python 3, a C compiler for the PC test build, and your own disc dump. The build generates these from your own
game files, so never share them: `gen/`, `host/kftrs.h`, `host/kco_gen.h`, `host/kpk_gen.h`, `host/vurec.c`, `host/vurec_neon.c`, `vu/`.
1. Copy `SLUS_204.59` from your disc into `disc/`. Create `local.env` (not in git) with your paths:
   `export VITASDK="$HOME/vitasdk"` and `export SHINOBI_ISO="/path/to/your/disc.iso"`.
2. `tools/ffmpeg.sh <ffmpeg-7.1.1 source dir>` builds the static FFmpeg parts used for movies into `third_party/ffmpeg`.
3. `tools/fresh.sh vita` does the rest: it recompiles the game code into `gen/`, makes `host/kftrs.h`, builds the PC test build, plays the
   start of every area with it to collect the VU1 microcode (`vu/`), turns that into C, and builds `build/shinobi.vpk` without the test
   tools. Without `vita` it stops at the PC build.
   This takes about an hour on a 12-thread PC. VU1 code that never came up in those short runs is interpreted on the Vita, which looks
   the same but is slower there, so a few effects can cost more than in the table above.
4. After changing the source: `./re.sh` if the recompiler changed, `./mk.sh host` for the PC test build, `RELEASE=1 ./mk.sh vita` for the
   package.

## Tools
Most of `tools/` is made for this game, but parts may help with other PS2 ports:
- `recomp.py` (EE code to C), `vurec.py` (VU1 microcode to C), `vudis.py` (VU1 disassembler) and `chain.py` / `wobj.py` (what is in a
  picture's drawing list).
- `armtest/` runs a small piece of the Vita's NEON code on the PC under qemu-arm and compares it with the original.
- `order.py`, `pgo-get.sh` and `profcat.py` deal with code layout, branch counts and profiles.
- `art.py` and `manual.py` put your own cover pictures and booklet scan into a package for yourself. Don't share those packages.

## Thanks
Drawing on the Vita goes through [vitaGL](https://github.com/Rinnegatamante/vitaGL) by Rinnegatamante, with its shader compiler
[vitaShaRK](https://github.com/Rinnegatamante/vitaShaRK) and [math-neon](https://github.com/Rinnegatamante/math-neon). This port would
not draw a single frame without them, so thank you. Thanks also to [VitaSDK](https://vitasdk.org), which it is built with, and to
[Shinobi-PS2-Recomp](https://github.com/TheRealAfsan/Shinobi-PS2-Recomp), whose work the widescreen HUD follows.

Early test builds also linked [kubridge](https://github.com/TheOfficialFloW/kubridge). They no longer do, and you don't need the
plugin, but thank you to TheFloW, who created it, and to bythos14, who maintains
[the extended version](https://github.com/bythos14/kubridge) that comes with VitaSDK.

## Credits
The outside work this port uses or adapts:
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
- Recompilation: done with AI assistance ([Claude](https://www.anthropic.com/claude), by Anthropic).

## License
GPL-3.0 with source (see LICENSE), because parts are adapted from GPL-3.0 projects. The libraries above keep their own licenses.

Shinobi is a trademark of SEGA. This is a non-commercial fan project.
