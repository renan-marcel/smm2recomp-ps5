# Filtro CRT (fase 2) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

> **Estado:** rascunho com as decisões levantadas em 2026-12-16; os passos de teste de cada tarefa ainda precisam ser escritos antes da execução.

**Goal:** ligar o combo `crt` de Gráficos aos perfis Lottes consumer TV, Hyllian Fast e zfast CRT, com ajustes por perfil, aplicados uma vez por imagem apresentada.

**Architecture:** um módulo puro (`runtime/nvn/crt_params.{h,c}`) com os perfis, faixas e empacotamento dos push constants; o menu ganha três generalizações (visibilidade condicionada a uma opção, slider com casas decimais e unidade, ação ligada a um bind); um passe de fragmento `crt_*.frag` em `exec.c`, depois da escala, e no `vk_present_copy` com Geração de quadros.

**Tech Stack:** C11, C++17 (menu), GLSL 450 compilado por shaderc no título, Vulkan (RADV no PS5).

**Spec:** `docs/superpowers/specs/2026-12-16-ps5-scale-crt-hdr-design.md`, seção 2.

## Global Constraints

- Shaders de libretro/slang-shaders no commit `3f4b8a3570d77de3f954effe053f62e855350885` (clone em `~/ext/slang-shaders` no WSL); `NOTICE` com autoria, licença (Lottes domínio público, Hyllian MIT, zfast GPLv2+) e alterações ao lado das fontes.
- Com `crt = off`, a apresentação é exatamente a de hoje.
- Nada alocado, compilado ou esperado por quadro; o histórico da Geração de quadros nunca recebe o CRT.
- Console só com autorização do dono.

## Decisões

**Perfis e faixas** (as dos `#pragma parameter`; inteiro do menu = valor × 10^dec):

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

Fixos no Lottes: `shadowMask = 1`, `scaleInLinearGamma = 1`, `hardBloomPix = −1.5`, `hardBloomScan = −2.0`, `shape = 2.0`; fora do tubo, preto. Hyllian: `InputGamma 2.4`, `OutputGamma 2.2`. zfast: `FINEMASK`.

**Configurações:** `crt = off|lottes_consumer_tv|hyllian_fast|zfast_crt`; `crt_<perfil>_<param> = %g` (ex.: `crt_lottes_hardScan = -8`), floats; não finito → padrão; fora da faixa → limitado. Binds 32 (`crt`), 33–40 Lottes, 41–44 Hyllian, 45–50 zfast, 51 `crt_restore` (set 1: o perfil ativo volta aos padrões). O menu só grava o campo editado, então os padrões exatos sobrevivem.

**Menu:** opções do combo: Lottes consumer TV, Hyllian Fast, zfast CRT, Desligado (sai "Lottes aperture grille"; Desligado por último como nos outros combos — Ruling a registrar). Generalizações em `gen_ps5_menu_data.py` / `MenuModel.hpp` / `ps5_menu.mm`:
- `"showIf": {"field": "crt", "options": [...]}` → `Field::show_field`, `show_mask`; `visible()` consulta;
- slider `"decimals"`, `"unit"` (padrão 0 e "%", o desenho de hoje) → texto do valor por `slider_text()` no card e no editor;
- ação com `bind`: ativar grava 1 e chama `sync()` ("Restaurar este perfil", visível com qualquer perfil ligado);
- teste C++ cruza os sliders gerados com a tabela de `crt_params.c`.

**Passe na GPU:** um `crt_<perfil>.frag` por perfil, geometria comum: retângulo do jogo `R` em pixels do destino, grade da origem `S = (sw, sh)`, modo `SRC` (textura em `sw×sh`: o próprio CRT reconstrói, `texelFetch`) ou `PRE` (textura já ampliada, do tamanho do destino: sem reconstrução horizontal, linhas nos centros das linhas da origem). A máscara usa `gl_FragCoord` (grade de saída), sem contador de quadros. `post_layout` cresce para 128 bytes; `post_pass_n(..., const float *pc, uint32_t bytes, ...)`; slot `CRT_OUT = 24`, `N_POST = 25`.
- Sem Geração de quadros: `vk_present_draw` (novo argumento `bool final`), depois de `post_process` (que passa a informar o tamanho da sua saída: `SRC` se for `sw×sh`, senão `PRE`), em `CRT_OUT` do tamanho `ow×oh`; a apresentação desenha `CRT_OUT` como hoje (recorte e filtro de cor mantidos).
- Com Geração de quadros: `vk_present_draw(final = false)` guarda `R` e `S`; `vk_present_copy` suspende a renderização, roda o CRT `PRE` sobre a imagem da janela em `CRT_OUT`, retoma e copia.
- Tempo de GPU: o mecanismo de `SMM2_SCALE_PROF` generalizado para dois pares de timestamps por slot (escala, CRT).

## Tarefas

1. `crt_params` + configurações e binds 32–51 (testes: `tools/test_crt_params.c`, `test_settings_bind.c`; `menu_t.sh` passa a ligar `runtime/nvn/crt_params.c`).
2. Menu: as três generalizações, campos CRT em `menu.json`, textos pt-BR/en-US, `MenuData.inc`, `static_assert` de `B_count == 52` (testes: `test_gen_ps5_menu_data.py`, `test_ps5_menu.cpp`, cruzamento com `crt_params`).
3. GLSL dos três perfis + `NOTICE` + `shaders.c` (teste: `tools/test_crt_glsl.sh`, glslangValidator + spirv-val).
4. GPU do PC (`tools/test_crt_gpu.cpp`, harness `fg_test_vk.h`): saída finita em 0..1; período das linhas = `oh/sh` em `SRC` e `PRE`; cor uniforme dá o mesmo em `SRC` e `PRE`; cantos pretos no Lottes com curvatura; `SHARPER` muda a saída; duas execuções idênticas.
5. Integração em `exec.c`/`device.c` + build do título (adicionar `rt/nvn/crt_params.o` ao `CMakeLists.txt` do template), log `[crt]` uma vez por estado, tempo de GPU.
6. Registro da validação (host / build cruzado / console, este com autorização).
