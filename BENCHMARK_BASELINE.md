# Baseline de Performance & Determinismo — Kirby's Adventure Recomp

Data: 24 de Outubro de 2026  
Ambiente: Linux x86_64  
Script de Carga: `tests/inputs/vv_gameplay.inp` (1.023 comandos de entrada)  
Modo de Medição: `--benchmark 1000 --input tests/inputs/vv_gameplay.inp` (Warmup: 300 frames, Medição: 1.000 frames)

---

## 1. Métricas de Performance

| Etapa | FPS Médio | Tempo por Frame | Ganho Relativo vs Baseline | Commits Git |
| :--- | :---: | :---: | :---: | :--- |
| **Baseline (Etapa 1)** | **286.0 FPS** | **3.496 ms** | *Baseline inicial* | `b9e059e` |
| **Pós Etapa 2 (Sub 2.1, 2.2, 2.3)** | **360.1 FPS** | **2.777 ms** | **+25.9%** | `828ea97`, `8df567e`, `c5baead`, `15be8b9` |
| **Pós Etapa 3 (Sub 3.1, 3.2, 3.3)** | **720.3 FPS** | **1.388 ms** | **+151.9%** | `72e0ed6`, `289b3e6`, `2f865cd` |
| **Pós Etapa 4 (Sub 4.1, 4.2, 4.3, 4.4)** | **1213.1 FPS** (Headless) | **0.824 ms** | **+324.2% (4.24x)** | `8e4f7ac`, `86e751d`, `f79886d`, `4fbc9fc` |
| **Pós Etapa 5 (Sub 5.1, 5.2, 5.3)** | **1376.3 FPS** (Headless) / **1139.1 FPS** (SDL) | **0.727 ms** / **0.878 ms** | **+381.2% (4.81x)** | `0472b49`, `9d5b168`, `0d57e35` |

### Detalhes das Otimizações Aplicadas (Etapas 1 a 5)
- **Etapa 1 (`b9e059e`):** Correção da poluição de `s_open_bus` em `kirby_wide_actors.c` (acesso direto a `g_ram`/`g_sram`), remoção do I/O incondicional de `"C:/temp/ppu_trace.csv"` e *early return* em `mod_audio.c`.
- **Sub-etapa 2.1 (`828ea97`):** Fast-path `static inline` em `nes_runtime.h` para `nes_read16zp`, `nes_read` e `nes_write` em RAM interna (`addr < 0x2000`), e macros `FLAG_NZ` branchless em `kirby_full_decls.h`.
- **Sub-etapa 2.2 (`8df567e`):** Eliminação de 32 KB de `memcpy` por troca de banco PRG via janelas de ponteiros $O(1)$ (`s_mmc3_prg_win[4]`) e atualização seletiva/dirty-check de CHR (`s_mmc3_chr_epoch`).
- **Sub-etapa 2.3 (`c5baead`, `15be8b9`):** Cache do tipo do mapper (`s_cached_mapper_type`), remoção de `mapper_clock_cpu` para Mapper != 40, proteção de hook fraco `game_on_cpu_boundary` e unificação de ciclos de stall na APU.
- **Sub-etapa 3.1 (`72e0ed6` / `7f58915`):** LUTs IEEE-754 pré-computadas para o mixer APU (`s_pulse_lut`, `s_tnd_lut`), eliminando ~120.000 divisões float/frame; cache de `sweep_mute`; avanço do Frame Sequencer por marcos em $O(1)$.
- **Sub-etapa 3.2 (`289b3e6` / `6b0cb65`):** Bypass do filtro IIR e mixagem PCM quando saída de áudio inativa (headless, turbo, rollback replay), mantendo relógios de timers e Frame Sequencer 100% bit-exactos.
- **Sub-etapa 3.3 (`2f865cd` / `d7eee46`):** Modo opcional `--fast-apu` / `FastApu=1` com sample-rate batching (~40.58 ciclos CPU por amostra de saída).
- **Sub-etapa 4.1 (`8e4f7ac` / `4361614`):** Detecção $O(1)$ de troca de CHR no MMC3 Scanline IRQ via época (`mapper_get_chr_epoch()`) eliminando 16 KB de memcpy/memcmp por IRQ e snapshot lazy copy-on-write de `s_chr_pre_irq`.
- **Sub-etapa 4.2 (`86e751d` / `8c729aa`):** Renderização strided direta de `render_frame_native` na janela centralizada do widescreen, eliminando buffer temporário `s_native_scratch` (245 KB) e 240 `memcpy`s/frame.
- **Sub-etapa 4.3 (`f79886d` / `b23f3b6`):** Eliminação das divisões `wy / 192` e `wy % 192` por contadores incrementais no loop de colunas widescreen; substituição de 384 KB de `memset`s/frame por *epoch tagging* (`s_ws_epoch`); LUT de borda IEEE-754 para `smoothstep(d / 24.0f)`.
- **Sub-etapa 4.4 (`4fbc9fc`):** Simulação PPU mínima (`ppu_simulate_frame_minimal`) para `--benchmark`, rollback replay e frames intermediários de `--smoke` sem capturas/dumps.
- **Sub-etapa 5.1 (`0472b49`):** Tabela de despacho particionada por banco (`dispatch_bank_00` .. `dispatch_bank_31`) indexada pelo vetor $O(1)$ `s_bank_dispatchers[32]`, substituindo o `switch` monolítico de 14.167 cases (redução de >1,1 MB em código-fonte de dispatch e eliminação de overflow de I-Cache).
- **Sub-etapa 5.2 (`9d5b168`):** Suporte de compilação com LTO seletivo (`-flto=auto` nos objetos runner e game sem blowup nos 102 arquivos de banco), target automatizado `make pgo` em 2 fases, e target `make headless` gerando binário autônomo sem dependência em tempo de execução de `libSDL2`.
- **Sub-etapa 5.3 (`0d57e35`):** Implementação das flags opcionais de codegen no recompilador: `--opt-coalesce-cycles` (fusão de ciclos em blocos básicos) e `--opt-dead-flags` (omissão de `FLAG_NZ` quando sobrescrito incondicionalmente no mesmo bloco básico).

---

## 2. Invariantes de Determinismo Verificados (5.950 Frames)

Verificado via `./test_determinism.sh` (5.950 frames sem desync):

- **4:3 Baseline:**
  - Framebuffer Hash (Frame 5600): `09e481be`
  - Final Frame State CRC: `F5269A40`
  - Cumulative State CRC: `182C58D8`
- **16:9 Widescreen:**
  - Framebuffer Hash (Frame 5600): `ea5b17e4`
  - Final Frame State CRC: `F5269A40` (100% bit-exato com 4:3)
  - Cumulative State CRC: `182C58D8` (100% bit-exato com 4:3)
- **Column Equivalence Oracle:**
  - Total Tiles Testados: 3.530.816
  - Equivalência de Tiles: **99.8999%** (3.527.281 / 3.530.816)
  - Equivalência de Paleta: **99.8602%** (3.525.880 / 3.530.816)
- **WideActors Simulation:**
  - Framebuffer Hash (Frame 5600): `de9b4f28`
  - Final Frame State CRC: `1820DEE7`
  - Cumulative State CRC: `8D6E90D6`
