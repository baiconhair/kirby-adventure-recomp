<div align="center">

# Kirby's Adventure (USA) — Native Static Recompilation

**A native C11 static recompilation of *Kirby's Adventure (USA)* for Linux x86_64, Windows x64, and Android**, built on the [NESRecomp](https://github.com/baiconhair/nesrecomp) framework.

[![Platform](https://img.shields.io/badge/Platform-Linux%20x64%20%7C%20Windows%20x64%20%7C%20Android-2ea44f?style=for-the-badge)](https://github.com/baiconhair/kirby-adventure-recomp)
[![Performance](https://img.shields.io/badge/Performance-3%2C516%20FPS%20SDL%204%3A3%20%7C%2015%2C511%20FPS%20Headless-00b8d4?style=for-the-badge)](BENCHMARK_BASELINE.md)
[![RecompLauncher](https://img.shields.io/badge/RecompLauncher-Ready-7c4dff?style=for-the-badge)](recomplauncher.json)
[![Status](https://img.shields.io/badge/Status-Experimental%20%2F%20WiP-f59e0b?style=for-the-badge)](#)
[![License](https://img.shields.io/badge/License-PolyForm%20Noncommercial%201.0-blue?style=for-the-badge)](LICENSE)

<br>

<img src="docs/media/showcase_towers_3d.gif" alt="Kirby's Adventure Recomp — 16:9 Widescreen Double 3D Towers with Fireball" width="840">

*Native 16:9 widescreen with expanded HUD, WideActors, bit-exact 4:3 simulation determinism, and zero CPU emulation.*

</div>

---

> [!WARNING]
> **Experimental / Work in Progress:** This project is **experimental and actively in development (WiP)**. Features, CLI flags, configuration keys, and save/savestate compatibility may change between releases, and visual/gameplay edge cases may still occur (especially with optional enhancements such as Widescreen, WideActors, Water Reflections, and Jump Assist).

> [!IMPORTANT]
> **Legal Disclaimer:** This repository does **not** include or distribute any copyrighted ROMs, BIOS files, or assets owned by Nintendo or HAL Laboratory. You must provide your own legally dumped copy of **Kirby's Adventure (USA).nes** (PRG0 — full iNES `.nes` file: `786,448` bytes, CRC32 `0x4F20B058`; headerless No-Intro CRC32 `0xD7794AFC`) to generate and run the game.

---

## Visual Showcase

<table>
  <tr>
    <td align="center" width="50%">
      <img src="docs/media/showcase_clouds_action.gif" alt="16:9 Widescreen and WideActors in Motion — Grape Garden" width="100%">
      <br>
      <b>16:9 Widescreen &amp; WideActors in Motion</b><br>
      <sub>Expanded lateral viewport with extended actor spawning, culling, and 16-bit metasprite shadow OAM.</sub>
    </td>
    <td align="center" width="50%">
      <img src="docs/media/showcase_water_reflections.png" alt="Planar Water Reflections in 16:9 Widescreen" width="100%">
      <br>
      <b>Planar Water Reflections</b><br>
      <sub>Real-time water reflections driven by the game's Bank <code>0x12</code> collision table and pre-IRQ sprite layer.</sub>
    </td>
  </tr>
  <tr>
    <td align="center" width="50%">
      <img src="docs/media/showcase_beach.png" alt="Clean Scrolling and Expanded HUD in Ice Cream Island" width="100%">
      <br>
      <b>Clean Scrolling &amp; Expanded HUD</b><br>
      <sub>Eliminates NES horizontal scroll-seam artifacts while extending the HUD border seamlessly across 16:9.</sub>
    </td>
    <td align="center" width="50%">
      <img src="docs/kirby_widescreen/screenshots/frame_2590_wa_compare.png" alt="WideActors OFF vs ON Comparison" width="100%">
      <br>
      <b>WideActors Comparison (OFF vs. ON)</b><br>
      <sub>Stock 4:3 culling leaves lateral margins empty (top); WideActors populates and tracks actors across the full 16:9 view (bottom).</sub>
    </td>
  </tr>
</table>

---

## Features

- **Native Execution (No CPU Emulation)**: All 6502 code is statically recompiled into 102 split C11 bank translation units with partitioned per-bank dispatch tables.
- **Accurate MMC3 Support**: Custom `$D805` trampoline (`TRAMP_MMC3_REGION`), runtime bank switching, `$C0BE` `absorb_jsr_ret`, and Bank 17 indirect continuations.
- **High Performance**: **15,511.6 FPS (Headless minimal)** / **3,516.5 FPS (SDL Present 4:3)** / **2,206.2 FPS (SDL Present 16:9)** uncapped (**54.24×** headless, **12.30×** SDL 4:3 over initial baseline), with lazy event-driven APU, selective LTO, selective `-O3`, optional Fast APU audio batching, and 2-stage PGO (`make pgo`).
- **Multi-Platform**:
  - **Linux x86_64** with SDL2 rendering/audio and automatic gamepad support (Xbox, PlayStation, Switch, generic USB).
  - **Windows x64 (MinGW-w64, Experimental)** with bundled SDL2 libraries (`kirby_recomp.exe` + `SDL2.dll`) and RecompLauncher wrapper (`kirby-recomp.cmd` / `kirby-recomp.ps1`).
  - **Headless** build (`kirby_recomp_headless`) with zero SDL2 dependency for automated testing and benchmarking.
  - **Android** port (`android/`) with SDL2, JNI bridge, sleek touch overlay, and in-game QuickMenu carousel for all enhancements.
  - Battery-backed SRAM saving (`saves/kirbys_adventure_usa.srm`).
- **Visual, Audio & Gameplay Enhancements**:
  - **Widescreen (16:9 / 21:9 / Fit)** (`kirby_widescreen_renderer.c`) with 100% bit-exact 4:3 simulation determinism, zoom modes (`100%` 240p, `115%` 208p, `125%` 192p), configurable out-of-bounds margin styles, and optional HUD expansion.
  - **Procedural Side Borders (Pillarbox)** (`pillarbox_border.c`): Optional dynamic side borders (`Off`, `Ambient Blur`, `Color Match`, `CRT Bezel`) with adjustable intensity (`0–100%`) and gentle temporal smoothing whenever lateral black bars are present (e.g., `4:3` on a `16:9` display or `16:9` on ultrawide), hotkeyable via `[hotkeys]` (`pillarbox_border = B`).
  - **Clean Scrolling**: Eliminates horizontal scroll-seam artifacts in both 4:3 and widescreen with zero simulation divergence.
  - **WideActors** (`kirby_wide_actors.c`): Expanded actor spawning, 16-bit metasprite shadow OAM, Warp Star bounds, and culling windows for widescreen margins (during the title-screen attract demo, enemy wide-spawning is paused to preserve demo sync and sprite CHR integrity while 16-bit sprites and Kirby projectiles remain active; full mode active in all stages/hubs).
  - **Smooth Sprites** (`kirby_sprite_interpolator.c`): Smooth fade-in/fade-out dissolve interpolation for sprite spawns and edge despawns.
  - **Planar Water Reflections** (`kirby_reflections.c`): Real-time planar water reflections driven by the game's Bank `0x12` collision table and pre-IRQ sprite layer.
  - **Underwater Transparency** (`kirby_reflections.c`): Optional submerged sprite translucency blended against the local water background (and reflections when both are enabled) using the Bank `0x12` collision table.
  - **Diegetic 8-Bit Emissive Lighting** (`kirby_emissive_lights.c`): Optional integer Bayer 4×4 dithered local lighting around luminous Copy Abilities (Fire, Spark, Fireball, Beam, Laser, Light, Crash, UFO, Star Rod, Invincibility Candy), stars, Warp Stars, Cool Spook, and luminous boss attacks (Mr. Shine & Mr. Bright, Kracko, Heavy Mole, Dedede, Nightmare), including short-range torchlight in unlit dark rooms with zero impact on simulation determinism.
  - **Animated Gravity Stars (7-5)** (`kirby_animated_stars.c`): Optional 3D Classics-inspired scrolling star columns in Rainbow Resort Stage 5 (`room 0x00A5`), flowing in each column's gravity current direction (up for `prop 0x03`, down for `prop 0x09`) with full sprite occlusion and zero impact on simulation determinism.
  - **Kirby Ability Colors** (`kirby_ability_colors.c`): Optional per-ability Kirby recoloring (`off`, authentic `nes` palette compatible with `raw`/`2c02`/`fbx`, or `rgb` expanded palette tuned for contrast) tracked per-OAM entity slot with zero impact on enemies or simulation determinism (`--ability-colors off|nes|rgb`, hotkey `C`).
  - **Directional Spatial Stereo SFX** (`kirby_spatial_sfx.c`): Stereo panning for sound effects based on on-screen actor/event positions.
  - **No-Slowdown Mode (CPU Overclock)**: Eliminates original hardware slowdown without altering audio pitch, video timing, or MMC3 raster splits.
  - **Jump Buffer & Coyote Time** (`kirby_jump_assist.c`): Optional platforming assists (off by default for 100% stock NES determinism).

---

## Performance

Measured over 1,000 gameplay frames (300-frame warmup, median of 3 hermetic runs) on Linux x86_64 (`i5-7200U`, GCC 15.2.0, `-O2 -flto=auto`) using `tests/inputs/vv_gameplay.inp` (full breakdown and methodology notes in [BENCHMARK_BASELINE.md](BENCHMARK_BASELINE.md)):

| Build / Mode | Median FPS | Frame Time | Speedup vs. Baseline |
| :--- | :---: | :---: | :---: |
| Initial Baseline (Stage 1) | 286.0 FPS | 3.496 ms | 1.00× |
| **Headless Minimal (`kirby_recomp_headless`)** | **15,511.6 FPS** | **0.064 ms** | **54.24×** |
| **SDL Present 4:3 (`--benchmark-sdl`, `offscreen/opengl`)** | **3,516.5 FPS** | **0.284 ms** | **12.30×** |
| **SDL Present 16:9 (`--benchmark-sdl --widescreen`)** | **2,206.2 FPS** | **0.453 ms** | **7.71×** |

---

## Easy Setup (RecompLauncher)

This project ships a [`recomplauncher.json`](recomplauncher.json) manifest and portable entrypoints ([`kirby-recomp.sh`](kirby-recomp.sh) for Linux, [`kirby-recomp.cmd`](kirby-recomp.cmd) / [`kirby-recomp.ps1`](kirby-recomp.ps1) for Windows) for [RecompLauncher](https://github.com/elripalda/RecompLauncher):

- **Verified Copies:** Automatically verifies `Kirby's Adventure (USA).nes` (PRG0, `786,448` bytes, CRC32 `0x4F20B058`).
- **One-Click Prepare:** Recompiles and patches the game locally inside `{data}/build/` directly from your ROM without modifying `{install}`.
- **Optional Portable Windows Toolchain:** On Windows, Easy Setup provides two `default: true` checkboxes (`prepare.options`) to download portable **w64devkit 2.12.1** (`gcc` + `make`, ~66 MB) and **Python 3.12.10 embeddable** (~11 MB) into `{data}/toolchain/` with SHA-256 verification and **no admin rights** — only used if the tools are missing locally.
- **Launcher Settings & Data Isolation:** Honors `RECOMPLAUNCHER_DATA` for `config.ini`, `saves/`, `savestates/`, and `keybinds.ini`, exposing all 28 Display, Enhancement, Audio, and Input settings directly in the launcher UI (with keyboard and gamepad active simultaneously by default for Player 1).

---

## Requirements (Building from Source)

- **Linux x86_64** (Ubuntu / Debian or compatible) or **Windows x64** (MSYS2 UCRT64 / MinGW-w64)
- **GCC / Clang** supporting C11 (`x86_64-w64-mingw32-gcc` when cross-compiling for Windows from Linux)
- **GNU Make** (`make` on Linux, `mingw32-make` on Windows)
- **Python 3** (used by `apply_patches.sh` / `patches/patch_generated.py`)
- **SDL2 development libraries** (`libsdl2-dev` or `libSDL2-2.0.so.0` on Linux; Windows x64 `SDL2.lib` / `SDL2.dll` are bundled under `nesrecomp/runner/external/SDL2/`) — not required for `make headless`
- A legally dumped copy of **Kirby's Adventure (USA).nes** (PRG0 — full iNES `.nes` file: `786,448` bytes, CRC32 `0x4F20B058`; headerless No-Intro CRC32 `0xD7794AFC`)

---

## Building from Source

1. Clone with submodules initialized:
   ```bash
   git clone --recursive https://github.com/baiconhair/kirby-adventure-recomp.git
   cd kirby-adventure-recomp
   ```
   *(If you are only building on Linux, you only need the `nesrecomp` submodule: `git submodule update --init nesrecomp`.)*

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

| Target | Description |
| :--- | :--- |
| `make headless -j$(nproc)` | Builds `kirby_recomp_headless` with zero SDL2 dependency |
| `make pgo` | Builds `kirby_recomp` with 2-stage Profile-Guided Optimization using `tests/inputs/vv_gameplay.inp` |
| `make apply-patches` | Re-applies and verifies all `generated/` enhancement hooks idempotently |
| `make package-linux` | Builds the portable RecompLauncher tarball in `build/` (without ROM or `generated/`) |
| `make TARGET_OS=windows package-windows` | Builds the portable Windows x64 RecompLauncher `.zip` in `build/` (without ROM or `generated/`) |
| `make TARGET_OS=windows` | Cross-compiles `kirby_recomp.exe` from Linux using `x86_64-w64-mingw32-gcc` (or builds natively in MSYS2 UCRT64 with `mingw32-make TARGET_OS=windows`) |
| `make android` | Builds the Android debug APK (`android/app/build/outputs/apk/debug/`); requires JDK 17 + Android SDK/NDK 26.1 (`android_env.sh`) and `android/app/jni/SDL2` submodule |

---

## Running & Controls

Launch the game using the helper script:
```bash
./run_kirby.sh
```

Or run the binary directly:
```bash
./kirby_recomp "Kirby's Adventure (USA).nes"
```

| Action | Keyboard | Gamepad |
| :--- | :--- | :--- |
| **D-Pad** | Arrow Keys | D-Pad / Left Analog Stick |
| **A (Jump / Fly)** | `Z` | A / B |
| **B (Inhale / Spit)** | `X` | X / Y |
| **Start** | `Return` (Enter) | Start |
| **Select** | `\` (Backslash) | Back / Select |

Keybindings can be customized in `keybinds.ini`. Press **`Esc`** (or the gamepad **Guide** button) anytime to open the in-game **Pause & Settings Overlay** (`Main`, `Video`, `Audio`, `Controls`, and `Game` tabs).

### Runtime Hotkeys (Enhancements)

| Action | Default Key | `keybinds.ini` Key (`[hotkeys]`) |
| :--- | :---: | :--- |
| **Cycle Margin Style** | `M` | `margin_style` |
| **Toggle Expand HUD** | `H` | `expand_hud` |
| **Toggle Emissive Lighting** | `L` | `emissive_lights` |
| **Cycle Pillarbox Border** | `B` | `pillarbox_border` |
| **Cycle Ability Colors** | `C` | `ability_colors` |

The `[hotkeys]` section is generated automatically in `keybinds.ini` on first launch (and appended on upgrades). Each hotkey accepts SDL key names, modifier combinations (`Ctrl+`, `Alt+`, `Shift+`, e.g. `Ctrl+M` or `Shift+L`), or `none` to disable. Reserved runner keys (`Tab`, `Escape`, `F1`–`F12`, `Alt+Enter`, `Ctrl+Z`) are rejected, and unmodified hotkeys that conflict with Player 1 bindings are ignored with a warning. On desktop, each hotkey displays a 3-second top-left OSD toast matching savestate notifications (`margin_style` and `expand_hud` only change when widescreen is active).

### Savestates & Undo Safety

| Action | Desktop | Android (Quick Menu) |
| :--- | :--- | :--- |
| **Save State** | `Shift+F1`–`F12` | **Save** button (Slots 1–4) |
| **Load State** | `F1`–`F12` | **Load** button (prompts confirmation on non-empty slots) |
| **Undo Load** | `Ctrl+Z` (suppresses `Z` as **A** while `Ctrl` is held) | Compact `↺` button (active for 30 s after a load) |

- Every successful load rotates up to 3 automatic pre-load backups in `savestates/` (`undo_1.sav` newest → `undo_3.sav`) and backs up live battery SRAM (including unsaved dirty writes) to `<save>.srm.bak` when changed.
- On desktop, `Ctrl+Z` immediately undoes the latest load (`undo_1.sav`) within **30 seconds** (and force-flushes restored SRAM to disk). After 30 seconds, it displays a warning toast and requires holding `Ctrl+Z` for ~1.2 s to confirm.
- Desktop displays brief top-left OSD status toasts for save, load, undo, and empty-slot/error events.

---

## Enhancements & CLI Options

| Feature | CLI Flag | `config.ini` Key | Default |
| :--- | :--- | :--- | :---: |
| **Widescreen** | `--widescreen [16:9\|21:9\|fit]` | `[Display] Widescreen` | `0` (Original) |
| **CRT 4:3 Aspect Ratio** | `--crt-aspect [0\|1]` / `--no-crt-aspect` | `[Display] CrtAspect` | `0` (Pixel-Perfect) |
| **Crop Overscan (224p)** | `--overscan-crop [0\|1]` / `--no-overscan-crop` | `[Display] OverscanCrop` | `0` (240p Full) |
| **Color Palette** | `--palette <raw\|2c02\|fbx>` | `[Display] Palette` | `raw` |
| **Side Borders (Pillarbox)** | `--pillarbox-border <off\|blur\|gradient\|bezel>` (runtime hotkey `B`) | `[Display] PillarboxBorder` | `off` |
| **Side Border Intensity** | `--border-intensity <0..100>` | `[Display] BorderIntensity` | `50` |
| **Margin Style** | `--margin-style <off\|fade\|border\|mist\|raw>` | `[Enhancements] MarginStyle` | `fade` |
| **Expand HUD** | `--expand-hud [0\|1]` | `[Enhancements] ExpandHud` | `1` |
| **Clean Scrolling** | `--clean-scrolling [0\|1]` | `[Enhancements] CleanScrolling` | `1` |
| **WideActors** | `--wide-actors [0\|1]` | `[Enhancements] WideActors` | `0` |
| **Smooth Sprites** | `--smooth-sprites [0\|1]` | `[Enhancements] SmoothSprites` | `0` |
| **Water Reflections** | `--water-reflections [0\|1]` / `--no-reflections` | `[Enhancements] Reflections` | `0` |
| **Underwater Transparency** | `--underwater-translucency [0\|1]` / `--water-transparency [0\|1]` | `[Enhancements] UnderwaterTranslucency` | `0` |
| **Emissive Lighting** | `--emissive-lights [0\|1]` / `--no-emissive-lights` (runtime hotkey `L`) | `[Enhancements] EmissiveLights` | `0` |
| **Animated Gravity Stars (7-5)** | `--animated-stars [0\|1]` / `--no-animated-stars` | `[Enhancements] AnimatedStars` | `0` |
| **Kirby Ability Colors** | `--ability-colors <off\|nes\|rgb>` (runtime hotkey `C`) | `[Enhancements] AbilityColors` | `off` |
| **Spatial Stereo SFX** | `--stereo-sfx [0\|1]`, `--stereo-sfx-width <0..100>` | `[Audio] StereoSfx`, `StereoSfxWidth` | `0`, `75` |
| **Fast APU** | `--fast-apu [0\|1]` | `[Audio] FastApu` | `0` |
| **No-Slowdown (Overclock)** | `--overclock <pct>` (`0` disables) | `[Enhancements] NoSlowdown`, `OverclockPercent` | `0`, `100` |
| **Jump Buffer** | `--jump-buffer [0..15]` / `--no-jump-buffer` | `[Enhancements] JumpBuffer` | `0` |
| **Coyote Time** | `--coyote-time [0..15]` / `--no-coyote-time` | `[Enhancements] CoyoteTime` | `0` |
| **Hover Button** | `--hover-button <up\|both\|jump>` / `--no-hover-button` | `[Enhancements] HoverButton` | `up` |

> **Hover Button & Jump Assist interaction:** `both` allows starting hover with a mid-air `A` press (in the authentic NES inflate window) in addition to `Up`; `jump` makes hover start and wing flaps `A`-only while keeping `Up` for doors, ladders, and swimming. When combined with **Coyote Time**, coyote jumps take priority over starting hover; when combined with **Jump Buffer**, pressing `A` while falling close to safe dry ground prioritizes Jump Buffer over starting hover (over pits, water, or spikes, `A` still hovers normally).

> **Note:** During the title-screen attract-mode demo, `WideActors` automatically pauses enemy wide-spawning (keeping 16-bit margin sprites and Kirby projectiles active) and `Jump Buffer` / `Coyote Time` / `Hover Button` pause to keep demo input playback in sync and prevent sprite CHR bank conflicts; everything resumes automatically as soon as you start playing.

<details>
<summary><b>Environment Overrides & Telemetry Flags</b></summary>

- **Environment variables:** `NESRECOMP_WIDESCREEN`, `NESRECOMP_CRT_ASPECT`, `NESRECOMP_OVERSCAN_CROP`, `NESRECOMP_PALETTE`, `NESRECOMP_PILLARBOX_BORDER`, `NESRECOMP_BORDER_INTENSITY`, `NESRECOMP_WIDE_ACTORS`, `NESRECOMP_SMOOTH_SPRITES`, `NESRECOMP_EMISSIVE_LIGHTS`, `NESRECOMP_ANIMATED_STARS`, `NESRECOMP_ABILITY_COLORS`, `NESRECOMP_OVERCLOCK`, `NESRECOMP_JUMP_BUFFER`, `NESRECOMP_COYOTE_TIME`, `NESRECOMP_HOVER_BUTTON`, `RECOMPLAUNCHER_DATA`.
- **Linux Wayland default:** On Wayland sessions (`WAYLAND_DISPLAY` set), the runner automatically prefers the native `wayland` SDL2 video driver (falling back to X11/default SDL drivers if unavailable) to avoid XWayland + NVIDIA PRIME fullscreen tearing. Override manually with `SDL_VIDEODRIVER=x11` (or any SDL2 video driver).
- **Diagnostics & verification:** `--lag-report <path|->`, `--settings [1|0|toggle]`, `--test-determinism`, `--test-column-oracle`, `--widescreen-shots`.

</details>

---

## Verification & Benchmarks

Run the hermetic determinism & widescreen verification suite (4:3 baseline + repeatability, 16:9 Constraint 1, column oracle tiles + palette, WideActors, CleanScrolling, WaterReflections + SmoothSprites, and Overclock 100%, checking all 60 framebuffer hashes and full V7 architectural state without touching `saves/` or `config.ini`):
```bash
./test_determinism.sh
```

Run the extended matrix (adds `NESRECOMP_FORCE_RENDER=1` parity, 21:9, HUD/margin styles, JumpBuffer + CoyoteTime, and FastAPU), or update `tests/determinism_baselines.env` after intentional changes:
```bash
./test_determinism.sh --full
./test_determinism.sh --full --update-baselines
./test_determinism.sh --bin ./kirby_recomp_headless
```

Run a headless smoke test (600 frames):
```bash
./kirby_recomp_headless "Kirby's Adventure (USA).nes" --smoke 600 --smoke-interval 60
```

Run an uncapped performance benchmark (1,000 frames after 300-frame warmup):
```bash
# Minimal PPU simulation (headless)
./kirby_recomp_headless "Kirby's Adventure (USA).nes" --benchmark 1000 --benchmark-warmup 300 --input tests/inputs/vv_gameplay.inp --benchmark-breakdown

# Real SDL2 video presentation (VSync off, audio disabled)
./kirby_recomp "Kirby's Adventure (USA).nes" --benchmark 1000 --benchmark-warmup 300 --benchmark-sdl --input tests/inputs/vv_gameplay.inp --benchmark-breakdown
```

---

## License

Licensed under the **PolyForm Noncommercial License 1.0.0** — see [LICENSE](LICENSE).
