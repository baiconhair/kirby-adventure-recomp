# Kirby's Adventure (USA) — Native Static Recompilation

A static recompilation of **Kirby's Adventure (USA)** for Linux x86_64 and Android, translating the original NES 6502 machine code into native C11 functions using the [NESRecomp](https://github.com/mstan/nesrecomp) framework.

This project executes the game's actual 6502 logic natively on the host CPU without CPU emulation, achieving **>1,139 FPS (SDL)** and **>1,376 FPS (Headless)** uncapped on standard desktop CPUs (see [BENCHMARK_BASELINE.md](BENCHMARK_BASELINE.md)), cycle-accurate hardware subsystems (MMC3 Mapper 4, PPU, APU), and modern gameplay & visual enhancements.

> **Experimental / Work in Progress:** This project is **experimental and actively in development (WiP)**. Features, CLI flags, configuration keys, and save/savestate compatibility may change between releases, and visual/gameplay edge cases may still occur (especially with optional enhancements such as Widescreen, WideActors, Water Reflections, and Jump Assist).
>
> **Legal Disclaimer:** This repository does **not** include or distribute any copyrighted ROMs, BIOS files, or assets owned by Nintendo or HAL Laboratory. You must provide your own legally dumped copy of **Kirby's Adventure (USA).nes** (PRG0 — full iNES `.nes` file: 786,448 bytes, CRC32 `0x4F20B058`; headerless No-Intro CRC32 `0xD7794AFC`) to generate and run the game.

---

## Features

- **Native Execution (No CPU Emulation)**: All 6502 code is statically recompiled into 102 split C11 bank translation units with partitioned per-bank dispatch tables.
- **Accurate MMC3 Support**: Custom `$D805` trampoline (`TRAMP_MMC3_REGION`), runtime bank switching, `$C0BE` `absorb_jsr_ret`, and Bank 17 indirect continuations.
- **High Performance**: **1,139.1 FPS (SDL)** / **1,376.3 FPS (Headless)** uncapped (**4.81x** over initial baseline), with selective LTO, optional Fast APU audio batching, and 2-stage PGO (`make pgo`).
- **Multi-Platform**:
  - **Linux x86_64** with SDL2 rendering/audio and automatic gamepad support (Xbox, PlayStation, Switch, generic USB).
  - **Headless** build (`kirby_recomp_headless`) with zero SDL2 dependency for automated testing and benchmarking.
  - **Android** port (`android/`) with SDL2, JNI bridge, sleek touch overlay, and in-game QuickMenu carousel for all enhancements.
  - Battery-backed SRAM saving (`saves/kirbys_adventure_usa.srm`).
- **Visual, Audio & Gameplay Enhancements**:
  - **Widescreen (16:9 / 21:9 / Fit)** (`kirby_widescreen_renderer.c`) with 100% bit-exact 4:3 simulation determinism, zoom modes (`100%` 240p, `115%` 208p, `125%` 192p), and optional HUD expansion / margin fill.
  - **Clean Scrolling**: eliminates horizontal scroll-seam artifacts in both 4:3 and widescreen with zero simulation divergence.
  - **WideActors** (`kirby_wide_actors.c`): expanded actor spawning, 16-bit metasprite shadow OAM, Warp Star bounds, and culling windows for widescreen margins.
  - **Smooth Sprites** (`kirby_sprite_interpolator.c`): smooth fade-in/fade-out dissolve interpolation for sprite spawns and edge despawns.
  - **Planar Water Reflections** (`kirby_reflections.c`): real-time planar water reflections driven by the game's Bank `0x12` collision table and pre-IRQ sprite layer.
  - **Directional Spatial Stereo SFX** (`kirby_spatial_sfx.c`): stereo panning for sound effects based on on-screen actor/event positions.
  - **No-Slowdown Mode (CPU Overclock)**: eliminates original hardware slowdown without altering audio pitch, video timing, or MMC3 raster splits.
  - **Jump Buffer & Coyote Time** (`kirby_jump_assist.c`): optional platforming assists (off by default for 100% stock NES determinism).

---

## Requirements

- **Linux x86_64** (Ubuntu / Debian or compatible)
- **GCC / Clang** supporting C11
- **GNU Make**
- **Python 3** (used by `apply_patches.sh` / `patches/patch_generated.py`)
- **SDL2 development libraries** (`libsdl2-dev` or `libSDL2-2.0.so.0`) — not required for `make headless`
- A legally dumped copy of **Kirby's Adventure (USA).nes** (PRG0 — full iNES `.nes` file: 786,448 bytes, CRC32 `0x4F20B058`; headerless No-Intro CRC32 `0xD7794AFC`)

---

## Building

1. Clone with submodules initialized:
   ```bash
   git submodule update --init --recursive
   ```

2. Place your legally dumped `Kirby's Adventure (USA).nes` in the project root (or pass `ROM=...`) and generate the recompiled C sources + apply all enhancement hooks:
   ```bash
   make generate ROM="Kirby's Adventure (USA).nes"
   ```
   This compiles `nesrecomp/NESRecomp`, runs static recompilation using `game.toml`, and idempotently applies & verifies all enhancement hooks via `./apply_patches.sh` (`patches/patch_generated.py`).

3. Build the native executable:
   ```bash
   make -j$(nproc)
   ```

### Additional Build Targets

- `make headless -j$(nproc)`: Builds `kirby_recomp_headless` with zero SDL2 dependency.
- `make pgo`: Builds `kirby_recomp` with 2-stage Profile-Guided Optimization using `tests/inputs/vv_gameplay.inp`.
- `make apply-patches`: Re-applies and verifies all `generated/` enhancement hooks idempotently.
- `make android`: Builds the Android debug APK (`android/app/build/outputs/apk/debug/`). Requires JDK 17 + Android SDK/NDK 26.1 configured via environment variables (`JAVA_HOME`, `ANDROID_HOME`, `ANDROID_NDK_HOME`) or a local `toolchain/` directory (see `android_env.sh`).

---

## Running

Launch the game using the helper script:
```bash
./run_kirby.sh
```

Or run the binary directly:
```bash
./kirby_recomp "Kirby's Adventure (USA).nes"
```

### Controls

| Action | Keyboard | Gamepad |
|---|---|---|
| **D-Pad** | Arrow Keys | D-Pad / Left Analog Stick |
| **A (Jump / Fly)** | `Z` | A / B |
| **B (Inhale / Spit)** | `X` | X / Y |
| **Start** | `Return` (Enter) | Start |
| **Select** | `\` (Backslash) | Back / Select |

Keybindings can be customized in `keybinds.ini`.

---

## Enhancements & CLI Options

### Widescreen, Clean Scrolling, WideActors & Smooth Sprites

- **Widescreen**: `--widescreen [16:9|21:9|fit]` (default `16:9`) or `NESRECOMP_WIDESCREEN=1`.
- **Margin Style (Out-of-Bounds Fill)**: `--margin-style <off|fade|border|mist|raw>` (or `0..4`) or `MarginStyle = fade` under `[Enhancements]` in `config.ini` to control how out-of-bounds lateral margins are rendered in widescreen.
- **Expand HUD**: `--expand-hud [0|1]` (default `1`) or `ExpandHud = 1` under `[Enhancements]` in `config.ini` to extend the HUD border into widescreen margins.
- **Clean Scrolling**: `--clean-scrolling [0|1]` (default `1`) or `CleanScrolling = 1` under `[Enhancements]` in `config.ini`.
- **WideActors**: `--wide-actors [0|1]`, `NESRECOMP_WIDE_ACTORS=1`, or `WideActors = 1` under `[Enhancements]` in `config.ini`.
- **Smooth Sprites**: `--smooth-sprites [0|1]`, `NESRECOMP_SMOOTH_SPRITES=1`, or `SmoothSprites = 1` under `[Enhancements]` in `config.ini`.
- **Fast APU**: `--fast-apu [0|1]` or `FastApu = 1` under `[Audio]`/`[Enhancements]` in `config.ini`.

### Planar Water Reflections

- **CLI Flags**: `--water-reflections [0|1]` / `--reflections`, `--no-water-reflections` / `--no-reflections` (default `0`).
- **Configuration (`config.ini`)**: `Reflections = 0` (or `WaterReflections`) under `[Enhancements]`.

### Directional Spatial Stereo SFX

- **CLI Flags**: `--stereo-sfx [0|1]` (default `0`), `--no-stereo-sfx`, `--stereo-sfx-width <0..100>` (default `75`).
- **Configuration (`config.ini`)**: `StereoSfx = 0` and `StereoSfxWidth = 75` under `[Audio]`.

### No-Slowdown Mode (CPU Overclock)

Provides extra CPU cycles per frame inside a post-NMI frozen-time window so intensive scenes run at full speed without altering APU pitch, video timing, or MMC3 raster splits.

- **Configuration (`config.ini`)**: `NoSlowdown = 1`, `OverclockPercent = 100` under `[Enhancements]`.
- **CLI Flags**: `--overclock <pct>` (`0` disables, `100` = +29,781 bonus cycles), `--lag-report <path|->`, `--settings [1|0|toggle]`.
- **Environment Override**: `NESRECOMP_OVERCLOCK=<pct>`.

### Jump Buffer & Coyote Time

Optional platforming assists (disabled by default for 100% stock NES determinism):
- **Jump Buffer**: Remembers an **A** button press up to $N$ frames (`0..15`) before landing and jumps immediately upon touching the ground.
- **Coyote Time**: Keeps grounded jump active for $K$ frames (`0..15`) after running off a ledge.
- **Configuration (`config.ini`)**: `JumpBuffer = 0`, `CoyoteTime = 0` under `[Enhancements]`.
- **CLI Flags**: `--jump-buffer [frames]` / `--jump-buffer=<0..15>`, `--coyote-time [frames]` / `--coyote-time=<0..15>`.
- **Environment Overrides**: `NESRECOMP_JUMP_BUFFER=<0..15>`, `NESRECOMP_COYOTE_TIME=<0..15>`.

---

## Verification & Benchmarks

Run the full determinism & widescreen verification suite (4:3 baseline, 16:9 simulation determinism, column oracle, WideActors, and CleanScrolling):
```bash
./test_determinism.sh
```

Run a headless smoke test (600 frames):
```bash
./kirby_recomp_headless "Kirby's Adventure (USA).nes" --smoke 600 --smoke-interval 60
```

Run an uncapped performance benchmark (1,000 frames after 300-frame warmup):
```bash
./kirby_recomp_headless "Kirby's Adventure (USA).nes" --benchmark 1000 --benchmark-warmup 300 --input tests/inputs/vv_gameplay.inp
```

---

## License

Licensed under the **PolyForm Noncommercial License 1.0.0** — see [LICENSE](LICENSE).
