# Kirby's Adventure (USA) — Referência Prática de RAM, SRAM, PPU e Pós-Processamento

> [!WARNING]
> **Documento vivo (apropriado para *append*) — não confie cegamente!**
> Os endereços, IDs e comportamentos abaixo foram levantados por engenharia reversa prática (código recompilado em `generated/` e logs de runtime). Embora validados nos cenários testados, **podem conter lacunas, casos de borda ou imprecisões** em fases, chefes, submodos ou revisões específicas da ROM. Sempre valide na prática (ex.: inspeção de memória/logs ou leitura do código recompilado) antes de assumir qualquer invariante em código crítico — e fique à vontade para corrigir ou acrescentar novas descobertas ao final de cada seção.

---

## 1. RAM de Estado do Kirby e da Sala (`$0000..$07FF`)

| Endereço | Descrição | Valores / Bits observados | Notas |
| :--- | :--- | :--- | :--- |
| `$05E3` | Copy Ability ativa | `0xFF` = Normal; `0x00` Fire, `0x01` Spark, `0x03` Sword, `0x04` Fireball, `0x05` Laser, `0x06` Wheel, `0x09` Ball/Parasol (a confirmar), `0x0D` Freeze, `0x0E` Hi-Jump, `0x0F` Beam, `0x13` Crash, `0x14` Light, `0x17` UFO, `0x18` Star Rod | Verificar demais IDs antes de depender da tabela completa. |
| `$05E1` | Postura / ação do Kirby | `0x0A` = atacando / exalando | Pode variar em habilidades com estados especiais. |
| `$05FB` | Flags globais de estado | Bit 7 (`0x80`) = transição de porta / cutscene / mundo congelado; Bit 6 (`0x40`) = Invincibility Candy ativo | Útil para suprimir efeitos durante transições. |
| `$05F7` | Estado subaquático | `!= 0` quando Kirby está debaixo d'água | — |
| `$05F9` | Timer de invulnerabilidade (i-frames) | `!= 0` faz `func_A0DA_b16` ignorar dano | — |
| `$0596` | HP máximo do Kirby | `0x2F` (47) no Normal / VS. BOSS; `0x17` (23) no Extra Game (8 unidades por barra) | **Armadilha:** não é `0..6`! |
| `$0597` | HP atual do Kirby | `0x00..0x2F` (negativo dispara morte em `$A0B1`) | — |
| `$0599` | Vidas extras | `0x04` Normal, `0x02` Extra Game | — |
| `$059A` | Slot do chefe ativo | `g_ram[0x059A] & 0x7F` = índice do slot (`0..17`); `127` (`0x7F`) quando não há chefe ativo | — |
| `$0576 + s` | Índice de spawn da sala | — | **Armadilha:** **NÃO** é o tipo/classe da entidade! O tipo global fica em SRAM `$6128 + s`. |

---

## 2. Tabela de Entidades em SRAM (`$6000..$7FFF`)

O jogo mantém **18 slots de entidade (`0..17`)** em arrays paralelos com stride `0x12` (18 bytes).

### Convenção de slots
- **Slot `0`:** Câmera
- **Slot `1`:** Kirby
- **Slots `2..8`:** Projéteis e efeitos visuais do jogador
- **Slots `9..17`:** Inimigos, itens, Warp Star, chefes e projéteis inimigos/chefes

### Campos principais por slot `s` (`0..17`)

| Endereço SRAM | Offset em `g_sram[]` | Descrição | Notas |
| :--- | :--- | :--- | :--- |
| `$6074 + s` / `$6086 + s` | `0x0074+s` / `0x0086+s` | Posição X no mundo (16-bit signed, lo / hi) | — |
| `$6098 + s` / `$60AA + s` | `0x0098+s` / `0x00AA+s` | Posição Y no mundo (16-bit signed, lo / hi) | — |
| `$6128 + s` | `0x0128 + s` | **Classe global da entidade** (`0x00..0x6F`) | Bit 7 (`0x80`) setado = slot inativo. |
| `$61CA + s` | `0x01CA + s` | Subtipo / estado auxiliar (`sub0`) | Em chefes (`0x43..0x45`), armazena o **HP** do chefe. |
| `$62C6 + s` | `0x02C6 + s` | Frame de sprite atual | `0xFF` = sem sprite / oculto. |
| `$62FC + s` | `0x02FC + s` | Flags de visibilidade / culling | Bit 7 (`0x80`) setado = culled / oculto. |

### Classes de entidade observadas em gameplay (`$6128 + s`)

> Sempre combine `cls` + `sub0` + `frame` quando necessário — uma mesma classe costuma ser reutilizada para múltiplos efeitos.

| `cls` | Slots típicos | Descrição | Subtipos / Frames observados |
| :--- | :--- | :--- | :--- |
| `0x02` | `2..8` | Efeitos do Kirby | `sub0=0x01, frame=0x0A`: poeira de corrida/pouso; `sub0=0x01, frame=0x56/0x57`: faíscas do Spark; `sub0=0x01, frame=0x06` (com Fireball): rastro de fogo |
| `0x03` | `2..8` | Projéteis do Kirby | `sub0=0x01, frame=0x10..0x13` (com `ab=0x18`): **tiro da Star Rod em modo voo** (Nightmare Orb); `sub0=0x02`: Air Puff (baforada); `sub0=0x03`: chicote do Beam (`frame=0x2D/0x2E`) ou tiros UFO/Laser (`frame=0x20..0x2C`); `sub0=0x05`: chamas do Fire; `sub0=0x0A, frame=0x10..0x13`: estrela cuspida / Star Rod em solo (`frame=0x2F` = bloco de gelo do Freeze); `sub0=0x19`: tiro carregado do UFO |
| `0x05` | `9..17` | Itens / Ability Star | `sub0=0x01`: Ability Star quicando (atenção: alguns spawns podem usar brevemente `0x05/0x01`); `sub0=0x00`: item comum |
| `0x06` | `9..17` | Warp Star / Star Rod | `sub0=0x00..0x02, frame=0x10/0x12`: Warp Star parada / Fountain of Dreams / pós-Nightmare Orb; `sub0=0x02, frame=0x20..0x2F` (`0x24`/`0x2B`): peça da Star Rod / estrela de vitória; `sub0=0x07`: estrelinhas de explosão/decolagem |
| `0x08` | `9..17` | Faíscas de impacto em chefe | `sub0=0x00, frame=0x00..0x03`: partículas/recuo ao acertar chefes (Paint Roller, Dedede, Nightmare Wizard) |
| `0x0D` | `9..17` | Efeitos de chefe / ambiente | `sub0=0x0C, frame=0x04`: rajada de explosões ao derrotar chefe |
| `0x2F` | `9..17` | Inimigo: Starman (Hi-Jump) | Observado na torre do Kracko |
| `0x37` | `9..17` | Inimigo: Cool Spook (Light) | `sub0=0x02`, observado em salas escuras (`0x00EA`, spawn type `0x93`); emana luz própria (e Modo Tocha em salas escuras) |
| `0x3D` | `9..17` | Chefe: Kracko / Kracko Jr. | `slot=14` corpo (`sub0` = HP até `0x3C`); `slot=16, sub0=0x01` olho; `sub0=0x7F` (slots `10,12,13,15`): **raios elétricos (lightning beam)** |
| `0x3F` | `9..17` | Chefe: Nightmare Orb + projéteis | `slot == boss_slot` (`slot=12`, `boss=12`): corpo do **Nightmare Orb** (`sub0` = HP até `0x3C`); `slot != boss_slot` (`11,13,14,15`): projéteis cósmicos (`sub0=0x01` estrelas, `sub0=0x0C..0x02` orbes/vórtices destrutíveis) |
| `0x41` | `9..17` | Inimigo: Blade Knight (Sword) | Observado na sala escura `0x00EA` (não emissivo) |
| `0x42` | `9..17` | Chefe: Meta Knight | `slot=10` corpo (`sub0` = HP até `0x3C`); espada no chão: `cls=0x05, sub0=0x05, frame=0x73` (não emissivo) |
| `0x43` | `9..17` | Chefe: Whispy Woods | `sub0` = HP |
| `0x44` | `9..17` | Chefe: Paint Roller | `sub0` = HP |
| `0x45` | `9..17` | Chefe: Mr. Shine & Mr. Bright | `sub0` = HP; `frame >= 0x20`: Mr. Bright (Sol); `frame < 0x20`: Mr. Shine (Lua) |
| `0x46` | `9..17` | Chefe: Heavy Mole | `slot=9` corpo (`sub0` = HP); `sub0=0x10` brocas/esteiras; `sub0=0x05..0x00..0xFF, frame=0x3C..0x3E` terra/entulho (não emissivo) |
| `0x47` | `9..17` | Chefe: King Dedede | `slot=9` corpo (`sub0` = HP até `0x64` = 100) |
| `0x4E` | `9..17` | Chefe: Nightmare Wizard | `slot=13` (`boss=13`) corpo (`sub0` = HP até `0x3C`) |
| `0x50` | `9..17` | Projétil: Waddle Doo Beam | `sub0=0x01` |
| `0x51` | `9..17` | Projétil: Laser Ball | `sub0=0x01` |
| `0x52` | `9..17` | Projétil: Sparky | `sub0=0x02` |
| `0x54` | `9..17` | Projétil: Hot Head (bola de fogo) | `sub0=0x00` |
| `0x56` | `9..17` | Projétil: Hot Head (chama) | `sub0=0x02` |
| `0x5A` | `9..17` | Projétil: Whispy Woods (maçãs) | Não emissivo |
| `0x5B` | `9..17` | Projétil: Paint Roller (desenhos) | Não emissivo |
| `0x5C` | `9..17` | Projéteis: Mr. Shine & Mr. Bright | `sub0=0x01, frame=0x5D`: Raio Solar; `sub0=0x05, frame=0x5E`: chama no chão; `sub0=0x02, frame=0x55`: bola de fogo (Bright); `sub0=0x02, frame=0x57`: crescente cortante (Shine); `sub0=0x02, frame=0x5F`: estrela cadente; `sub0=0x02, frame<=0x02`: estrelas de impacto |
| `0x5D` | `9..17` | Projéteis: Heavy Mole (mísseis) | `sub0=0x02, frame=0x3F..0x44`: míssil ativo (exaustão quente) |
| `0x60` | `9..17` | Projéteis: Nightmare Wizard (estrelas) | `sub0=0x05, frame=0x1E`: rajada de estrelas; `sub0=0x09, frame=0x1E..0x20`: estrelas explodindo no chão |
| `0x61` | `9..17` | Projétil: Nightmare Wizard (espiral) | `sub0=0x00/0x01, frame=0x4A/0x4B`: onda espiral/vórtice |
| `0x62` | `9..17` | Chefe: Nightmare Wizard (vórtice) | `slot=11, frame=0x4E`: núcleo/investida em vórtice exposto (`sub0` espelha HP do chefe) |
| `0x63` | `9..17` | Efeito: King Dedede | `sub0=0x01, frame=0x01` (impacto/inalação) |
| `0x64` | `9..17` | Projéteis: King Dedede (estrelas) | `sub0=0x09, frame=0x00`: estrelas de impacto do martelo/salto |

---

## 3. Paleta PPU e Detecção de Salas Escuras (*Light*)

- **Separação entre paletas de gameplay (`0..2`) e paleta do HUD (`3`):**
  - No playfield, o jogo usa apenas as **3 primeiras subpaletas de BG (`g_ppu_pal[0..11]`)**.
  - A **subpaleta 3 (`g_ppu_pal[12..15]`, ex.: `0F 37 27 07`) é a paleta do HUD** e permanece acesa mesmo em salas escuras! Portanto, **nunca** inclua `g_ppu_pal[12..15]` ao medir escuridão da cena ou detectar salas escuras.
- **Sala escura aguardando *Light* vs. Fade-out/Blackout (verificado na sala `0x00EA`):**
  - Em **salas escuras**, `g_ppu_pal[0]` é preto (`0x0F`) e as 9 entradas de playfield (`g_ppu_pal[1..11]` sem os espelhos `4, 8`) são quase todas pretas (`0x0F`), podendo manter apenas um contorno roxo escuro (`0x13`, luma ~38) — ex.: `0F 0F 0F 13 | 0F 0F 0F 13 | 0F 0F 0F 0F` — enquanto a paleta de sprite do Kirby (`g_ppu_pal[17..19]`) permanece acesa (`max_chan >= 32`).
  - Em **fade-out / transição**, tanto as 9 entradas de playfield quanto os sprites vão para preto.
- **Estimativa de luminosidade do ambiente:** ponderar o backdrop universal (`g_ppu_pal[0]`) com peso maior (~5/8) sobre a média das subpaletas de playfield `g_ppu_pal[1..11]` (~3/8) separa bem cavernas/noite de fases diurnas sem distorção pela paleta clara do HUD.

---

## 4. Contrato de Pós-Processamento em Widescreen

- **`s_bg_opaque` nas margens 16:9 / 21:9 e `bg_opq_snap`/`bg_col_snap` do `ppu_renderer`:**
  - Em `kirby_widescreen_renderer.c`, a gravação do buffer de opacidade de fundo (`record_ws_bg`) só é ligada quando algum consumidor de `kirby_widescreen_get_bg_pixel()` está ativo (reflexos de água, transparência subaquática, luzes emissivas, etc.).
  - **Armadilha de coordenadas em 16:9/21:9:** os snapshots retornados por `ppu_renderer_get_bg_opaque_snapshot()` e `ppu_renderer_get_bg_color_snapshot()` já são alocados com largura `g_render_width` e **indexados diretamente por `fb_x`** (`0..out_w-1`), **NÃO** por `fb_x - native_x0`! Subtrair `native_x0` desloca a máscara de fundo 85 px para a esquerda em 16:9.
  - **Armadilha de câmera X para entidades em salas com parallax (`$051E` em `1..6`):** as posições de entidades em SRAM (`$6074/$6086`) são sempre relativas à câmera da sala **`$DD/$DE + $01A3`**, nunca ao scroll independente de parallax `$EB/$EC`.
- **Dica estética 8-bit (pixel art NES):**
  - Em efeitos de luz/tint pós-render, restringir a composição a superfícies opacas de terreno (`bg_opq == 1`) e preservar pixels de contorno preto (`#000000`, `max_c < 16`) evita efeito de "holofote no céu" / "airbrush" e mantém a nitidez do pixel art original.

---

## 5. Formato do Save `.srm` (8 KB SRAM) para Fixtures de Teste

Útil para gerar saves determinísticos para testes automatizados ou acesso rápido a modos (ex.: **VS. BOSS / Boss Endurance**) sem depender de saves externos `.sps` (que usam cabeçalhos proprietários de GameShark/emuladores).

- **Localização do Slot 1:**
  - Primário: `0x1915..0x193A` (38 bytes; `$7915` no espaço SRAM)
  - Cópia backup: `0x193B..0x1960` (38 bytes; `$793B`)
  - *(Slots 2 e 3 seguem imediatamente em pares de 38 bytes: `0x1961`/`0x1987` e `0x19AD`/`0x19D3`.)*
- **Checksum (2 primeiros bytes do slot, sobre os 36 bytes de `body`):**
  - `slot[0]` = `sum(body[0..35]) & 0xFF` (`func_BF08_b30` — usa `ADC`, mas o `CPY #$26` do loop limpa o Carry a cada iteração).
  - `slot[1]` = `xor(body[0..35])` (`func_BF15_b30`).
- **Campos de `slot[2..37]` (mapeamento verificado na tabela `$BE44` em bank 30 via `func_BDFE_b30`; cada bloco é gravado em ordem reversa `Y = count-1 .. 0`):**
  - `slot[2]`: **Contagem de conclusão** (`0x00..0x3F`, onde `0x3F` = 63 = **100%**, validado em `func_B65D_b30`).
  - `slot[3..10]`: `$0528`..`$0521` (reverso): `slot[3]` = `$0528` (estado de progresso/modo: `0x08` = Normal Game concluído, `0x09` = Extra Game concluído → libera **VS. BOSS**); `slot[4..10]` = `$0527`..`$0521` (bits de fases concluídas nos Mundos 7..1).
  - `slot[11..18]`: `$0530`..`$0529` (reverso, bits de switches secretos).
  - `slot[19..26]`: `$0538`..`$0531` (reverso, flags de chefes/mundos derrotados, bit 7 = `0x80` em `$0531..$0537`).
  - `slot[27..36]`: `$79FB`, `$0558`, `$0563..$0562`, `$0564`, `$0565`, `$055B..$055A`, `$055C`, `$055D` (**posição/hub/porta ativa do Normal Game** — **NÃO zerar** ao criar fixtures, senão entrar no Normal Game falha! Copie de um `.srm` válido).
  - `slot[37]`: terminador (`0xFF`).
- **Isolamento em testes:** use `RECOMPLAUNCHER_DATA=/tmp/<dir>` (com o caminho da ROM como primeiro argumento) para testar saves temporários sem tocar em `saves/kirbys_adventure_usa.srm`.

---

## 6. Modos de Scroll (`$051E`), IRQs MMC3 (`$0180`/`$0181`) e Parallax Multi-Faixa

### Seleção de scroll na NMI (`$C3A4` em bank 31)
| `$051E` (`bg_mode`) | Scroll X (`$2005` #1) | Scroll Y (`$2005` #2) | Bits NT em `$2000` | Uso típico |
| :--- | :--- | :--- | :--- | :--- |
| `0x00` | `$DD + $01A3` | `$E0 + $01A4` | `($E1 & 1) << 1 \| ($DE & 1)` | Fases normais e hubs |
| `0x01..0x06` | `$EB + $01A3` | `$EA + $01A4` | `0` (`$35 & $FC`) | Modos verticais / especiais / parallax (sobrescrito por `$CB0B`/`$CB39` quando `$0180` é `2`, `3` ou `5`) |
| `0x07` | — | — | `0` (`$35 & $FC`) | Tela de Pause |

### Modos de IRQ MMC3 (`$0180`, setup em `$CACE` via tabela `$CAE2`/`$CAE9`, vetor RAM em `$0029`)
| `$0180` | Setup (bank 31) | Handler(s) | Salas / Telas (tabela Bank 9 `$A37A`) | Comportamento |
| :--- | :--- | :--- | :--- | :--- |
| `0x00` | `$CAF0` | Desabilitado (`$E000`) | Telas sem split (título sem popup, intro, história, subgames) | Sem IRQ |
| `0x01` | `$CB1A` | `$F940` (scanline `0xAF` = 175) | Fases e hubs normais | Split único de HUD (`$2006 = $0AC0`, troca bancos CHR) |
| `0x02` | `$CB34` | `$FB86` (até 4×) → `$F940` | **Nightmare Orb** (`room $000F`, 1 tela de largura) | Parallax multi-faixa somando velocidade (`$52,X += X`), voo descendente; Lua cheia centralizada em `cols 12..19`, `wy 80..143` |
| `0x03` | `$CB34` | `$FB86` (até 4×) → `$F940` | **Créditos Finais** (`room $0011`, 1 tela de largura) | Mesmo mecanismo `$FB86` do Nightmare Orb em direção oposta (`$52,X -= X`) |
| `0x04` | `$CAF7` | `$FB43` (scanline `0x9F`) | Pause (cartão de habilidade) | Split do painel inferior de pausa |
| `0x05` | `$CB0B` | `$F940` (scanline `0xAF`) | **Nightmare Wizard / Lua** (`room $0010`, 1 tela de largura) | Scroll horizontal contínuo rápido (`$60 += 7` por frame → `$2005 = $60, $EA`) |
| `0x06` | `$CB4C` | `$FBBF` | File Select (popup sobre título) | Split de janela do File Select |

### Detalhes críticos de hardware PPU no parallax `$FB86` (`$0180 == 2` / `3`)
- **Variáveis de zero-page:**
  - `$51..$59`: acumuladores de posição X das 9 faixas de parallax (atualizados a cada frame dentro de `$F940` em `$FA09..$FB20`).
  - `$5B..$5F`: deltas de scanline carregados em `$C000/$C001` para os próximos splits do frame (até 4 splits de parallax + 1 split final para o HUD em `$AD` = 173).
  - `$60..$64`: valores de scroll X aplicados em cada faixa (`$60` na NMI em `$CB39`, `$61..$64` nos IRQs `$FB86`).
  - `$FB2F..$FB38` (lo) / `$FB39..$FB42` (hi): tabela de 10 fronteiras `world_y` das faixas (`206, 255, 303, 350, 429, 526, 637, 764, 896, 962`).
- **Armadilha de escrita dupla em `$2005` sem `$2006`:**
  - `$FB86` executa `LDA $60,X; STA $2005; STA $2005` (sem tocar em `$2006`). A 2ª escrita serve apenas para zerar o latch `w` do PPU.
  - No NES real, escritas mid-frame em `$2005` atualizam apenas o scroll **horizontal** (copiado no dot 257) e **nunca** recarregam o scroll vertical `v` (que só recarrega mid-frame com um par completo em `$2006`). Renderizadores que monitoram `g_ppuscroll_y` sem filtrar por `v_write_epoch` (`$2006`) "derretem" o fundo verticalmente — e quando `$60,X >= 240`, chegam a ler a Attribute Table como tiles.

---

## 7. Créditos Finais (Demo dos Chefes) e Máquina de Estados do Meta Knight (`bank21`)

### Loop de Demo dos Créditos Finais (`func_E54D` / `func_E5B1` em bank 31, `func_81F7_b12` / `func_8283_b12` em bank 12)
- O loop principal em `$E54D..$E55B` incrementa **`$6601`** (SRAM, índice `1..6` percorrendo os showcases dos chefes: Whispy Woods, Paint Roller, Mr. Shine & Mr. Bright, Kracko, Heavy Mole, Meta Knight, King Dedede), chama `func_E5B1` para cada cena e encerra chamando `func_82EE_b12` (`$E55D`).
- `func_81F7_b12` (`$8214..$8282` em bank 12) configura o modo demo gravado:
  - **`$07F4 = 1`**: flag global de demo/créditos (impede input real do jogador e habilita reprodução gravada).
  - **`$058A = 1`**, **`$05EA = 0xEE`**: estado de cena/HUD de demo.
  - **`$E8/$E9`**: ponteiro 16-bit para o stream de botões gravados da cena atual.
  - **`$6602`** (SRAM): contador de duração da cena atual.
  - **`$E6/$E7`**: botões injetados por `func_8283_b12` a cada frame até **`$056A != 0`** (testado em `$E5FF` para encerrar a cena e avançar `$6601`).
- **Entrypoints críticos no recompilador (`game.toml`):**
  - `bank16`: `0xA049`, `0xA72A`, `0xA874`, `0xA921`, `0xA92F`, `0xA99E` (rotinas de texto/créditos e controle de cena; sem elas a tela de Whispy Woods trava com sprites corrompidos).
  - `bank17`: `0x8D21`, `0x8DDC` (chamadas diretamente pela IA do Meta Knight em `bank21`).

### Meta Knight (`bank21`, 8KB PRG bank `0x2B` mapeado em `$A000–$BFFF`) e Armadilha de `JMP ($6038)` + `PLA`
- A máquina de estados do Meta Knight (`$A3CC..$A4E8`) empilha 2 bytes temporários na pilha 6502 (`PHA; PHA`) antes de despachar via **`$A410: JMP ($6038)`** usando a tabela dividida **`$A508` (lo) / `$A50B` (hi)**:
  - `Y = 0`: `$A413` (descoberto estaticamente via `$A3BE: BEQ $A413` / `$A360: JMP $A413`)
  - `Y = 1`: **`$A466`** (**alcançado apenas via `$A410: JMP ($6038)`**)
  - `Y = 2`: `$A422` (descoberto estaticamente via `$A3C0: JMP $A422` / `$A366: JMP $A422`)
- **Por que `$A466` causava fechamento do jogo se caísse no interpretador de fallback (`interp_run`):**
  - `$A466` executa `LDA #$10; JSR $C8DD; STA $11; LDX $6E; PLA ($A46F); STA $10; PLA ($A472); STA $61DC,X; ...` e, em `$A49B`, `PLA; PLA; JMP $ADC9` (descartando o endereço de retorno do `JSR` chamador para retornar direto ao dispatcher de entidades `$CCFC` via `$CCA7`).
  - No interpretador de fallback do `nesrecomp`, a guarda `stop_on_stack_lift` (`g_cpu.S > S_floor`) interpreta o primeiro `PLA` em `$A46F` como retorno prematuro ao código nativo (`NES_INTERP_EXIT_STACK_ESCAPE`), abortando `$A466` no meio com `S` desalinhado (`delta = -3`) e disparando unwind em cascata (`[JSRMismatch]` → `game_run_main` / `save-state guest resume returned unexpectedly`).
- **Todas as 5 tabelas `JMP ($6038)` em `bank21` (`0x2B`)** cujos alvos foram semeados em `game.toml`:
  - `$A410` (`$A508/$A50B`): `$A466`
  - `$A57D` (`$A580/$A583`): `$A586`, `$A5CC`, `$A64A`
  - `$A7F5` (`$A7F8/$A7FA`): `$A7FC`, `$A852`
  - `$A8D4` (`$A8D7/$A8D9`): `$A8DB`, `$A8FF`
  - `$B2A0` (`$B396/$B39B`): `$B2A3`, `$B2D6`, `$B309`, `$B326`, `$B34E`

---

## 8. Notas / Acréscimos Futuros (*Append*)

- *(Adicionar aqui novos chefes, habilidades, endereços de áudio/câmera/colisão ou correções encontradas em futuras sessões.)*
