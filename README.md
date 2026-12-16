# Kirby's Adventure (USA) — Native PC Recompilation

A static recompilation of **Kirby's Adventure (USA)** for PC (Linux x86_64), recompiling the original NES 6502 machine code into native C functions using the [NESRecomp](https://github.com/mstan/nesrecomp) framework.

This project executes the game's actual 6502 code directly on the host CPU without an emulator, delivering uncapped performance (>550 FPS), cycle-accurate hardware subsystems (MMC3 Mapper 4, PPU, APU), and modern input support.

---

## Features

- **No CPU Emulation**: All 6502 instructions are statically recompiled to native C translation units.
- **Accurate MMC3 Support**: Custom `$D805` trampoline (`TRAMP_MMC3_REGION`) with inline arguments, runtime bank switching, and indirect vector continuations.
- **Modern Hardware Integration**:
  - Full SDL2 rendering and audio (plus a headless build target with zero SDL2 dependency and an Android port).
  - Automatic gamepad support (Xbox, PlayStation, Nintendo Switch, generic USB controllers).
  - Battery-backed SRAM saving (`saves/kirbys_adventure_usa.srm`).
- **Widescreen & Visual Enhancements**:
  - **16:9 / 21:9 / Fit Widescreen** (`kirby_widescreen_renderer.c`) with bit-exact 4:3 simulation determinism and zoom modes (`100%` 240p, `115%` 208p, `125%` 192p).
  - **WideActors** (`kirby_wide_actors.c`): Expanded actor spawning and culling window for widescreen lateral margins.
  - **Smooth Sprites** (`kirby_sprite_interpolator.c`): Smooth fade-in/fade-out dissolve interpolation for sprite spawns and edge despawns.
- **High Performance**: Over 550 FPS uncapped execution on standard desktop CPUs with zero dispatch misses, plus optional Fast APU audio batching and PGO builds.

---

## Requirements

- **Linux x86_64** (Ubuntu / Debian or compatible)
- **GCC / Clang** supporting C11
- **GNU Make**
- **SDL2 development libraries** (`libsdl2-dev` or `libSDL2-2.0.so.0`)
- A legally dumped copy of **Kirby's Adventure (USA).nes** (PRG0, CRC32 `0xD7794AFC`)

---

## Building

1. Ensure the submodule is initialized:
   ```bash
   git submodule update --init --recursive
   ```

2. Build the native executable:
   ```bash
   make -j$(nproc)
   ```

   `make`, `make headless`, and `make android` automatically verify and apply all enhancement patches under `patches/` via `./apply_patches.sh` before compiling `generated/`. If you regenerate `generated/` from a clean ROM dump on a new machine, run `./apply_patches.sh` (or `make apply-patches`) at any time to re-apply them idempotently.

   Additional build targets:
   - `make headless -j$(nproc)`: Builds `kirby_recomp_headless` without SDL2 dependencies.
   - `make pgo`: Builds `kirby_recomp` with Profile-Guided Optimization.
   - `make android`: Builds the Android debug APK (requires Android SDK/NDK configured via `android_env.sh`).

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

## Verification & Benchmarks

Run the full determinism & widescreen verification suite (4:3 baseline, 16:9 simulation determinism, column oracle, and WideActors):
```bash
./test_determinism.sh
```

Run a headless smoke test (600 frames):
```bash
./kirby_recomp "Kirby's Adventure (USA).nes" --smoke 600 --smoke-interval 60
```

Run an uncapped performance benchmark (1200 frames):
```bash
./kirby_recomp "Kirby's Adventure (USA).nes" --benchmark 1200 --benchmark-warmup 300
```

---

## Enhancements

### Widescreen, WideActors & Smooth Sprites

- **Widescreen**: `--widescreen [16:9|21:9|fit]` (default `16:9`) or `NESRECOMP_WIDESCREEN=1`.
- **WideActors**: `--wide-actors [0|1]`, `NESRECOMP_WIDE_ACTORS=1`, or `WideActors = 1` under `[Enhancements]` in `config.ini`.
- **Smooth Sprites**: `--smooth-sprites [0|1]`, `NESRECOMP_SMOOTH_SPRITES=1`, or `SmoothSprites = 1` under `[Enhancements]` in `config.ini`.
- **Fast APU**: `--fast-apu [0|1]` or `FastApu = 1` under `[Audio]`/`[Enhancements]` in `config.ini` for sample-rate batched audio synthesis.
- **Verification Flags**: `--test-determinism`, `--test-column-oracle`, `--widescreen-shots`.

### No-Slowdown Mode (CPU Overclock)

Kirby's Adventure on original hardware slows down during intensive scenes when the game logic exceeds the ~29,781 CPU cycles available in a frame. No-Slowdown mode provides extra CPU cycles per frame inside a post-NMI "frozen time" window, allowing the game's logic to finish every frame without altering APU pitch, video timing, or MMC3 raster splits.

- **Configuration (`config.ini`)**:
  ```ini
  [Enhancements]
  NoSlowdown = 1
  OverclockPercent = 100
  ```
- **CLI Flags**:
  - `--overclock <pct>`: Override overclock percentage on launch (`0` disables, `100` = +29,781 bonus cycles).
  - `--lag-report <path|->`: Output JSON lag-frame telemetry report to a file path or `-` for stdout.
  - `--settings [1|0|toggle]`: Inspect or update No-Slowdown mode in launcher configuration (opens dialog or applies CLI value).
  - **Environment Override**: `NESRECOMP_OVERCLOCK=<pct>`.

### Jump Buffer & Coyote Time

Optional platforming assists (disabled by default for 100% stock NES determinism):
- **Jump Buffer**: Remembers an **A** button press up to $N$ frames (`0..15`) before touching the ground and executes the jump immediately upon landing.
- **Coyote Time**: Keeps grounded jump active for $K$ frames (`0..15`) after stepping/running off a ledge.
- **Configuration (`config.ini`)**:
  ```ini
  [Enhancements]
  JumpBuffer = 0
  CoyoteTime = 0
  ```
- **CLI Flags**: `--jump-buffer [frames]`, `--no-jump-buffer`, `--coyote-time [frames]`, `--no-coyote-time`.
- **Environment Overrides**: `NESRECOMP_JUMP_BUFFER=<0..15>`, `NESRECOMP_COYOTE_TIME=<0..15>`.
