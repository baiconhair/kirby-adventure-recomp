# Recompilation Progress Log

- Cloned the NESRecomp static recompiler framework repository.
- Built the native C11 static recompiler binary (NESRecomp).
- Inspected Kirby's Adventure (USA) ROM header and confirmed MMC3 Mapper 4 with 512KB PRG, 256KB CHR, and SRAM battery.
- Executed NESRecomp to generate game.toml proposal and statically recompile 6502 code to C sources.
- Authored extras.c implementing game_extras.h lifecycle hooks, CRC32 verification, and RESET/NMI dispatch.
- Created multi-threaded Makefile for building the runner and 100 split bank units into kirby_recomp.
- Compiling all split bank translation units and runner sources into native binary.
- Successfully compiled all 100 bank objects and linked the native PC executable (kirby_recomp).
- Configured game.toml with Kirby MMC3 $D805 trampoline, mapper bank switches, indirect continuations, and function seeds.
- Regenerated 104 split bank translation units with correct MMC3 trampoline dispatch and zero BRK false positives.
- Successfully recompiled and linked kirby_recomp with complete MMC3 trampoline and seed support.
- Verified headless smoke test (600 frames) and benchmark (1200 frames @ 556 FPS) with 0 dispatch misses.
- Created run_kirby.sh executable convenience script with control documentation and default ROM handling.
- Configured .gitignore to exclude binaries, build objects, ROM images, and runtime saves.
- Initialized git repository with anonymous author registration and committed project codebase.
- Identified runtime fault at $3DAD as JSR $C0BE inline data bytes wrongly decoded as instructions.
- Implemented absorb_jsr_ret support for MMC3 mapper 4 in NESRecomp and added 0xC0BE to game.toml.
- Rebuilt NESRecomp, regenerated C sources, and recompiled kirby_recomp native executable.
- Verified headless smoke test across 5000 frames and benchmark at 621 FPS with 0 dispatch misses and no runtime faults.
- Audited runtime fault fixes, validated full clean rebuild, and confirmed 10,000-frame headless execution with zero dispatch misses and no faults.
- Committed runtime fault fixes and updated submodule to git repository.
- Implemented No-Slowdown post-NMI CPU overclock in runner runtime, config persistence, launcher, and extras hooks.
- Confirmed byte-identical frame hashes across 600-frame smoke test with No-Slowdown mode disabled.
- Verified lag-frame elimination under 4000-frame smoke test, reducing isolated gameplay lag frames from 12 to 0.
- Validated audio sample rate stability at 735.3 samples/frame and 10,000-frame execution stability with zero dispatch misses.
- Benchmarked 100% overclock mode achieving 460.6 FPS with zero dispatch misses and exported submodule patch.
- Enhanced launcher settings with headless CLI option parameters and robust dialog exit code handling.
- Corrected total frames accounting and trailing lag streak frame index tracking in telemetry.
- Re-exported synchronized submodule patch and completed full verification suite across smoke, audio, and benchmark tests.
- Committed No-Slowdown mode and submodule updates to git repository.
- Identified runtime fault at frame 2580 as unhandled indirect jump continuation at $98B2 in PRG bank 17 returning to $98D9.
- Configured indirect_continuation for $98B2 in bank 17 and added bank 17 jump table function seeds to game.toml.
- Regenerated translation units with NESRecomp, recompiled kirby_recomp, and confirmed 10,000-frame smoke test with zero dispatch misses and zero runtime faults.
- Identified audio crackling as DRC servo overshoot from mismatched preroll and target buffering along with APU cycle freezing during NMI overclocking.
- Adjusted DRC bridge target and preroll buffering, disabled time-stretch loop concealment, and deferred overclock cycle budgeting until after NMI execution.


