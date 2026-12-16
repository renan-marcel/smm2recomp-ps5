# Filtro CRT (fase 2) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [x]`) syntax for tracking.

> **Branch:** `ps5/scale-crt-hdr`. A fase 2 cobre o CRT. A fase 3 cobre o HDR.

**Goal:** ligar o combo `crt` de Gráficos aos perfis Lottes consumer TV, Hyllian Fast, zfast CRT e Scanlines, com ajustes por perfil, aplicados uma vez por imagem apresentada.

**Architecture:** um módulo puro (`runtime/nvn/crt_params.{h,c}`) com os perfis, faixas e empacotamento dos push constants; o menu ganha três generalizações (visibilidade condicionada a uma opção, slider com casas decimais e unidade, ação ligada a um bind); um passe de fragmento `crt_*.frag` em `exec.c`, depois da escala, e no `vk_present_copy` com Geração de quadros.

**Tech Stack:** C11, C++17 (menu), GLSL 450 compilado por shaderc no título, Vulkan (RADV no PS5).

**Spec:** `docs/superpowers/specs/2026-12-16-ps5-scale-crt-hdr-design.md`, seção 2.

## Global Constraints

- Shaders dos três perfis de TV de libretro/slang-shaders no commit `3f4b8a3570d77de3f954effe053f62e855350885` (clone em `~/ext/slang-shaders` no WSL); `NOTICE` com autoria, licença (Lottes domínio público, Hyllian MIT, zfast GPLv2+) e alterações ao lado das fontes. Scanlines usa um shader original.
- Com `crt = off`, a apresentação é exatamente a de hoje.
- Nada alocado, compilado ou esperado por quadro; o histórico da Geração de quadros nunca recebe o CRT.
- Console só com autorização do dono.

## Decisões

**Perfis e faixas.** Os três perfis de TV usam as faixas dos `#pragma parameter` e Scanlines mostra a intensidade em porcentagem. O inteiro do menu é o valor vezes 10^dec.

| Perfil | Parâmetro | Padrão | Faixa | Passo | dec |
|---|---|---|---|---|---|
| Lottes | hardScan | −8 | −20..0 | 1 | 0 |
| Lottes | hardPix | −3 | −20..0 | 1 | 0 |
| Lottes | warpX | 0,031 | 0..0,125 | 0,01 | 3 |
| Lottes | warpY | 0,041 | 0..0,125 | 0,01 | 3 |
| Lottes | maskDark | 0,5 | 0..2 | 0,1 | 1 |
| Lottes | maskLight | 1,5 | 0..2 | 0,1 | 1 |
| Lottes | brightBoost | 1,0 | 0..2 | 0,05 | 2 |
| Lottes | bloomAmount | 0,15 | 0..1 | 0,05 | 2 |
| Hyllian | SCANLINES | 0,72 | 0..1 | 0,02 | 2 |
| Hyllian | MASK_INTENSITY | 0,50 | 0..1 | 0,1 | 1 |
| Hyllian | BRIGHTBOOST | 1,50 | 0..2 | 0,1 | 1 |
| Hyllian | SHARPER | 0 | toggle | — | 0 |
| zfast | BLURSCALEX | 0,30 | 0..1 | 0,05 | 2 |
| zfast | LOWLUMSCAN | 6 | 0..10 | 0,5 | 1 |
| zfast | HILUMSCAN | 8 | 0..50 | 1 | 0 |
| zfast | BRIGHTBOOST | 1,25 | 0,5..1,5 | 0,05 | 2 |
| zfast | MASK_DARK | 0,25 | 0..1 | 0,05 | 2 |
| zfast | MASK_FADE | 0,80 | 0..1 | 0,05 | 2 |
| Scanlines | intensity | 35% | 0..100% | 5 p.p. | 2 |

Fixos no Lottes: `shadowMask = 1`, `scaleInLinearGamma = 1`, `hardBloomPix = −1.5`, `hardBloomScan = −2.0`, `shape = 2.0`; fora do tubo, preto. Hyllian: `InputGamma 2.4`, `OutputGamma 2.2`. zfast: `FINEMASK`.

**Configurações:** `crt = off|lottes_consumer_tv|hyllian_fast|zfast_crt|scanlines`; `crt_<perfil>_<param> = %g` (ex.: `crt_lottes_hardScan = -8`), floats; não finito → padrão; fora da faixa → limitado. Binds 32 (`crt`), 33–40 Lottes, 41–44 Hyllian, 45–50 zfast, 51 `crt_restore` (set 1: o perfil ativo volta aos padrões) e 52 `crt_scanlines_intensity`. O menu só grava o campo editado, então os padrões exatos sobrevivem.

**Menu:** opções do combo: Lottes consumer TV, Hyllian Fast, zfast CRT, Scanlines, Desligado (sai "Lottes aperture grille"; Desligado por último, na ordem adotada pelo plano). Generalizações em `gen_ps5_menu_data.py` / `MenuModel.hpp` / `ps5_menu.mm`:
- `"showIf": {"field": "crt", "options": [...]}` → `Field::show_field`, `show_mask`; `visible()` consulta;
- slider `"decimals"`, `"unit"` (padrão 0 e "%", o desenho de hoje) → texto do valor por `slider_text()` no card e no editor;
- ação com `bind`: ativar grava 1 e chama `sync()` ("Restaurar este perfil", visível com qualquer perfil ligado);
- teste C++ cruza os sliders gerados com a tabela de `crt_params.c`.

**Passe na GPU:** um `crt_<perfil>.frag` por perfil, geometria comum: retângulo do jogo `R` em pixels do destino, grade da origem `S = (sw, sh)`, modo `SRC` (textura em `sw×sh`: o próprio CRT reconstrói, `texelFetch`) ou `PRE` (textura já ampliada, do tamanho do destino: sem reconstrução horizontal, linhas nos centros das linhas da origem). A máscara dos perfis de TV usa `gl_FragCoord` (grade de saída), sem contador de quadros. Scanlines escurece o intervalo entre linhas na grade de origem, sem máscara de cor nem curvatura. Em SRC usa a amostragem bilinear e em PRE reaproveita a imagem ampliada. A intensidade diminui quando a escala vertical se aproxima de 1:1, onde o efeito fica neutro. `post_layout` cresce para 128 bytes; `post_pass_n(..., const float *pc, uint32_t bytes, ...)`; slot `CRT_OUT = 24`, `N_POST = 25`.
- Sem Geração de quadros: `vk_present_draw` (novo argumento `bool final`), depois de `post_process` (que passa a informar o tamanho da sua saída: `SRC` se for `sw×sh`, senão `PRE`), em `CRT_OUT` do tamanho da janela. O shader recebe o viewport, o recorte e a orientação originais. A cópia final mantém o viewport e o filtro de cor com a máscara alinhada à grade física de saída.
- Com Geração de quadros: `vk_present_draw(final = false)` guarda `R` e `S`; `vk_present_copy` suspende a renderização, roda o CRT `PRE` sobre a imagem já posicionada em `CRT_OUT`, retoma e copia. Com o CRT ativo, o gerador integrado desenha o quadro intermediário em `FG_OUT`, o mesmo slot usado pelos geradores externos.
- Tempo de GPU: o mecanismo de `SMM2_SCALE_PROF` generalizado para dois pares de timestamps por slot (escala, CRT).

## Tarefas e passos de teste

### 1. Configurações e binds 32–52

- [x] No WSL, a partir de `recomp/`, compile e rode os testes abaixo.
  ```sh
  clang -std=c11 -Wall -Wextra -Iruntime tools/test_crt_params.c runtime/nvn/crt_params.c -lm -o /tmp/test_crt_params
  /tmp/test_crt_params
  clang -std=gnu11 -Iruntime tools/test_settings_bind.c runtime/settings.c runtime/nvn/framegen_by.c \
    runtime/nvn/crt_params.c -lm -o /tmp/test_settings_bind
  /tmp/test_settings_bind
  ```
- [x] Confira o perfil desligado em INIs antigos e desconhecidos, os limites das três tabelas,
  a recuperação de valores inválidos, o round trip com decimais e a restauração do perfil ativo.
  O teste de empacotamento confere geometria e ordem dos ajustes no shader.

### 2. Menu

- [x] Em `recomp/`, rode `python -I tools/test_gen_ps5_menu_data.py`. A ordem de binds deve
  preservar `crt_restore = 51` e acrescentar `crt_scanlines_intensity = 52`. A geração deve rejeitar uma opção inexistente em `showIf`.
- [x] Rode a suíte do menu. Ligue `runtime/nvn/crt_params.c` aos testes C e C++ do runner.
  Use a tabela gerada para conferir a faixa, passo, padrão, casas decimais e visibilidade
  de cada ajuste. O teste deve ativar a ação de restauração, observar uma escrita no bind
  51 e conferir o valor atualizado sem fechar o menu. Confira o separador decimal em
  pt-BR e en-US e os sliders percentuais existentes.

### 3. Shaders e licenças

- [x] Confirme a revisão `3f4b8a3570d77de3f954effe053f62e855350885` e compare os
  parâmetros e as licenças com o `NOTICE` que acompanha as fontes.
- [x] Em `recomp/`, rode `bash tools/test_crt_glsl.sh` no WSL. As quatro fontes
  incorporadas no runtime devem compilar e passar no `spirv-val` para Vulkan 1.3.

### 4. GPU do PC

- [x] Rode `bash tools/test_crt_gpu.sh` no Git Bash, a partir de `recomp/`. Registre
  o dispositivo Vulkan usado.
- [x] Confira saída finita em 0..1 em um attachment float, alfa opaco, cor uniforme
  equivalente em SRC e PRE, período de `oh/sh`, fase com recorte e inversão,
  cantos pretos na curvatura Lottes, diferença do SHARPER e repetibilidade. Para Scanlines,
  confira linhas alternadas em 2× e saída neutra em 1:1 e com intensidade zero.

### 5. Integração e build

- [x] Compile os objetos com `make TARGET=ps5-x86_64 GAME=smm2 GUEST_ORIGIN=0x1000000000 DEPS=work/ps5/sdl ps5-runtime-objects`,
  no ambiente do SDK PS5 usado na fase 1. No template local, acrescente `rt/nvn/crt_params.o`
  à lista explícita do título e rode o build dele. Confira o link, o EBOOT e o limite de imagem
  de `0xF000000`.
- [ ] Revise os caminhos de apresentação. Sem Geração de quadros, testar o Filtro de Escala desligado e ligado.
  Com Geração de quadros, examinar os quadros reais e os gerados pelo método integrado e por
  um gerador externo disponível. Conferir barras, recorte, filtro de cor, HUD e menu, além
  de os quadros de referência da Geração de quadros serem gravados antes do CRT.
- [ ] Com autorização para uso do console, instalar o título e trocar os quatro perfis e seus
  parâmetros ao vivo. Restaurar um perfil e reiniciar para confirmar a gravação do estado.
  Medir com `SMM2_SCALE_PROF=1`, comparando CRT desligado e os quatro perfis em SRC e PRE.
  Conferir o log `[crt]` nas transições e registrar resolução interna e de saída, gerador,
  FPS e p50/p95/p99. Usar uma captura com e sem menu para verificar a ordem das camadas.

### 6. Registro

- [x] Registrar os resultados dos testes, o build cruzado e os testes do console efetivamente
  executados. Manter explícita a pendência dos testes que exigem autorização.

## Validação do pacote inicial da fase 2

- **Configurações.** `test_crt_params` e `test_settings_bind` passaram no WSL. Os testes
  cobrem INI antigo, valores inválidos, os limites e padrões, a ordem dos parâmetros no
  shader e a restauração que afeta somente o perfil ativo.
- **Menu.** Gerador, variantes com e sem figuras, cursor (125 verificações), atalho do
  controle e mods passaram. Foram conferidos os 18 ajustes, os decimais pt-BR/en-US,
  o limite de curvatura entre passos e o texto de restauração. O menu mantém Desligado
  como a última opção do combo CRT.
- **Shaders e GPU do PC.** As três fontes passaram no `glslangValidator` e no
  `spirv-val` para Vulkan 1.3. A NVIDIA GeForce RTX 3060 Laptop executou as três em
  SRC, PRE e PRE com a imagem já posicionada. O teste conferiu saída finita em
  RGBA32F, alfa opaco, barras, período de seis pixels, fase com recorte e inversão,
  cantos do Lottes, efeito do SHARPER e repetibilidade. O teste de regressão do
  Filtro de Escala passou na mesma GPU, com erro máximo de 0,64 nível de 8 bits.
- **Build cruzado.** O template local `~/SMM2-Template-smm2` inclui
  `rt/nvn/crt_params.o` e gerou `dist/PPSA99015/eboot.bin` com 238.486.285 bytes.
  O último segmento carregável termina em `0xE7D7870`, abaixo de `0xF000000`.
  O ELF contém os três shaders e os rótulos de medição SRC/PRE. O pacote contém
  as atribuições do CRT e a licença GPLv3.
- **Console.** O EBOOT foi instalado em `PPSA99015` em 2026-12-16. A leitura
  por FTP conferiu o ELF de 231.930.408 bytes até a cauda de seções que o servidor
  altera. As duas licenças do pacote foram conferidas após o envio. A cópia anterior
  ficou em `eboot.bin.before-crt-20261216-175708`. O teste de apresentação com e sem
  Geração de quadros, a comparação visual com CRT desligado e as medições de GPU
  seguem pendentes.

## Validação de Scanlines

- Configurações e menu passaram com intensidade padrão de 35%, gravação e restauração
  pelo bind 52. O teste visual do menu conferiu a intensidade como porcentagem nas
  duas variantes do binário. O cursor passou nas 125 verificações.
- Os quatro shaders passaram no `glslangValidator` e no `spirv-val`. Na RTX 3060 Laptop,
  o passe de Scanlines passou nos modos SRC, PRE e PRE com a imagem já posicionada.
  O teste verificou linhas alternadas em 2×, a fase após recorte e inversão vertical
  e saída neutra em 1:1 ou com intensidade de 0%.
- O build cruzado com Scanlines gerou um EBOOT de 238.485.965 bytes. O último
  segmento carregável termina em `0xE7D7990`, abaixo de `0xF000000`. O ELF contém
  o shader, a chave de intensidade e os rótulos de medição SRC/PRE. A validação
  deste build no console está pendente.
