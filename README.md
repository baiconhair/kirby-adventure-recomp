# Kirby's Adventure (USA) — Native PC Recompilation

A static recompilation of **Kirby's Adventure (USA)** for PC (Linux x86_64), recompiling the original NES 6502 machine code into native C functions using the [NESRecomp](https://github.com/mstan/nesrecomp) framework.

This project executes the game's actual 6502 code directly on the host CPU without an emulator, delivering uncapped performance (>550 FPS), cycle-accurate hardware subsystems (MMC3 Mapper 4, PPU, APU), and modern input support.

---

## Features

- **No CPU Emulation**: All 6502 instructions are statically recompiled to native C translation units.
- **Accurate MMC3 Support**: Custom `$D805` trampoline (`TRAMP_MMC3_REGION`) with inline arguments, runtime bank switching, and indirect vector continuations.
- **Modern Hardware Integration**:
  - Full SDL2 rendering and audio.
  - Automatic gamepad support (Xbox, PlayStation, Nintendo Switch, generic USB controllers).
  - Battery-backed SRAM saving (`saves/kirbys_adventure_usa.srm`).
- **High Performance**: Over 550 FPS uncapped execution on standard desktop CPUs with zero dispatch misses.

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
