# Kirby's Adventure - Códigos-Fonte Customizados

Esta pasta contém apenas os arquivos de código-fonte customizados e desenvolvidos manualmente para o projeto (isolados dos arquivos gerados pelo descompilador em `generated/` e dos binários compilados).

## Estrutura dos Arquivos

### Núcleo Widescreen, Wide Actors e Hooks do Jogo
- **`extras.c`**: Implementação dos hooks do runner NESRecomp (`game_extras.h`), integração com o renderizador widescreen e wide actors, tratamento de argumentos CLI (`--widescreen`, `--wide-actors`, `--no-slowdown`, etc.), sincronização de NMI e clipping do HUD.
- **`kirby_wide_actors.c` / `kirby_wide_actors.h`**: Sistema de Wide Actors (expansão do culling de inimigos/atores para as margens 16:9, buffer de OAM estendido de 16-bits para metasprites nas bordas, e streaming de spawn fora do viewport 4:3).
- **`kirby_widescreen_renderer.c` / `kirby_widescreen_renderer.h`**: Renderizador 16:9 (426x240) com preenchimento de bordas laterais, snap CHR pré-IRQ, suporte a rolagem 2D/vertical e renderização do buffer estendido de sprites nas margens.
- **`kirby_column_oracle.c` / `kirby_column_oracle.h`**: Decodificador virtual de colunas de cenário além do viewport padrão de 256px do NES (suporta rolagem 2D).
- **`kirby_sprite_interpolator.c` / `kirby_sprite_interpolator.h`**: Interpolação suave e gating perimetral para os sprites ao transitarem pelas bordas 16:9.

### Patches do Framework Base e Código Recompilado
- **`patches/nesrecomp-local.patch`**: Alterações aplicadas no submódulo `nesrecomp` (suporte a `WideActors` no `config.ini`/`NesConfig`, suporte a TAS determinístico, cycle penalties de crossing de página 6502 e temporização PPU, além do rastreamento de escrita OAM de 16 bits para páginas `$0200` e `$0300`).
- **`patches/generated-wide-actors.patch`**: Modificações pontuais nas rotinas recompiladas do banco 31 (`kirby_full_bank31_part01.c` e `part08.c`) para culling e retenção local no laço de metasprites em ambos os buffers ping-pong (`$0200` e `$0300`), populando `g_ws_shadow_x16` e `g_ws_shadow_0300_x16`.

### Utilitários e Testes
- **`scratch/`**: Scripts C de teste e exploração de memória/tabelas de água e reflexos.
