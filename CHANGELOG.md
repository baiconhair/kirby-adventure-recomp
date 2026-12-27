# Changelog

All notable changes to this project will be documented in this file.

## [0.6.0] - 2026-12-27 (Experimental / WiP)

This update adds a desktop **in-game Pause & Settings menu** (accessible via `Esc` or the gamepad Guide button), along with new optional enhancements: **Kirby Ability Colors** (authentic NES or expanded RGB palettes), **procedural side borders** (*Ambient Blur*, *Color Match*, or *CRT Bezel*) to fill lateral black bars, **Hover Button** options (letting mid-air `A` hover alongside or instead of `Up`), and **Animated Gravity Stars** in Rainbow Resort 7-5. It also adds **remappable enhancement hotkeys** with desktop OSD notifications, expands **Emissive Lighting**, makes **CRT Aspect Ratio** available in both Original and Widescreen modes, fixes edge cases in **Ability Colors**, **Smooth Sprites**, **Water Reflections**, and **WideActors**, and delivers major efficiency improvements under the hood.

### Added
- **In-Game Pause & Settings Overlay (`nesrecomp`, `extras.c`, `Makefile`, `android/app/CMakeLists.txt`, `tests/test_overlay_helpers.c`)**: added a desktop SDL2 overlay menu opened with `Esc` or the gamepad Guide button (Android continues to use the QuickMenu; `overlay_menu.c` is compiled into the Android CMake build), with a one-time 3-second first-launch `"Press Esc for Menu"` OSD toast (persisted via `[Launcher] OverlayHintShown`), proportional font rendering, live display/geometry re-rendering, disk-backed config snapshot persistence, dirty restart badge, reset-to-default, keycap badges for options with active hotkeys, CLI/env config sync, disabled-reason hints, raw mouse coordinate handling under logical scaling, and 1-player seat reporting (removing the Overclock slider and hiding Zoom and extra player seats).
- **Kirby Ability Colors (`kirby_ability_colors.c`, `kirby_ability_colors.h`, `patches/patch_generated.py`, `kirby_reflections.c`, `kirby_widescreen_renderer.c`, `extras.c`, `nesrecomp`, `recomplauncher.json`, `keybinds.ini`, `tests/test_ability_colors.c`)**: added optional per-ability Kirby recoloring (`Off (Stock NES)`, `NES Palette`, `Expanded RGB`; CLI `--ability-colors`, env `NESRECOMP_ABILITY_COLORS`, default hotkey `C`) using bank31 OAM tracking, with standalone unit tests.
- **Side Borders (Pillarbox) (`nesrecomp/runner/src/pillarbox_border.c`, `extras.c`, `recomplauncher.json`, `keybinds.ini`, `android/app/CMakeLists.txt`, `tests/test_pillarbox_border.c`)**: added optional procedural side borders (`Off (Black)`, `Ambient Blur`, `Color Match`, `CRT Bezel`) with adjustable intensity (`0–100%`) and default hotkey `B`.
- **Hover Button Modes & Native Jump Buffer (`kirby_jump_assist.c`, `kirby_jump_assist.h`, `patches/patch_generated.py`, `extras.c`, `nesrecomp`, `recomplauncher.json`, Android, `tests/test_hover_button.c`)**: added `HoverButton` (`Up Only (NES)`, `Jump + Up (Both)`, `Jump Only (A)`; CLI `--hover-button`, env `NESRECOMP_HOVER_BUTTON`, `[Enhancements] HoverButton`) with Coyote Time priority over hover and Jump Buffer priority over hover when falling near safe dry ground (not over water or spikes); patched `func_AAE8_b16` (`$8AE8`) for native Jump Buffer consumption plus `func_AB06_b16` (inflate) and the `A883`/`A9F7` flap masks; added a Hover Button page to the Android Gameplay quick menu and standalone unit tests.
- **Animated Gravity Stars (7-5) (`kirby_animated_stars.c`, `kirby_animated_stars.h`, `kirby_widescreen_renderer.c`, `extras.c`, `nesrecomp`, `recomplauncher.json`, `android/app/CMakeLists.txt`, `tests/test_animated_stars.c`)**: added optional scrolling star columns in Rainbow Resort Stage 5 (`room 0x00A5`) with standalone unit tests.
- **Remappable Enhancement Hotkeys & OSD Toasts (`extras.c`, `keybinds.ini`, `nesrecomp`, `README.md`)**: added the `[hotkeys]` section in `keybinds.ini` (`margin_style = M`, `expand_hud = H`, `emissive_lights = L`, `pillarbox_border = B`, `ability_colors = C`) with SDL key name/modifier/disable (`none`) support, conflict/reserved-key checks, and desktop OSD toasts for Kirby enhancement hotkeys.
- **Expanded Emissive Lighting (`kirby_emissive_lights.c`)**: added emissive lighting coverage for Sparky, Flamer, elemental damage (reading Kirby task coroutine bank/IP), bursts, Goal Door stars, Copy Ability attacks (`$05E1 == 0x0C`), and dark-sky halos.
- **Linux GCC CI & Unit Tests (`.github/workflows/ci-linux.yml`, `Makefile`, `tests/`)**: added Ubuntu 22.04 CI running unit tests, ASan/UBSan checks, and package/launcher verification; added standalone unit tests for **Overlay Helpers**, **Ability Colors**, **Pillarbox Border**, **Water Reflections**, **Animated Stars**, **Hover Button**, and expanded **WideActors** Warp Star tests.

### Fixed
- **Ability Colors (`kirby_ability_colors.c`, `kirby_ability_colors.h`, `patches/patch_generated.py`, `tests/test_ability_colors.c`)**: fixed `$603D` SRAM flicker, added Warp Star / `$DDAA` special draw function support alongside `$DDA3`, and adjusted Cutter RGB colors.
- **Smooth Sprites Kirby Exemption (`kirby_sprite_interpolator.c`)**: exempted Kirby OAM slots using the exact active ownership mask from `kirby_ability_colors_active_mask()` (covering slots `>= 4` such as Warp Star, Goal Game, and Kirby Dance) with fallback to slots `0..3`.
- **Water Reflections Surface Detection (`kirby_reflections.c`, `tests/test_water_reflections.c`)**: added reflection support beneath one-way platforms and special passable tiles while excluding submerged doors (`0x58`/`0x59`); added a `ppu_renderer_get_sprite_palette_override` stub for the unit test.
- **WideActors Warp Star Despawn & Stale-Slot Skip (`kirby_wide_actors.c`, `kirby_wide_actors.h`, `patches/patch_generated.py`, `tests/test_wide_actors_locks.c`)**: preserved Warp Star despawn lock clearing and stale-slot skip-lock promotion against 4:3 double-spawns without affecting non-Warp-Star items.
- **Emissive Lighting Alignment, Calibration & Fades (`kirby_emissive_lights.c`)**: fixed widescreen `bg_opaque` alignment, calibrated light radii, intensities, and daytime floor, and suppressed emissive lighting during door palette fades.
- **Jump-Assist Patch Scoping (`patches/patch_generated.py`, `nesrecomp`)**: strictly scoped the post-script jump-assist hook to `func_CD24_body` and updated `nesrecomp` interpreter telemetry.
- **Overlay & Runner Refinements (`nesrecomp`, `extras.c`)**: fixed preview, border sync, input latch, gating, and redraw performance; initialized the persisted config snapshot when `config.ini` is missing; honored config deadzone on 2-seat games; fixed hotkey edge state and disabled reasons; switched mouse handling to raw `SDL_GetMouseState` coords; and updated overlay labels/descriptions for *Animated Gravity Stars (7-5)*, *Smooth Sprites*, *Jump Buffer*, and *Coyote Time*.
- **CRT Aspect Ratio (`extras.c`, `recomplauncher.json`, `nesrecomp`)**: made the **CRT Aspect Ratio** setting available in both Original and Widescreen display modes (still off by default) and allowed `--crt-aspect` in any CLI order alongside `--widescreen`.
- **Android Build (`android/app/CMakeLists.txt`)**: added `pillarbox_border.c` to the runner sources.

### Changed
- **Documentation & Launcher (`README.md`, `recomplauncher.json`, `CHANGELOG.md`, `BENCHMARK_BASELINE.md`)**: updated RecompLauncher settings count to 28, documented `[hotkeys]`, OSD toasts, `HoverButton`, `PillarboxBorder`, `AnimatedStars`, `AbilityColors`, and the `Esc`/Guide overlay menu, clarified Wayland preference wording in `0.5.0`, and updated `BENCHMARK_BASELINE.md` with Stage 7 results.

### Performance
- **Stage 7 CPU, Runtime, APU & VFX Optimizations (`nesrecomp`, `game.toml`, `kirby_emissive_lights.c`, `kirby_widescreen_renderer.c`, `kirby_reflections.c`, `Makefile`, `android/app/CMakeLists.txt`, `BENCHMARK_BASELINE.md`)**: added lazy integer & event-driven APU (active-gameplay SIGPROF APU samples `66.2%` → `3.9%`, **0 LSB** diff across 264,166 `RECOMP_AUDIO_DEBUG` WAV samples), countdown instruction-boundary fast-path, A6 direct PRG/SRAM read and OAM/SRAM write fast-paths, 69 promoted switchable-bank entrypoints (`interp_instrs` `14,793,167` → `1,419,296`, **-90.4%**), emissive lighting circle clipping/LUTs/mode specialization, widescreen even-epoch BG written flag packing and gated color recording, water reflections LUT/dry-cell skipping, and selective `-O3` compilation. Measured **15,511.6 FPS** (Minimal 4:3, **54.24×** vs. Stage 1), **3,516.5 FPS** (SDL present 4:3, **12.30×** vs. Stage 1), and **2,206.2 FPS** (SDL present 16:9, **2.26×** vs. Stage 6).

---

## [0.5.0] - 2026-12-24 (Experimental / WiP)

Consider this a small Christmas gift for everyone playing: this update introduces optional **8-bit Emissive Lighting** around glowing Copy Abilities, stars, Warp Stars, Cool Spook, and luminous boss attacks (including torchlight in dark rooms), brings major **rendering performance gains** (~3× faster in 4:3 and ~2.8× in 16:9), adds new **display and audio options** (**CRT 4:3 aspect ratio**, **224p overscan crop**, **NES color palettes**, automatic **Wayland** preference on Linux, and a classic **14 kHz NES low-pass filter**), makes **savestates safer** with automatic pre-load backups, `Ctrl+Z` undo, OSD toasts, and Android confirmation/undo controls, and fixes parallax scrolling in final-stage scenes along with missing code paths for **Meta Knight** and the **ending credits**.

### Added
- **Diegetic 8-Bit Emissive Lighting (`kirby_emissive_lights.c`, `kirby_emissive_lights.h`, `extras.c`, `nesrecomp`, Android, `recomplauncher.json`)**: added optional integer Bayer 4×4 dithered local lighting (`Enhancements/EmissiveLights`, off by default, CLI `--emissive-lights` / `--no-emissive-lights`, env `NESRECOMP_EMISSIVE_LIGHTS`, desktop hotkey `L`) covering luminous Copy Abilities (Fire, Spark, Fireball, Beam, Laser, Light, Crash, UFO, Star Rod, Invincibility Candy), stars, Warp Stars, Cool Spook, and bosses (Mr. Shine & Mr. Bright, Kracko, Heavy Mole, Dedede, Nightmare), including short-range torchlight in dark rooms and proper 16:9 BG mask alignment, persisted in `config.ini` and exposed in **RecompLauncher** and the **Android** QuickMenu/JNI bridge.
- **Display Presentation Options (`nesrecomp`, `extras.c`, `recomplauncher.json`, `README.md`)**: added optional **CRT 4:3 Aspect Ratio** (`Display/CrtAspect`, `--crt-aspect` / `--no-crt-aspect`, `NESRECOMP_CRT_ASPECT`), **Crop Overscan (224p)** (`Display/OverscanCrop`, `--overscan-crop` / `--no-overscan-crop`, `NESRECOMP_OVERSCAN_CROP`), and selectable **Color Palette** (`Display/Palette`: `raw`, `2c02`, `fbx`, `--palette`, `NESRECOMP_PALETTE`).
- **Savestate Undo Safety & OSD Toasts (`nesrecomp`, Android)**: added rotating pre-load undo backups (`undo_1.sav`–`undo_3.sav`), atomic SRAM `backup_bytes` / `force_flush` helpers, desktop `Ctrl+Z` undo within 30 seconds (with hold-to-confirm override after 30 s) and top-left OSD toasts, plus load confirmation dialogs and a compact undo button in the **Android** QuickMenu.
- **Authentic 14 kHz NES Hardware Low-Pass Filter (`nesrecomp`)**: added a 1st-order 14 kHz RC low-pass stage to the APU filter chain alongside the existing 90 Hz / 440 Hz high-pass filters.
- **Native Wayland Video Preference on Linux (`nesrecomp`, `README.md`)**: automatically prefers the native `wayland` SDL2 video driver when `WAYLAND_DISPLAY` is set (falling back cleanly to default SDL drivers if unavailable) and logs the active video driver and VSync state on startup.
- **Widescreen Technical Notes (`docs/kirby_widescreen/`)**: updated widescreen documentation with dark-room HUD palette splits, 16:9 snapshot coordinates, Cool Spook class, ending credits demo state, and Meta Knight jump tables.

### Fixed
- **Missing Recompiled Entrypoints (`game.toml`)**: seeded missing `bank16` / `bank17` ending credits entrypoints and `bank21` Meta Knight `JMP ($6038)` jump-table targets.
- **Multi-Band Parallax & Mid-Frame `$2005` IRQs (`kirby_widescreen_renderer.c`, `nesrecomp`)**: preserved vertical scroll on mid-frame `$2005`-only IRQs, exposed per-scanline scroll from the PPU, and rendered continuous per-scanline parallax in final IRQ scenes.
- **Clean 224p Overscan Texture Sizing (`nesrecomp`)**: sized the native SDL texture to visible height for clean 224p overscan presentation and preserved `NESRECOMP_PALETTE` fallback handling.
- **Headless SDL2 Stubs (`kirby_headless_stubs.c`)**: added missing stubs for `SDL_GetTicks64`, `SDL_GetRenderDrawColor`, `SDL_GetRenderDrawBlendMode`, `SDL_SetRenderDrawBlendMode`, `SDL_RenderDrawRect`, `SDL_GetModState`, and `SDL_SetTextureScaleMode` so `make headless` links cleanly.

### Changed
- **Clearer RecompLauncher Settings & README (`recomplauncher.json`, `README.md`, `extras.c`)**: refined labels and help text for *Aspect Ratio / Widescreen* (`Off (Original)`), *Color Palette*, *Widescreen Margin Style*, *Wide Actors*, and *Emissive Lighting*, listed `--overscan-crop` / `--no-overscan-crop` / `--palette` in CLI usage, and updated the documented launcher settings count to 23.

### Performance
- **Stage 6 PPU & Widescreen Optimizations (`nesrecomp`, `kirby_widescreen_renderer.c`, `BENCHMARK_BASELINE.md`)**: added an unrolled 8-pixel native BG span fast-path, hoisted scanline/column invariants, skipped dead pre-BG fills, widened margin clears, gated reflection snapshot writes on active features, and converted `fill_hud_margin` to row-major order. Measured **1,976.4 FPS** (minimal), **1,383.0 FPS** (SDL present 4:3, `ppu_render` **3.13×** faster), and **977.9 FPS** (SDL present 16:9, `ppu_render` **2.80×** faster).

---

## [0.4.0] - 2026-12-22 (Experimental / WiP)

This update adds optional **underwater sprite translucency** so Kirby and submerged characters blend naturally beneath water surfaces, brings **widescreen** and **vertical zoom** support to the Story screen and all three minigames (**Crane Fever**, **Egg Catcher**, and **Quick Draw**, including explanation and bonus summary screens), keeps the title-screen attract demo running smoothly when **WideActors** is enabled, and makes **RecompLauncher** Easy Setup on Windows and Linux much more reliable with early ROM verification and clearer settings descriptions.

### Added
- **Underwater Sprite Translucency (`kirby_reflections.c`, `extras.c`, `nesrecomp`, Android, `recomplauncher.json`)**: added the optional `UnderwaterTranslucency` enhancement (off by default) to blend sprites beneath water surfaces, wired across `config.ini`, CLI/environment flags, **RecompLauncher**, and the **Android** QuickMenu/JNI bridge.
- **Widescreen Story, Subgame Explanations & Minigames (`kirby_widescreen_renderer.c`, `kirby_room_state.h`, `extras.c`)**: extended widescreen rendering to the **Story screen** (all pages, including extended falling stars), subgame explanation screens, and **Crane Fever**, **Egg Catcher**, and **Quick Draw** (including *Bonus* and *No Bonus* summary screens), plus centered vertical zoom during minigame gameplay.
- **Early ROM Verification & Linux SDL2 Hint (`kirby-recomp.sh`, `kirby-recomp.ps1`, `recomplauncher.json`)**: validated the USA PRG0 ROM dump early during Easy Setup (exit code `4`) with headerless-CRC detection hints for Rev1/Europe ROMs and improved Linux SDL2 setup guidance.
- **SDL Benchmark Mode (`nesrecomp`, `BENCHMARK_BASELINE.md`, `benchmark_baseline.json`, `README.md`)**: added `--benchmark-sdl` with `sdl_present` breakdown, re-measured performance baselines, and synced `README.md` metrics.
- **Hermetic Determinism Suite (`test_determinism.sh`, `extras.c`, `tests/determinism_baselines.env`, `tests/fixtures/vv_gameplay.srm`)**: rewrote the determinism suite with hermetic isolation, versioned SRAM fixture, and full V7 savestate + subsystem state hashing (`kirby_jump_assist`, `kirby_wide_actors`).

### Fixed
- **WideActors Title-Screen Attract Demo (`kirby_wide_actors.c`, `kirby_sprite_interpolator.c`, `patches/patch_generated.py`, `tests/test_wide_actors_locks.c`)**: switched WideActors to a selective demo-safe mode during the attract-mode title demo—pausing lateral enemy spawning while keeping 16-bit metasprites and Kirby projectile culling active—by splitting the metasprite render and selective culling hooks, with new unit tests covering demo suspension, savestate behavior, and bounds.
- **Widescreen Minigame & Story Edge Cases (`kirby_widescreen_renderer.c`, `kirby_room_state.h`)**: kept the Story screen in widescreen across all pages, synchronized Quick Draw screen shake (`scroll_y >= 240`), and cleaned up a Quick Draw *No Bonus* edge artifact.
- **Windows Easy Setup & Toolchain Reliability (`Makefile`, `kirby-recomp.ps1`, `kirby-recomp.sh`, `.github/workflows/ci-windows.yml`)**: avoided the WindowsApps `python` store alias under `w64devkit`, quoted `PYTHON` and scanned all `PATH` matches, scoped POSIX `mkdir`/`cp` to `sh.exe` shells only, avoided piping native output to `Select-Object -First 1`, validated toolchain/ROM/SDL2 prerequisites early, and expanded Windows CI checks on PowerShell 5.1.

### Changed
- **Clearer RecompLauncher Settings (`recomplauncher.json`, `README.md`, Android QuickMenu)**: simplified technical jargon in launcher descriptions and updated WideActors user-facing notices for selective demo mode.
- **English Benchmark Documentation (`BENCHMARK_BASELINE.md`)**: translated the benchmark baseline report to English for consistency with the rest of the repository.

---

## [0.3.1] - 2026-12-20 (Experimental / WiP)

On **Windows**, **RecompLauncher** Easy Setup can now automatically download portable build tools (**w64devkit** and **Python 3**) when your PC doesn't already have them installed—no administrator rights, installers, or manual setup required. Players who already have compatible tools installed won't download anything extra, and both options can be toggled off directly on the setup screen.

### Added
- **Portable Windows Toolchain Options (`recomplauncher.json`, `kirby-recomp.ps1`)**: added two `os: ["windows"]`, `default: true` checkboxes under `prepare.options` (`install_w64devkit` and `install_python`) that download pinned, SHA-256–verified releases of **w64devkit 2.12.1** (`gcc` + `make`, ~66 MB) and **Python 3.12.10 embeddable** (~11 MB) into `{data}/toolchain/` only when missing locally, reusing existing system or cached installations automatically.
- **Windows CI Portable Toolchain Validation (`.github/workflows/ci-windows.yml`)**: added manifest checks for both `prepare.options` entries, PowerShell 5.1 parser validation for `kirby-recomp.ps1`, and an end-to-end download, SHA-256, silent extraction (`7z.sfx` `-y -o`), and stdlib self-test for both portable packages on `windows-latest`.

### Changed
- **Windows Easy Setup Error Messages (`Makefile`, `kirby-recomp.ps1`)**: updated `exit_codes["3"]` in the Windows package manifest and PowerShell missing-tool diagnostics to direct users to the portable toolchain checkboxes in Easy Setup.
- **Documentation (`README.md`)**: documented the optional portable Windows toolchain downloads and `{data}/toolchain/` layout under Easy Setup.

---

## [0.3.0] - 2026-12-19 (Experimental / WiP)

This update brings seamless **widescreen support** to the title screen, File Select popup, startup intro, and pause menus (eliminating black sidebars outside gameplay), fixes **WideActors** enemy respawns and duplicates across room transitions, pauses, and savestate loads, improves **RecompLauncher** setup error diagnostics on Linux and Windows, and refines the **Android** interface with consistent English text and clearer saved-state slot indicators.

### Added
- **Widescreen Front-End & Pause Screens (`kirby_widescreen_renderer.c`, `kirby_room_state.h`)**: extended widescreen rendering with exact periodic star wallpapers and split backdrops on the **Title Screen**, **File Select popup**, and **Pause screens** (both ability card and cleared-stage exit menu, including left-8px unclip and solid pink lower margins), plus backdrop fill on the **"Drawing Kirby" intro**.
- **WideActors Telemetry & Unit Tests (`kirby_wide_actors.c`, `tests/test_wide_actors_locks.c`, `Makefile`)**: added spawn lifecycle telemetry counters and the `make test-wide-actors` suite covering 8 lock-lifecycle scenarios (room-init, blanking, pause, viewport exit, slot saturation, savestate reseed, item protection, and mid-room enable).
- **Android Savestate Slot Indicator (`kirby_android_bridge.c`, `KirbyBridge.kt`, `QuickMenuDialog.kt`)**: darkened savestate slots that already contain saved data via `nativeHasSavestate` so occupied slots stand out at a glance.
- **Windows CI Argument & Diagnostics Check (`.github/workflows/ci-windows.yml`)**: verified `kirby-recomp.cmd` → `kirby-recomp.ps1` → `NESRecomp.exe` passes ROM paths (with spaces and apostrophes) and `--game` cleanly and emits structured failure diagnostics to `stderr`.

### Fixed
- **WideActors Spawn Lock Lifecycle & 4:3 Center Priority (`kirby_wide_actors.c`, `kirby_wide_actors.h`, `patches/patch_generated.py`)**: preserved spawn locks across room-init, blanking, pause screens, and savestate reloads; migrated the room-init hook from `label_E902` to `label_E93F`; added room-load lock reset (`label_E6AE`) and immediate native spawn lock commits (`$EA56`); grid-aligned savestate reseed snapshots so new edge columns are not swallowed; protected items, Warp Stars, switches, and bosses from speculative reseed locking; and separated active-only reseed when enabling WideActors mid-room.
- **Room-State Detection Outside Gameplay (`kirby_room_state.h`)**: excluded pause (`$051E == 0x07`) and non-stage screens (`$0180 == 0` or `0x06`) from `kirby_is_in_active_room()` so stale `$055F` room IDs left by attract-mode demos no longer misclassify the title screen, File Select, or intro.
- **RecompLauncher Setup Failure Diagnostics (`kirby-recomp.sh`, `kirby-recomp.ps1`)**: emitted full structured failure diagnostics (`=== Setup Step Failed ===` with step name, paths, compiler/tools, arguments, output excerpt, and log path) to `stderr` whenever any setup step fails.
- **Windows CI MSYS2 Path Resolution (`.github/workflows/ci-windows.yml`)**: switched the PowerShell build test to use `steps.msys2.outputs.msys2-location` for `ucrt64\bin`.

### Changed
- **Android UI Translation (`KirbyActivity.kt`, `QuickMenuDialog.kt`, `TouchOverlayView.kt`)**: translated Android UI labels and dialogs to English for consistency with the rest of the project.
- **WideActors Determinism Baseline (`test_determinism.sh`)**: updated expected WideActors checksums (`frame 5600`: `2ff78a06`, final CRC: `686E5536`, cumulative CRC: `D481B59F`) following the spawn-lock fixes (4:3, 16:9, and CleanScrolling baselines remain unchanged).

---

## [0.2.4] - 2026-12-18 (Experimental / WiP)

This hotfix resolves a Windows **RecompLauncher** Easy Setup failure where compilation stopped immediately (`The syntax of the command is incorrect.`), prevents setup hangs when launched from a GUI app, produces standalone Windows binaries without extra MinGW runtime DLL dependencies, and brings faster Easy Setup compilation, live progress updates, and diagnostic logging to both **Windows and Linux**.

### Fixed
- **Windows `mingw32-make` Directory Creation (`Makefile`)**: replaced the fragile `$(SHELL)` detection (`mkdir -p` failing under `cmd.exe` with `The syntax of the command is incorrect.`) with a single shell-agnostic `$(OBJ_DIR)/.dirs_ready` target using Python.
- **Windows Link & LTO Stability (`Makefile`)**: disabled `-flto=auto` by default on `TARGET_OS=windows` to prevent `mingw32-make` / `lto-wrapper` deadlocks and link stalls, added `@link.rsp` response-file linking to avoid `cmd.exe`'s 8,191-character command-line limit, and linked with `-static` (`NESRecomp.exe`) / `-static-libgcc` (`kirby_recomp.exe`) so no external MinGW runtime DLLs are required.
- **Windows & Linux Easy Setup Wrappers (`kirby-recomp.cmd`, `kirby-recomp.ps1`, `kirby-recomp.sh`)**: added `-NonInteractive -InputFormat None` and `< NUL` to prevent PowerShell 5.1 stdin-pipe hangs under GUI launchers, isolated intermediate builds in a space-free `%TEMP%` directory on Windows (avoiding OneDrive locks and spaces/apostrophes in paths), auto-detected common MSYS2/w64devkit/Python locations, and prevented build errors from colliding with RecompLauncher's exit codes `2`/`3`.

### Changed & Performance
- **Faster Easy Setup & Live Progress (`Makefile`, `kirby-recomp.ps1`, `kirby-recomp.sh`)**: compiled the 102 generated bank files with `-O1` during RecompLauncher Easy Setup on both Windows and Linux (preserving `-O2` for runner/game/dispatch and `-O2 -flto=auto` for manual Linux `make` builds), added real-time per-file compilation progress (`0.60`–`0.93`) and `{data}/prepare.log` diagnostics on both platforms, and expanded `.github/workflows/ci-windows.yml` to verify `cmd.exe`-only builds (no `sh.exe` in `PATH`), DLL imports, and redirected-stdin behavior on `windows-latest`.

---

## [0.2.3] - 2026-12-18 (Experimental / WiP)

This update fixes a configuration bug where widescreen and widescreen-dependent settings chosen in **RecompLauncher** were ignored on launch, lets you use **keyboard and gamepad at the same time** without switching settings, and adds **21:9 Ultrawide** and **Fit Window** aspect ratio choices directly in the launcher UI.

### Added
- **Simultaneous Keyboard + Gamepad Input (`nesrecomp`)**: added bitmask source mode `3` (`Keyboard + Gamepad`) for Player 1 across `config.c`, `main_runner.c`, and `controller.c`, and made it the default so both keyboard and a connected gamepad work immediately at the same time.
- **RecompLauncher Aspect Ratio & Input Controls (`recomplauncher.json`)**: expanded the widescreen selector into **Aspect Ratio / Widescreen** (`4:3`, `16:9`, `21:9 Ultrawide`, `Fit Window`) writing both `Display/Widescreen` and `Display/AspectMode`, and exposed **Player 1 Input** (`Keyboard + Gamepad`, `Keyboard Only`, `Gamepad Only`) under `Input`.

### Fixed
- **RecompLauncher Widescreen Setting Ignored (`extras.c`)**: `game_on_init()` now promotes `NES_ASPECT_STOCK` to `NES_ASPECT_16_9` whenever `Display/Widescreen=1` is set without an explicit `Display/AspectMode`, ensuring RecompLauncher's widescreen toggle (and dependent options like `MarginStyle`, `ExpandHud`, and `WideActors`) take effect immediately.
- **`keybinds.ini` Path Isolation (`nesrecomp`)**: `derive_ini_path()` in `nesrecomp/runner/src/keybinds.c` now honors `RECOMPLAUNCHER_DATA` so `keybinds.ini` is stored in `{data}/keybinds.ini` rather than `{data}/build/keybinds.ini`.

---

## [0.2.2] - 2026-12-18 (Experimental / WiP)

This hotfix resolves a final-step link failure during RecompLauncher's Easy Setup on Linux (and prevents the same issue on Windows) when the game is installed inside a folder with spaces in its path—such as RecompLauncher's default `Recomp Library` directory.

### Fixed
- **RecompLauncher Easy Setup LTO Link in Paths with Spaces (Linux)**: `kirby-recomp.sh` now overrides `TMPDIR`, `TMP`, and `TEMP` to a space-free temporary directory inside `/tmp` during `--prepare`, preventing GCC's `lto-wrapper` from failing when RecompLauncher sets `TMPDIR` inside `.../Recomp Library/.../.recomplauncher-tmp`.
- **RecompLauncher Easy Setup Path & Temp Isolation (Windows)**: `kirby-recomp.ps1` now routes MinGW `mingw32-make` build paths through a space-free NTFS directory junction and overrides `TMPDIR`/`TEMP`/`TMP` to a space-free scratch folder during `--prepare`, preventing both GNU Make and MinGW `lto-wrapper` failures in directories with spaces.

---

## [0.2.1] - 2026-12-18 (Experimental / WiP)

This release introduces initial **Windows x64** support (including automated Windows packaging for RecompLauncher) and fixes an Easy Setup bug on Linux when the game is installed inside folders with spaces in their name (such as RecompLauncher's default `Recomp Library` folder), alongside fresh animated 16:9 gameplay GIFs in the README.

### Added
- **Windows x64 Build & RecompLauncher Support**: added MinGW-w64 / MSYS2 (`TARGET_OS=windows`) support in `Makefile`, `kirby-recomp.cmd` / `kirby-recomp.ps1` Easy Setup & Play wrappers, `make package-windows` (generating `KirbyAdventureRecomp-<tag>-Windows-x64.zip` with bundled `SDL2.dll` and Windows-tailored `recomplauncher.json`), and Windows CI workflows (`.github/workflows/ci-windows.yml`, `.github/workflows/release.yml`, `tests/ci_generated_stub.c`).
- **Animated Gameplay Showcase (`README.md`)**: replaced static hero and gallery shots with optimized 16:9 pixel-art GIFs (Butter Building double 3D rotating towers with Fireball and Grape Garden action).

### Fixed
- **RecompLauncher Linux Easy Setup in Paths with Spaces**: `kirby-recomp.sh` now routes GNU Make's `GEN_DIR`, `OBJ_DIR`, `TARGET`, and `RECOMPILER` paths through a space-free temporary symlink in `/tmp` (cleaned up on exit), fixing Easy Setup failures in folders like `.../Recomp Library/kirby-adventure-recomp`, and `Makefile` quotes `"--dir=$(GEN_DIR)"`.
- **Missing Header in Portable Linux Tarball**: included `nesrecomp/common/` in `make package-linux` (and `make package-windows`) so `nes_video.c` compiles cleanly from unpacked release archives.
- **Windows Portability Fixes**: resolved Windows/MinGW build compatibility in `extras.c`, `kirby_widescreen_renderer.c`, and `kirby_headless_stubs.c`.

---

## [0.2.0] - 2026-12-17 (Experimental / WiP)

This update brings full **RecompLauncher** support—making it easy to verify your ROM, build automatically on Linux, and tweak all 17 display, audio, and gameplay enhancements straight from the launcher—alongside major widescreen fixes for **World 1's hub** (which now renders properly in widescreen and zoom with hub doors and sprites intact in the side margins) and a much leaner repository download.

### Added
- **RecompLauncher Full Support**: added `recomplauncher.json` (format 1, verified PRG0 ROM dump check `0x4F20B058` / `786,448` bytes, 17 launcher-managed settings, and save/config backup paths) and portable single-entrypoint `kirby-recomp.sh` (`--prepare` with UTF-8 progress + direct Play mode).
- **Automated Linux Release Packaging**: added `make package-linux` and `.github/workflows/release.yml` to build and attach `KirbyAdventureRecomp-<tag>-Linux-x64.tar.xz` automatically on tagged releases (source + prebuilt `NESRecomp`, no ROM or `generated/`).
- **Shared Room-State Helper (`kirby_room_state.h`)**: unified 16-bit room ID and `$055F` sentinel detection shared across widescreen, sprite interpolation, reflections, spatial SFX, WideActors, and the column oracle.
- **Visual Showcase README**: updated `README.md` with badges, 16:9 hero banner, 2×2 visual showcase gallery (Water Reflections, WideActors, Expanded HUD), performance summary, and RecompLauncher setup guide.

### Fixed
- **World 1 Hub Widescreen & Zoom**: fixed room detection via `kirby_is_in_active_room()` so World 1's hub renders properly in widescreen and zoom modes across all subsystems.
- **WideActors Hub Doors & Metasprites**: expanded Bank 28 hub door culling for widescreen lateral margins and patched the `func_DCEC` metasprite emitter for 16-bit widescreen OAM (`patches/patch_generated.py`).
- **RecompLauncher Data Isolation (`nesrecomp`)**: `nesrecomp_exe_dir()` now prioritizes `RECOMPLAUNCHER_DATA` so `config.ini`, `saves/`, `savestates/`, `keybinds.ini`, and logs stay inside `{data}`, and automatically skips the internal GUI launcher when `RECOMPLAUNCHER=1`.

### Changed
- **SDL2 Submodule**: replaced the 79 MB vendored `android/app/jni/SDL2` copy with a Git submodule pinned to `libsdl-org/SDL` (`release-2.30.8`) and added `.gitattributes` for cleaner repository stats.
- **Stricter Compiler Flags**: scoped `-Wno-implicit-function-declaration -Wno-implicit-int` strictly to `generated/` objects in both `Makefile` and `android/app/CMakeLists.txt`.
- **Documentation Sync**: documented both full iNES (`0x4F20B058`) and headerless (`0xD7794AFC`) ROM CRC32s in `README.md` and synced `BENCHMARK_BASELINE.md` with `tests/inputs/vv_gameplay.inp` and current determinism hashes.

---

## [0.1.0] - 2026-12-16 (Experimental / WiP)

First public experimental pre-release of **Kirby's Adventure Recomp**, running *Kirby's Adventure (USA)* natively on Linux x86_64 and Android with zero CPU emulation. Alongside bit-exact stock NES gameplay at over 1,100 FPS, it introduces optional modern enhancements including 16:9/21:9 widescreen, Clean Scrolling, WideActors, Smooth Sprites, planar water reflections, directional stereo SFX, No-Slowdown mode, and Jump Buffer / Coyote Time.

### Added
- **Static 6502 → C11 Recompilation** of *Kirby's Adventure (USA)* (PRG0 — full iNES CRC32 `0x4F20B058`, headerless `0xD7794AFC`) using NESRecomp with MMC3 Mapper 4 `$D805` trampoline support, indirect continuations, and `$C0BE` `absorb_jsr_ret`.
- **Reproducible Generation & Patching Pipeline**: `make recompiler`, `make generate ROM="..."`, and unified idempotent `patches/patch_generated.py` (invoked by `apply_patches.sh`).
- **Widescreen Renderer (16:9 / 21:9 / Fit)** with 100% bit-exact 4:3 simulation determinism, zoom modes (`100%` / `115%` / `125%`), and optional HUD expansion & margin fill.
- **Clean Scrolling**: mitigates horizontal scrolling seam artifacts in both 4:3 and widescreen while preserving bit-exact simulation determinism.
- **WideActors**: expands actor spawning, metasprite 16-bit OAM shadow, Warp Star bounds, and culling windows into widescreen lateral margins.
- **Smooth Sprites**: smooth fade-in/fade-out dissolve interpolation for sprite spawns and edge despawns.
- **Planar Water Reflections**: real-time water reflection compositor using the game's Bank `0x12` collision table and pre-IRQ `PPUMASK` sprite layer.
- **Directional Spatial Stereo SFX**: optional stereo panning for sound effects based on on-screen actor/event X coordinates (`--stereo-sfx`, `--stereo-sfx-width`).
- **No-Slowdown Mode (CPU Overclock)**: post-NMI frozen-time bonus CPU cycles to eliminate original hardware slowdown without altering audio pitch or MMC3 raster splits.
- **Jump Buffer & Coyote Time**: optional platforming assists (`0..15` frames, off by default for 100% stock NES determinism).
- **Android Port**: native SDL2 + JNI bridge, touch overlay controls, and in-game QuickMenu carousel for all enhancements.
- **Headless & PGO Builds**: zero-SDL2 `kirby_recomp_headless` target and 2-stage Profile-Guided Optimization (`make pgo`).

### Performance
- **1,139.1 FPS (SDL)** and **1,376.3 FPS (Headless)** uncapped on Linux x86_64 (**4.81x** over the initial 286.0 FPS baseline) via partitioned per-bank dispatch tables, $O(1)$ MMC3 bank windows, IEEE-754 APU mixer LUTs, selective LTO, and minimal PPU simulation for benchmarks.
