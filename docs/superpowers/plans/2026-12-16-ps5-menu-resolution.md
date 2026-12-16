# Plano: Resolução de saída e Resolução interna reais no menu do PS5

## Contexto

Na aba Gráficos do menu do PS5, os cartões **Resolução de saída** (720p/1080p/1440p/2160p) e **Resolução interna** (33%…100%) ainda são do protótipo: não mudam nada.

Hoje o jogo apresenta sempre em 3840×2160 e renderiza em `resolution = match`, que com saída 4K dá 2x (4K de verdade).

O dono quer os dois cartões reais, com as opções do protótipo.

**O que a investigação mostrou:**
- **O driver já suporta outras saídas.** O RADV linkado no título (fork `PS5_Mesa` `0f86253`, `src/vulkan/wsi/wsi_common_videoout.c`) já oferece pelo `VK_KHR_display` modos de 3840×2160, 2560×1440 e 1920×1080, cada um a 59,94 Hz e, se o título declarar, a 119,88 Hz. É o mesmo driver que o Longshot usa para o "Output resolution" (`Longshot/.../docs/ps5-output-resolution.md`). Quem converte para a TV é o próprio VideoOut.
- **Só o seletor de modo trava o 4K.** `runtime/platform/ps5/sdl_video.c` escolhe o modo só pela taxa (`Smm2PS5_PickRefresh`) e fixa a janela em 3840×2160 (`PS_DISPLAY_WIDTH/HEIGHT`).
- **720p não existe:** o VideoOut não aceita buffers de 1280×720. O cartão fica com 1080p, 1440p e 2160p.
- **A resolução interna troca ao vivo.** `runtime/nvn/output_scale.c` `output_scale()` roda a cada quadro e lê `g_settings.res_mode`. Basta novos modos percentuais e o bind. A saída precisa reiniciar, porque a superfície é criada no boot.

## Mudanças

### 1. Configurações (`runtime/settings.h`, `runtime/settings.c`)
- **Novo campo `int output_res`:** 0 = 2160p (padrão), 1 = 1440p, 2 = 1080p. No ini fica `output = 2160p|1440p|1080p`; qualquer outro valor cai em 2160p. As outras plataformas ignoram o campo.
- **Novos modos internos em percentual da saída:** `RES_P33, RES_P58, RES_P67, RES_P83, RES_P92` no enum `RES_*`. Os modos 50% e 75% reusam `RES_Q50/RES_Q75`, e 100% reusa `RES_MATCH`.
  - Strings no ini: "33%", "58%", "67%", "83%", "92%". O load e o save seguem o padrão das linhas 126 e 208.
- **Bind 21 `output_res`:** get/set com clamp 0..2.
- **Bind 22 `internal_res`:** índice da opção 0..7 ↔ `res_mode` por uma tabela `{P33, Q50, P58, P67, Q75, P83, P92, MATCH}`.
  - Um `res_mode` fora da tabela (Dinâmica, 1x…4x ou 25%, vindos de um ini do Windows) é lido como 100%. O valor do ini só é trocado se o jogador escolher outra opção.
  - Ambos seguem o padrão dos `case` de `settings_bind_get/_set` (linhas ~252 e ~269).

### 2. Escala (`runtime/nvn/output_scale.c`)
- No ramo de "share of the display" (linhas 74-78), os novos modos multiplicam `h` por 0,33/0,58/0,67/0,83/0,92.
- **Nova função `void output_scale_size(double dw, double dh, int mode, int *w, int *h)`.** Devolve o tamanho real renderizado para um modo, aplicando o mesmo arredondamento a múltiplos de 0,2, para o menu mostrar o tamanho verdadeiro.
- **Aviso de arredondamento:** com saída 1080p, algumas porcentagens caem no mesmo tamanho (33% → 384×216; 83% e 92% → 1536×864). É uma regra do jogo contra artefatos no 3D World; o selo de cada opção mostra o tamanho real.

### 3. Seleção do modo de vídeo (`runtime/platform/ps5/sdl_video.c`, `display_mode.h`)
- **Nova função em `display_mode.h`:** `Smm2PS5_PickMode(const uint32_t *w, const uint32_t *h, const uint32_t *refresh, uint32_t count, uint32_t want_w, uint32_t want_h, uint32_t target_mhz)`.
  - Entre os modos com o tamanho pedido, escolhe a taxa mais próxima de 60 Hz, reaproveitando a regra de `Smm2PS5_PickRefresh`.
  - Se nenhum modo tiver o tamanho pedido, escolhe o maior, com uma linha no log.
- **`PS_Vulkan_CreateSurface`:** usa o tamanho de `g_settings.output_res` e registra no log `[ps5] output WxH at N mHz`.
- **`PS_VideoInit`, `PS_CreateWindow`, `PS_SetWindowSize`:** passam a reportar o tamanho escolhido, em variáveis estáticas definidas no init, no lugar das constantes 3840×2160.
- **Ordem de inicialização:** conferir que `settings_load` roda antes de `SDL_Init(VIDEO)`. Se não rodar, o `sdl_video.c` lê o ini por conta própria com a mesma função de parse.

### 4. Dados do menu (`docs/Menu-04/data/menu.json`, pt-BR/en-US, `tools/gen_ps5_menu_data.py`)
- **`output`:** opções 1080p, 1440p e 2160p (sem 720p), `bind: output_res`, `restart: true`, padrão 2160p. A ajuda diz que o PS5 converte para a TV.
- **`internal`:** as 8 opções do protótipo, `bind: internal_res`, padrão 100%.
- **Generator:** adicionar `output_res` e `internal_res` ao `BINDS`. O `static_assert` em `ps5_menu.mm` passa a fixar `B_count == 23`.
- **Selos dinâmicos em `ps5_menu.mm`:** o selo de cada opção da Resolução interna (no cartão e no popup) vem de `output_scale_size` sobre a saída atual, em vez do texto fixo do protótipo ("1280 × 720"). Os selos da saída continuam os do protótipo (FHD/QHD/4K).

### 5. Template do título (local, fora do Git)
- Nenhum objeto novo para linkar: `output_scale.o`, `settings.o` e `sdl_video.o` já entram.

## Testes

**No PC (TDD, adicionados à suíte `t.sh`):**
- **`tools/test_settings_bind.c`:**
  - round-trip dos binds 21/22;
  - clamp;
  - `res_mode` fora da tabela lido como 100%;
  - load e save de `output = 1440p` e `resolution = 67%`;
  - um valor inválido cai no padrão.
- **Novo `tools/test_ps5_display_mode.c`:** `Smm2PS5_PickMode` com a lista real do driver, que é 3 tamanhos × (119,88 Hz, 59,94 Hz).
  - Cobre os pedidos de 1080p, 1440p e 2160p a 60 Hz.
  - Cobre um tamanho ausente, que cai no maior.
  - Cobre uma lista só com 59,94 Hz.
- **Novo `tools/test_output_scale.c`:** `output_scale_size` para as saídas de 3840, 2560 e 1920 em cada modo novo. Valores esperados:
  - em 4K: 67% → 2304×1296, 92% → 3456×1944;
  - em 1080p: 33% → 384×216.
- **`tools/test_ps5_menu.cpp`:** os cartões reais mostram o valor carregado e os selos calculados. Captura da aba Gráficos em 1080p e 720p para conferir a legibilidade.

**No console** (deploy com a checagem de PID 0 e `--label before-resolution`):
1. **Resolução interna:** mudar 100% → 50% → 33% e ver a imagem perder nitidez na hora, sem reiniciar.
2. **Resolução de saída:** escolher 1080p, ver o selo "Reinicia" e reiniciar.
   - O log deve mostrar `[ps5] output 1920x1080 at 59940 mHz`.
   - O menu, o cursor e o toque devem ficar legíveis e alinhados.
   - Os selos da Resolução interna devem passar a mostrar tamanhos de 1080p.
3. Repetir com 1440p e voltar a 2160p.
4. Conferir que `/app0/smm2.ini` grava `output` e `resolution`.

Antes do deploy, conferir que o fim da imagem continua abaixo de `0xEB00000`.

## Fora deste plano
- **Upscaler FSR 1, SMAA, Ritmo de quadros, Shaders:** ficam para a próxima parte da aba Vídeo.
- **Geração de quadros a 120 Hz:** precisa de `attribute3 0x80040` no `param.json` e de outro seletor de taxa. O driver já tem o caminho (`r51-output-mode`).
- **Proporção:** fica como Prévia, porque não tem efeito no SMM2.
- **Resolução dinâmica e 1x…4x:** não estão no protótipo e não aparecem no menu, mas continuam aceitas no ini.

## Execução
- Branch `ps5/menu-resolution` a partir da `main`.
- O plano detalhado vai para `docs/superpowers/plans/2026-12-16-ps5-menu-resolution.md` e é executado inline, com revisão final independente.
