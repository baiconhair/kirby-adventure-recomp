# Changelog

All notable changes to this project will be documented in this file.

## [0.1.0] - 2026-12-16 (Experimental / WiP)

### Added
- **Static 6502 → C11 Recompilation** of *Kirby's Adventure (USA)* (PRG0, CRC32 `0xD7794AFC`) using NESRecomp with MMC3 Mapper 4 `$D805` trampoline support, indirect continuations, and `$C0BE` `absorb_jsr_ret`.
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
