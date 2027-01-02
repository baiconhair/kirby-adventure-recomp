<div align="center">

# Kirby's Adventure (USA) — Native Static Recompilation

**Play *Kirby's Adventure (USA)* natively on Linux, Windows, and Android — no emulator required.**  
Playable from start to finish with optional widescreen, visual enhancements, and modern quality-of-life features, built on [NESRecomp](https://github.com/baiconhair/nesrecomp).

[![Playable](https://img.shields.io/badge/Playable-Start%20to%20Finish-2ea44f?style=for-the-badge)](#)
[![Platform](https://img.shields.io/badge/Platform-Linux%20x64%20%7C%20Windows%20x64%20%7C%20Android-0078d4?style=for-the-badge)](https://github.com/baiconhair/kirby-adventure-recomp)
[![Performance](https://img.shields.io/badge/Performance-3%2C500%2B%20FPS%20Native-00b8d4?style=for-the-badge)](#performance--verification)
[![RecompLauncher](https://img.shields.io/badge/RecompLauncher-Ready-7c4dff?style=for-the-badge)](recomplauncher.json)
[![Status](https://img.shields.io/badge/Status-Experimental%20%2F%20WiP-f59e0b?style=for-the-badge)](#)
[![License](https://img.shields.io/badge/License-PolyForm%20Noncommercial%201.0-blue?style=for-the-badge)](LICENSE)

<br>

<img src="docs/media/showcase_towers_3d.gif" alt="Kirby's Adventure Recomp — 16:9 Widescreen Double 3D Towers with Fireball" width="840">

*Play Kirby's Adventure natively in crisp 16:9 widescreen with optional modern enhancements — or enjoy the 100% authentic original 4:3 NES experience.*

</div>

---

> [!NOTE]
> **Playable Start to Finish:** The full game is playable from the title screen through the final boss and ending credits — including all 7 worlds, bosses, minigames, and battery-backed saves.

> [!WARNING]
> **Experimental / Work in Progress (Pre-Release):** This project is **experimental and actively in development (WiP)**, and all releases are currently **pre-releases**. Features, CLI flags, configuration keys, and save/savestate compatibility may change between releases, and visual or gameplay edge cases may still occur (especially with optional enhancements such as Widescreen, Wide Actors, Water Reflections, and Jump Assist).

> [!IMPORTANT]
> **Legal Disclaimer (ROM Required):** This repository does **not** include or distribute any copyrighted ROMs, BIOS files, or assets owned by Nintendo or HAL Laboratory. You must provide your own legally dumped copy of **Kirby's Adventure (USA).nes** (PRG0 or Rev 1) to set up and play.  
> *(Expected file: `786,448` bytes — PRG0: CRC32 `0x4F20B058`, headerless No-Intro `0xD7794AFC`; Rev 1 / PRG1: CRC32 `0xC68F0885`, headerless No-Intro `0x5ED6F221`.)*

---

## Visual Showcase

<table>
  <tr>
    <td align="center" width="50%">
      <img src="docs/media/showcase_clouds_action.gif" alt="16:9 Widescreen and WideActors in Motion — Grape Garden" width="100%">
      <br>
      <b>16:9 Widescreen &amp; Wide Actors</b><br>
      <sub>Expanded widescreen view where enemies, items, and effects smoothly appear across the full screen.</sub>
    </td>
    <td align="center" width="50%">
      <img src="docs/media/showcase_water_reflections.png" alt="Planar Water Reflections in 16:9 Widescreen" width="100%">
      <br>
      <b>Water Reflections</b><br>
      <sub>Optional real-time reflections on water surfaces (pairs with optional Underwater Transparency).</sub>
    </td>
  </tr>
  <tr>
    <td align="center" width="50%">
      <img src="docs/media/showcase_beach.png" alt="Clean Scrolling and Expanded HUD in Ice Cream Island" width="100%">
      <br>
      <b>Clean Scrolling &amp; Expanded HUD</b><br>
      <sub>Removes classic NES scroll-edge flicker while seamlessly extending the status bar across widescreen.</sub>
    </td>
    <td align="center" width="50%">
      <img src="docs/kirby_widescreen/screenshots/frame_2590_wa_compare.png" alt="WideActors OFF vs ON Comparison" width="100%">
      <br>
      <b>Wide Actors (OFF vs. ON)</b><br>
      <sub>Original 4:3 spawning leaves the side margins empty (top); Wide Actors brings the full 16:9 view to life (bottom).</sub>
    </td>
  </tr>
</table>

---

## How to Play (Quick Start)

### Recommended: Easy Setup with RecompLauncher (Windows & Linux)

The easiest way to install and play is with **[RecompLauncher](https://github.com/elripalda/RecompLauncher)**, which handles ROM verification, one-click setup, and all 35 game settings in a clean graphical UI:

1. Install **[RecompLauncher](https://github.com/elripalda/RecompLauncher)** and download the latest pre-release package for your OS from **[GitHub Releases](https://github.com/baiconhair/kirby-adventure-recomp/releases)** (or add this repository in RecompLauncher).
2. Select your legally dumped **Kirby's Adventure (USA)** ROM (PRG0 or Rev 1) when prompted.
3. Click **Prepare** to automatically build the native game from your ROM:
   - **Windows:** RecompLauncher can automatically download the lightweight portable build tools it needs (no administrator rights required).
   - **Linux:** Make sure standard build tools (`gcc`/`clang`, `make`, `python3`) and `SDL2` are installed.
4. Click **Play!**

You can adjust display, enhancements, audio, and controls anytime in RecompLauncher or directly inside the game by pressing **`Esc`** (or the gamepad **Guide** button).

### Alternative: Standalone Setup (Without RecompLauncher)

If you downloaded a release archive from **[GitHub Releases](https://github.com/baiconhair/kirby-adventure-recomp/releases)** and prefer not to use RecompLauncher, extract it and use the included setup script directly. It validates your ROM, builds the game into `recompdata/build/`, and keeps all saves, savestates, and settings inside `recompdata/` (use `--data <dir>` to pick another folder).

**Linux:**
- **Prerequisites:** `gcc` (or `clang`), `make`, `python3`, and SDL2 (`apt install libsdl2-2.0-0` | `dnf install SDL2` | `pacman -S sdl2`).
```bash
# 1. One-time setup (builds the game from your ROM)
./kirby-recomp.sh --prepare --game "Kirby's Adventure (USA).nes"

# 2. Play (append any CLI flags from the table below, e.g. --widescreen)
./kirby-recomp.sh --game "Kirby's Adventure (USA).nes"
```

**Windows:**
- No manual toolchain install required — `--install-w64devkit --install-python` automatically downloads portable tools only if they are missing locally (no administrator rights needed):
```cmd
:: 1. One-time setup (builds the game from your ROM)
kirby-recomp.cmd --prepare --install-w64devkit --install-python --game "Kirby's Adventure (USA).nes"

:: 2. Play (append any CLI flags from the table below, e.g. --widescreen)
kirby-recomp.cmd --game "Kirby's Adventure (USA).nes"
```

> **Troubleshooting:** Full build output is saved to `recompdata/prepare.log` (or `<data_dir>/prepare.log` if you passed `--data`). Android builds and manual compilation from git are covered in [Building from Source](#building-from-source) below.

---

## Features

All visual, audio, and gameplay enhancements are **optional** and can be toggled on or off anytime — play in 100% authentic 4:3 NES mode or customize the experience to your liking.

### Core Experience
- **Playable Start to Finish:** Full campaign including all 7 worlds, bosses, subgames (Crane Fever, Egg Catcher, Quick Draw), and ending credits, with automatic battery-backed saving.
- **Native Performance & No Sprite Flicker:** Runs natively with no CPU emulation (**over 3,500 FPS** uncapped on desktop and **15,000+ FPS** headless; see [Performance & Verification](#performance--verification) for details), and renders sprites without the original NES 8-sprites-per-scanline limit to eliminate hardware sprite flicker.
- **Authentic Display Options:** Play in original 4:3 pixel-perfect mode, classic **CRT 4:3 TV proportions**, **224p overscan crop**, and selectable NES color palettes (`raw` = standard NES, `2c02` = brighter/vivid Nestopia, `fbx` = warmer CRT-like tones).
- **Multi-Platform:** **Linux x64**, **Windows x64** (Experimental), and **Android** (with touch overlay and in-game Quick Menu), with automatic plug-and-play gamepad support (Xbox, PlayStation, Switch, and generic USB controllers).

### Optional Visual Enhancements
- **Widescreen (`16:9` / `21:9` / `fit`):** Expanded view across the entire game — gameplay, title screen, File Select, Story, world opening animations (including World 8's panoramic intro), pause & Game Over screens, minigames, and all in-game info/unlock screens — choose `16:9`, `21:9` ultrawide, or `fit` (adapts to your window), with an optional **Expanded HUD**.
- **Widescreen Margin Style:** Controls how empty space past a stage's start or end is filled — `off` (black), `fade` (repeats end scenery and fades to dark), `border` (adds a divider and dims), `mist` (blends into the background color), or `raw` (repeats the end scenery directly).
- **Wide Actors & Smooth Sprites:** Populates enemies and objects smoothly into widescreen margins, with optional gentle fade-in/fade-out at screen edges.
- **Clean Scrolling:** Eliminates original NES horizontal scroll-seam flicker in both 4:3 and widescreen.
- **Procedural Side Borders (Pillarbox):** Fills lateral black bars (e.g., 4:3 on a 16:9 monitor or 16:9 on ultrawide) — `off` (black), `blur` (*Ambient Blur*: soft blurred edges), `gradient` (*Color Match*: smooth color-matched gradient), or `bezel` (*CRT Bezel*: subtle dark TV-style frame), with adjustable intensity (`0–100%`).
- **Water Reflections & Underwater Transparency:** Real-time reflections on water surfaces and subtle sprite translucency when swimming underwater.
- **8-Bit Emissive Lighting:** Subtle retro dithered glow around luminous Copy Abilities (Fire, Spark, Beam, Laser, Star Rod, etc.), stars, Warp Stars, bosses, and short-range torchlight in dark rooms.
- **Environmental Effects:** Subtle ROM-driven 8-bit atmosphere tailored to each room — physics-driven wind & underwater current streaks, rising underwater bubbles & surface caustics, outdoor snowfall & ice crystal aurora shimmer, and twinkling night/space starfields.
- **Kirby Ability Colors:** Recolors Kirby uniquely for each Copy Ability — `off` (stock NES), `nes` (authentic NES colors), or `rgb` (expanded RGB palette tuned for contrast).
- **Animated Gravity Stars (7-5):** Animates the gravity-current star columns in Rainbow Resort Stage 5 (inspired by *3D Classics*).

### Optional Gameplay & Audio Quality-of-Life
- **No-Slowdown Mode:** Eliminates original NES hardware lag without changing music pitch or game speed.
- **Modern Platforming Assists:** Optional **Jump Buffer**, **Coyote Time**, and **Hover Button** modes (`up` = original NES, `both` = mid-air `A` or `Up`, `jump` = mid-air `A` only while keeping `Up` for doors, ladders, and swimming). All off / stock NES by default.
- **Keep Ability on Hit:** Optional modern copy-ability retention on non-lethal damage: `off` (original NES), `modern` (escalating drop chance by consecutive hits kept: `25% / 50% / 75% / 100%`, with `+10%` in boss fights and `+20%` on spikes), or `always` (never lose on hit). Off by default.
- **Spatial Stereo SFX:** Plays sound effects from the left or right depending on where they happen on screen.
- **In-Game Pause & Settings Menu:** Press **`Esc`** (or the gamepad **Guide** button) anytime on desktop to change settings live without restarting.
- **Savestates with Undo Safety:** 12 quick-save slots on desktop (4 on Android) with automatic pre-load backups and `Ctrl+Z` undo.

---

## Controls, Hotkeys & Savestates

### Default Controls

| Action | Keyboard | Gamepad |
| :--- | :--- | :--- |
| **Move (D-Pad)** | Arrow Keys | D-Pad / Left Analog Stick |
| **A (Jump / Fly)** | `Z` | A / B |
| **B (Inhale / Spit)** | `X` | X / Y |
| **Start** | `Enter` (`Return`) | Start |
| **Select** | `\` (Backslash) | Back / Select |
| **Pause & Settings Menu** | `Esc` | Guide |
| **Toggle Fullscreen** | `Alt+Enter` | — |
| **Fast Forward (Hold)** | `Tab` | — |

Keyboard and gamepad work simultaneously by default for Player 1, and controls can be customized in `keybinds.ini`.

### Quick Enhancement Hotkeys (Desktop)

Press these keys anytime during gameplay to cycle visual enhancements on the fly (an on-screen notification confirms each change; all keys can be remapped or disabled in `keybinds.ini`):

| Action | Default Key | `keybinds.ini` Key (`[hotkeys]`) |
| :--- | :---: | :--- |
| **Cycle Widescreen Margin Style** | `M` | `margin_style` |
| **Toggle Expanded HUD** | `H` | `expand_hud` |
| **Toggle Emissive Lighting** | `L` | `emissive_lights` |
| **Cycle Side Borders (Pillarbox)** | `B` | `pillarbox_border` |
| **Cycle Kirby Ability Colors** | `C` | `ability_colors` |

### Savestates & Undo Safety

| Action | Desktop | Android (Quick Menu) |
| :--- | :--- | :--- |
| **Save State** | `Shift+F1`–`F12` | **Save** button (Slots 1–4) |
| **Load State** | `F1`–`F12` | **Load** button (asks confirmation on non-empty slots) |
| **Undo Accidental Load** | `Ctrl+Z` | Compact `↺` button (active for 30 s after a load) |

- Every load automatically backs up your previous state (up to 3 rotating backups in `savestates/`) and battery SRAM so you never lose progress to a misclick.
- Within **30 seconds** of loading a state on desktop, pressing `Ctrl+Z` immediately reverts it (and ignores `Z` as Jump while `Ctrl` is held). After 30 seconds, hold `Ctrl+Z` for ~1.2 s to confirm.

---

## Enhancements, CLI Flags & `config.ini`

All options below can be changed in the in-game **`Esc`** menu, in **RecompLauncher**, by editing `config.ini`, or by passing command-line flags when launching the game:

| Feature | CLI Flag | `config.ini` Key | Default |
| :--- | :--- | :--- | :---: |
| **Widescreen** | `--widescreen [16:9\|21:9\|fit]` | `[Display] Widescreen`, `AspectMode` | `0` (Original) |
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
| **Environmental Effects** | `--env-effects [0\|1]` / `--no-env-effects` | `[Enhancements] EnvEffects` | `0` |
| **Animated Gravity Stars (7-5)** | `--animated-stars [0\|1]` / `--no-animated-stars` | `[Enhancements] AnimatedStars` | `0` |
| **Kirby Ability Colors** | `--ability-colors <off\|nes\|rgb>` / `--no-ability-colors` (runtime hotkey `C`) | `[Enhancements] AbilityColors` | `off` |
| **Spatial Stereo SFX** | `--stereo-sfx [0\|1]`, `--stereo-sfx-width <0..100>` | `[Audio] StereoSfx`, `StereoSfxWidth` | `0`, `75` |
| **Fast APU** | `--fast-apu [0\|1]` | `[Audio] FastApu` | `0` |
| **No-Slowdown (Overclock)** | `--overclock <pct>` (`0` disables) | `[Enhancements] NoSlowdown`, `OverclockPercent` | `0`, `100` |
| **Jump Buffer** | `--jump-buffer [0..15]` / `--no-jump-buffer` | `[Enhancements] JumpBuffer` | `0` |
| **Coyote Time** | `--coyote-time [0..15]` / `--no-coyote-time` | `[Enhancements] CoyoteTime` | `0` |
| **Hover Button** | `--hover-button <up\|both\|jump>` / `--no-hover-button` | `[Enhancements] HoverButton` | `up` |
| **Keep Ability on Hit** | `--keep-ability-on-hit <off\|modern\|always>` / `--no-keep-ability-on-hit` | `[Enhancements] KeepAbilityOnHit` | `off` |

<details>
<summary><b>Environment Overrides, Hotkey Rules &amp; Telemetry Flags</b></summary>

- **Environment variables:** `NESRECOMP_WIDESCREEN`, `NESRECOMP_CRT_ASPECT`, `NESRECOMP_OVERSCAN_CROP`, `NESRECOMP_PALETTE`, `NESRECOMP_PILLARBOX_BORDER`, `NESRECOMP_BORDER_INTENSITY`, `NESRECOMP_CLEAN_SCROLLING`, `NESRECOMP_EXPAND_HUD`, `NESRECOMP_MARGIN_STYLE`, `NESRECOMP_WIDE_ACTORS`, `NESRECOMP_SMOOTH_SPRITES`, `NESRECOMP_WATER_REFLECTIONS` (`NESRECOMP_REFLECTIONS`), `NESRECOMP_UNDERWATER_TRANSLUCENCY` (`NESRECOMP_WATER_TRANSPARENCY`), `NESRECOMP_EMISSIVE_LIGHTS`, `NESRECOMP_ENV_EFFECTS`, `NESRECOMP_ENV_WIND_CURRENTS`, `NESRECOMP_ENV_WATER_CAUSTICS`, `NESRECOMP_ENV_SNOWFALL`, `NESRECOMP_ENV_ICE_AURORA`, `NESRECOMP_ENV_STARFIELD`, `NESRECOMP_ANIMATED_STARS`, `NESRECOMP_ABILITY_COLORS`, `NESRECOMP_STEREO_SFX`, `NESRECOMP_OVERCLOCK`, `NESRECOMP_JUMP_BUFFER`, `NESRECOMP_COYOTE_TIME`, `NESRECOMP_HOVER_BUTTON`, `NESRECOMP_KEEP_ABILITY_ON_HIT`, `RECOMPLAUNCHER_DATA`.
- **Hotkey rules (`[hotkeys]` in `keybinds.ini`):** Generated automatically on first launch (and appended on upgrades). Accepts SDL key names, modifier combinations (`Ctrl+`, `Alt+`, `Shift+`, e.g. `Ctrl+M` or `Shift+L`), or `none` to disable. Reserved runner keys (`Tab`, `Escape`, `F1`–`F12`, `Alt+Enter`, `Ctrl+Z`) are rejected, and unmodified hotkeys that conflict with Player 1 bindings are ignored with a warning. On desktop, each hotkey displays a 3-second top-left OSD toast (`margin_style` and `expand_hud` only change when widescreen is active).
- **Linux Wayland default:** On Wayland sessions (`WAYLAND_DISPLAY` set), the runner automatically prefers the native `wayland` SDL2 video driver (falling back to X11/default SDL drivers if unavailable) to avoid XWayland + NVIDIA PRIME fullscreen tearing. Override manually with `SDL_VIDEODRIVER=x11` (or any SDL2 video driver).
- **Diagnostics & verification:** `--lag-report <path|->`, `--settings [1|0|toggle]`, `--test-determinism`, `--test-column-oracle`, `--widescreen-shots`.

</details>

---

---

## Technical & Developer Guide

*The sections below document the internal architecture, manual build process, detailed performance benchmarks, and automated verification suite.*

### Architecture & Technical Highlights

- **Static C11 Recompilation (Zero CPU Emulation):** All 6502 code is statically recompiled via [NESRecomp](https://github.com/baiconhair/nesrecomp) into 102 split C11 bank translation units with partitioned per-bank dispatch tables.
- **Accurate MMC3 Support:** Custom `$D805` trampoline (`TRAMP_MMC3_REGION`), runtime bank switching, `$C0BE` `absorb_jsr_ret`, and Bank 17 indirect continuations.
- **No Sprite-per-Scanline Limit (`ppu_renderer.c`, `kirby_widescreen_renderer.c`):** Renders all active OAM sprites (plus WideActors 16-bit shadow OAM entries) without enforcing the original NES 8-sprites-per-scanline hardware limit, eliminating sprite dropout and flicker with zero impact on simulation determinism.
- **Bit-Exact 4:3 Determinism & Enhancement Modules:**
  - **Widescreen** (`kirby_widescreen_renderer.c`) maintains 100% bit-exact 4:3 simulation determinism, zoom modes (`100%` 240p, `115%` 208p, `125%` 192p), configurable margin styles, and expanded HUD.
  - **Procedural Side Borders** (`pillarbox_border.c`) with temporal smoothing whenever lateral black bars are present.
  - **WideActors** (`kirby_wide_actors.c`): expanded actor spawning, 16-bit metasprite shadow OAM, Warp Star bounds, and culling windows for widescreen margins.
  - **Smooth Sprites** (`kirby_sprite_interpolator.c`): fade-in/fade-out dissolve interpolation for sprite spawns and edge despawns.
  - **Planar Water Reflections & Underwater Transparency** (`kirby_reflections.c`): driven by the game's Bank `0x12` collision table and pre-IRQ sprite layer.
  - **Diegetic 8-Bit Emissive Lighting** (`kirby_emissive_lights.c`): integer Bayer 4×4 dithered local lighting around luminous Copy Abilities, stars, Warp Stars, Cool Spook, and luminous boss attacks (Mr. Shine & Mr. Bright, Kracko, Heavy Mole, Dedede, Nightmare), including short-range torchlight in unlit dark rooms with zero impact on simulation determinism.
  - **ROM-Driven Environmental Effects** (`kirby_env_effects.c`): deterministic integer post-render atmosphere across all 327 rooms — physics-driven wind & underwater current streaks (`$7F00` props `0x01..0x0C` & `0x31..0x3C`), underwater rising bubbles & surface caustics (`col & 0x80`), outdoor snowfall & ice crystal aurora shimmer (`cset 0x0C/0x0D`, `$058F`), and night/space/Fountain starfield twinkle (`cset 0x19/0x1A/0x36`, rooms `0x000E/0x0012/0x0013`) with zero false positives in caves or dark rooms and zero impact on simulation determinism.
  - **Animated Gravity Stars (7-5)** (`kirby_animated_stars.c`): scrolling star columns in Rainbow Resort Stage 5 (`room 0x00A5`), flowing in each column's gravity current direction (up for `prop 0x03`, down for `prop 0x09`) with full sprite occlusion and zero impact on simulation determinism.
  - **Kirby Ability Colors** (`kirby_ability_colors.c`): per-OAM entity slot tracking supporting `raw`/`2c02`/`fbx` NES palettes and expanded RGB with zero impact on enemies or simulation determinism.
  - **Audio & Performance Internals:** Lazy event-driven APU, authentic 14 kHz NES low-pass filter, optional Fast APU audio batching, directional spatial stereo SFX (`kirby_spatial_sfx.c`), selective LTO, selective `-O3`, and 2-stage PGO (`make pgo`).
  - **Platforms & Saves:** Linux x86_64 (SDL2), Windows x64 (MinGW-w64 experimental, bundled `SDL2.dll`), Headless (`kirby_recomp_headless`, zero SDL2 dependency), Android (`android/`, SDL2 + JNI bridge), and battery-backed SRAM (`saves/kirbys_adventure_usa.srm`).
- **RecompLauncher Integration:** Ships [`recomplauncher.json`](recomplauncher.json) and portable entrypoints ([`kirby-recomp.sh`](kirby-recomp.sh) for Linux, [`kirby-recomp.cmd`](kirby-recomp.cmd) / [`kirby-recomp.ps1`](kirby-recomp.ps1) for Windows). Compiles locally inside `{data}/build/` without modifying `{install}`, honors `RECOMPLAUNCHER_DATA` for `config.ini`, `saves/`, `savestates/`, and `keybinds.ini`, and on Windows provides `default: true` `prepare.options` checkboxes to download SHA-256–verified portable **w64devkit 2.12.1** (`gcc` + `make`, ~66 MB) and **Python 3.12.10 embeddable** (~11 MB) into `{data}/toolchain/` only when missing locally.

> **Hover Button & Jump Assist interaction:** `both` allows starting hover with a mid-air `A` press (in the authentic NES inflate window) in addition to `Up`; `jump` makes hover start and wing flaps `A`-only while keeping `Up` for doors, ladders, and swimming. When combined with **Coyote Time**, coyote jumps take priority over starting hover; when combined with **Jump Buffer**, pressing `A` while falling close to safe dry ground prioritizes Jump Buffer over starting hover (over pits, water, or spikes, `A` still hovers normally).

> **Attract-mode demo sync:** During the title-screen attract-mode demo, `WideActors` automatically pauses enemy wide-spawning (keeping 16-bit margin sprites and Kirby projectiles active) and `Jump Buffer` / `Coyote Time` / `Hover Button` pause to keep demo input playback in sync and prevent sprite CHR bank conflicts; everything resumes automatically as soon as you start playing.

---

### Building from Source

#### Requirements
- **Linux x86_64** (Ubuntu / Debian or compatible) or **Windows x64** (MSYS2 UCRT64 / MinGW-w64)
- **GCC / Clang** supporting C11 (`x86_64-w64-mingw32-gcc` when cross-compiling for Windows from Linux)
- **GNU Make** (`make` on Linux, `mingw32-make` on Windows)
- **Python 3** (used by `apply_patches.sh` / `patches/patch_generated.py`)
- **SDL2 development libraries** (`libsdl2-dev` or `libSDL2-2.0.so.0` on Linux; Windows x64 `SDL2.lib` / `SDL2.dll` are bundled under `nesrecomp/runner/external/SDL2/`) — not required for `make headless`
- A legally dumped copy of **Kirby's Adventure (USA)** (full iNES `.nes` file: `786,448` bytes):
  - **USA (PRG0):** CRC32 `0x4F20B058` (headerless No-Intro CRC32 `0xD7794AFC`)
  - **USA (Rev 1 / PRG1):** CRC32 `0xC68F0885` (headerless No-Intro CRC32 `0x5ED6F221`)

#### Build Steps

1. Clone with submodules initialized:
   ```bash
   git clone --recursive https://github.com/baiconhair/kirby-adventure-recomp.git
   cd kirby-adventure-recomp
   ```
   *(If you are only building on Linux, you only need the `nesrecomp` submodule: `git submodule update --init nesrecomp`.)*

2. Place your legally dumped ROM in the project root (or pass `ROM=...`) and generate the recompiled C sources + apply all enhancement hooks:
   ```bash
   # USA (PRG0):
   make generate ROM="Kirby's Adventure (USA).nes"

   # USA (Rev 1 / PRG1):
   make generate ROM="Kirby's Adventure (USA) (Rev 1).nes" ROM_REV=rev1
   ```
   This compiles `nesrecomp/NESRecomp`, runs static recompilation using `game.toml` (or `game_rev1.toml` for `ROM_REV=rev1`), and idempotently applies & verifies all enhancement hooks via `./apply_patches.sh` (`patches/patch_generated.py`).

3. Build the native executable:
   ```bash
   # USA (PRG0):
   make -j$(nproc)

   # USA (Rev 1 / PRG1):
   make -j$(nproc) ROM_REV=rev1
   ```

4. Run the game using the helper script or directly:
   ```bash
   ./run_kirby.sh
   # or:
   ./kirby_recomp "Kirby's Adventure (USA).nes"
   ```

#### Additional Build Targets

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

### Performance & Verification

#### Detailed Benchmarks

Measured over 1,000 gameplay frames (300-frame warmup, median of 3 hermetic runs) on Linux x86_64 (`i5-7200U`, GCC 15.2.0, `-O2 -flto=auto`) using `tests/inputs/vv_gameplay.inp` (full breakdown and methodology notes in [BENCHMARK_BASELINE.md](BENCHMARK_BASELINE.md)):

| Build / Mode | Median FPS | Frame Time | Speedup vs. Baseline |
| :--- | :---: | :---: | :---: |
| Initial Baseline (Stage 1) | 286.0 FPS | 3.496 ms | 1.00× |
| **Headless Minimal (`kirby_recomp_headless`)** | **15,511.6 FPS** | **0.064 ms** | **54.24×** |
| **SDL Present 4:3 (`--benchmark-sdl`, `offscreen/opengl`)** | **3,516.5 FPS** | **0.284 ms** | **12.30×** |
| **SDL Present 16:9 (`--benchmark-sdl --widescreen`)** | **2,206.2 FPS** | **0.453 ms** | **7.71×** |

#### Verification & Benchmark Commands

Run the hermetic determinism & widescreen verification suite (4:3 baseline + repeatability, 16:9 Constraint 1, column oracle tiles + palette, WideActors, CleanScrolling, WaterReflections + SmoothSprites, and Overclock 100%, checking all 60 framebuffer hashes and full V7 architectural state without touching `saves/` or `config.ini`):
```bash
./test_determinism.sh
```

Run the extended matrix (adds `NESRECOMP_FORCE_RENDER=1` parity, 21:9, HUD/margin styles, JumpBuffer + CoyoteTime, FastAPU, plus the World 1 replay suite if `tests/inputs/world1.inp` exists), run World 1 standalone (`--world1`), or update `tests/determinism_baselines.env` after intentional changes:
```bash
./test_determinism.sh --full
./test_determinism.sh --world1
./test_determinism.sh --full --update-baselines
./test_determinism.sh --bin ./kirby_recomp_headless
```

Audit interpreter fallback telemetry directly against the known PRG0 allowlist:
```bash
python3 tests/check_fallback_log.py /path/to/fallback.jsonl tests/interp_allowlist_prg0.txt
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
