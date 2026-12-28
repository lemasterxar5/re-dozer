<div align="center">

<img src="assets/banner.png" alt="Re-Dozer" width="100%">

### A drilling classic, natively recompiled for Nintendo Switch

![Platform](https://img.shields.io/badge/platform-Nintendo%20Switch-f48426?style=flat-square)
![GPU](https://img.shields.io/badge/GPU-deko3d-30b0b0?style=flat-square)
![Code](https://img.shields.io/badge/C%2B%2B20%20%2B%20Rust-6e7c9c?style=flat-square)
![License](https://img.shields.io/badge/license-MIT%20or%20Apache--2.0-2b1c4a?style=flat-square)

[Features](#features) · [Building](#building) · [Controls](#controls) · [How it works](#how-it-works) · [Status](#status) · [Credits](#credits)

</div>

---

**Re-Dozer** is an unofficial port of *Drill Dozer* (Game Boy Advance) to Nintendo Switch. It is not an emulator with the
game inside: the cartridge's code is translated to C and compiled for the console's processor, and the whole picture is
drawn on the GPU with deko3d.

> [!IMPORTANT]
> **There is no ROM, no NRO and no game code here.** You need your own copy of the European version, and your PC generates
> the missing part from it.

## Features

| | |
|---|---|
| **True 16:9** | Shows more of the level at the sides. Nothing is stretched |
| **Fluid motion** | Draws the positions in between at the display's refresh rate, without speeding up the game |
| **3D voxel mode** | Turns every level into a diorama with depth and shadows. The right stick moves the camera |
| **720p and 1080p** | Handheld and docked, switching automatically |
| **6 save states** | Plus one more to undo the last load |
| **Cheats** | Energy, gears, mid-air jumps, treasures, areas and more |
| **Five languages** | English, Spanish, German, French and Italian, in the menu and in the game |
| **Your kind of picture** | Integer scaling, GBA colours and a pixel grid |
| **Overlays** | Publishes the data that Status Monitor, FPSLocker and ReverseNX-RT read through SaltyNX |

## Building

These steps are for Windows, from **Git Bash**.

**1. Install the tools**

- [devkitPro](https://devkitpro.org/wiki/Getting_Started) with the `switch-dev` group (devkitA64, libnx, deko3d, uam)
- [Rust](https://rustup.rs) and its target for the console: `rustup target add aarch64-unknown-none`
- CMake 3.21 or later, and Ninja

If something is not in your `PATH`, or devkitPro is not in `C:/devkitPro`, set the variables listed in `tools/env.sh`.

**2. Prepare and build**

```bash
git clone https://github.com/lemasterxar5/re-dozer
cd re-dozer
bash scripts/setup.sh                         # downloads gba-recomp and applies the changes
bash scripts/generate.sh "path/to/your-rom.gba"  # translates your ROM to C
bash scripts/build.sh                         # builds the NRO
```

The first build takes about 10 minutes; later ones take seconds.

The ROM has to be the European one (En, Fr, De, Es, It). The script checks its SHA-256:

```
e6cc0b5212ab52d592b8ee6a536c228759fbf783c4da3b7bfe726099b2fc20b3
```

**3. Copy it to the console**

```
sdmc:/switch/drilldozer/
├── drilldozer.nro     from dist/switch/drilldozer/
└── your-rom.gba       any name will do
```

> [!WARNING]
> The NRO and the `generated/c` folder contain code from the game. They are for your personal use: do not share them or
> push them to a fork.

## Controls

| Switch | Game |
|---|---|
| **A** / **B** or **Y** | A / B |
| **L** or **ZL** / **R** or **ZR** | Spin the drill |
| **+** / **−** | Start / Select |
| **L3** or **R3**, or hold **−** for a second | Port menu |
| Right stick | Voxel mode camera |

## How it works

```mermaid
flowchart LR
    ROM[/Your ROM/] --> R[dozer-recomp] --> C[C code] --> NRO[[drilldozer.nro]]
    RS[dozer-core<br/>memory, sound, timers] --> NRO
    SW[switch<br/>deko3d, menu, audio] --> NRO
```

- **CPU.** `dozer-recomp` translates the ROM's blocks of code, using the addresses in `generated/seeds`.
- **GPU.** Shaders draw the backgrounds and sprites at several times the original resolution.
- **Fluid motion.** The game keeps running at 60 steps per second. The port works out what has moved and draws it at the
  position in between.
- **Voxels.** The depth comes from the game's own collision grid. A short ray walk, split into screen tiles, skips the
  work wherever there is no relief.

| Folder | Contents |
|---|---|
| [`switch/`](switch) | The console program and its shaders |
| [`rs/`](rs) | The Rust core and the ROM translator |
| [`bench/`](bench) | PC test bench: compares the port with an interpreter and a software PPU |
| [`patches/`](patches) | The changes made to gba-recomp |

## Status

Measured on a docked Switch at 1080p, in voxel mode, over 18 minutes of play:

| | Average | Available at 60 fps |
|---|---|---|
| CPU | 2.6 ms | 16.7 ms |
| GPU | 9.8 ms | 16.7 ms |

**Still to check or improve**

- [ ] Measure the 2D mode on a 120 Hz display. The voxel mode stays at 60 fps on purpose.
- [ ] Finish the game from start to end on the console.
- [ ] Six rooms without a collision grid are shown in 2D inside the voxel mode.
- [ ] In voxel mode, the relief gives away some camouflaged blocks.
- [ ] Try the shaders built with the official `uam` on the console. They work in an emulator; the console has only run
      those from a modified version (`UAM` variable).

## Credits

- [**gba-recomp**](https://github.com/JRickey/gba-recomp) by JRickey: the recompiler and GBA core that everything stands on.
- [**devkitPro**](https://devkitpro.org), libnx and deko3d.
- [**emerald-3ds**](https://github.com/ZallaxDev/emerald-3ds) by ZallaxDev: the inspiration for the voxel mode.
- The GBA colour formula is by Talarubi and byuu.

## License and legal notice

The code in this repository is available under the [MIT](LICENSE-MIT) or [Apache 2.0](LICENSE-APACHE) license, at your
option. `patches/` modifies gba-recomp, which keeps its own [authorship and license](patches/LICENSE-MIT).

This is a non-profit fan project, **not affiliated with or endorsed by Nintendo or Game Freak**. *Drill Dozer*,
*Game Boy Advance* and *Nintendo Switch* belong to their respective owners. The banner and the icon are original.
