# Filtro de Escala (Fase 1) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** O combo "Filtro de escala" (Gráficos) do menu do PS5 escolhe, ao vivo, a ampliação final da imagem do jogo: Catmull-Rom, Lanczos, Auto ou Desligado (o caminho de hoje).

**Architecture:**
- **Decisão e matemática:** a decisão (modo pedido → efetivo, com o motivo) e a matemática dos kernels são C puro em `runtime/nvn/scale_filter.{h,c}`, testados no host contra uma referência de precisão dupla.
- **Shader:** o GLSL do passe separável fica numa string em `runtime/nvn/vulkan/scale_glsl.h`, servida por `shaders.c`. O teste do host o compila com `glslangValidator` e o valida com `spirv-val`.
- **Integração:** em `post_process` (`exec.c`), dois passes de fragmento (horizontal e vertical) substituem a ampliação bilinear. A apresentação depois desenha 1:1.

**Tech Stack:** C11, GLSL 450 compilado em tempo de execução pelo shaderc, Vulkan 1.3 (rendering dinâmico), PS5 (prospero-clang18), testes C e Python no host (Windows e WSL).

**Spec:** `docs/superpowers/specs/2026-12-16-ps5-scale-crt-hdr-design.md` (seção "1. Filtro de Escala").

## Global Constraints

- **Valores salvos:** `scaling_filter = catmull_rom|lanczos|auto|off`, com padrão `off`. Ausente, desconhecido ou inválido vale `off`. `auto` é salvo como `auto`.
- **Combo:** na ordem Catmull-Rom, Lanczos, Auto, Desligado. Ligado ao bind 31 `scaling_filter`, adicionado no fim de `BINDS`. Sem reinício (`restart` ausente).
- **Desligado:** a imagem é exatamente a de hoje: nenhum passe novo, nenhuma imagem nova.
- **Kernels:**
  - Catmull-Rom: Keys com a = −0,5, suporte 2;
  - Lanczos: `sinc(x)·sinc(x/3)` para |x| < 3, com `sinc(0) = 1`.
- **Mapeamento por eixo:**
  - posição na origem: `p = o + (j + 0.5)·N/M − 0.5`;
  - fator de alargamento: `s = max(1, N/M)`;
  - peso de cada amostra: `w(i) = K((p − i)/s)/s`;
  - normalização pela soma dos pesos;
  - índices limitados a [o, o+N−1] depois dos pesos calculados;
  - |Σw| < 1e−6: usa a amostra `clamp(round(p))`.
- **Auto:** Lanczos se algum eixo diminuir; senão Catmull-Rom. 1:1 nos dois eixos: nenhum passe.
- **Limite de redução:** razão N/M > 4 em algum eixo: nenhum passe, motivo `"reduction above 4x"`.
- **Cor:**
  - a entrada é RGBA8 com sRGB codificado: decodifica para linear, pré-multiplica o alfa, filtra;
  - o intermediário é `VK_FORMAT_R16G16B16A16_SFLOAT`;
  - a saída é RGBA8 com sRGB codificado, limitada a [0,1] antes de codificar.
- **Desempenho:** nada de alocação, compilação ou espera da GPU por quadro. As imagens são `post_image` reaproveitadas por slot, e os pipelines ficam no cache de `post_pipeline`.
- **Log:** uma linha `[scale]` por mudança de estado (pedido, efetivo, motivo, tamanhos), nunca por quadro.
- **Console:** não enviar ao console sem autorização do dono, como pede o prompt.

## Review Focus

- **Tamanho de saída fracionário ou ímpar** (por exemplo, 1280×720 → 1919×1080 na janela com barras): sem deslocamento de meio pixel e sem leitura fora da região ativa (teste: `odd_and_fractional_sizes` na Task 2).
- **Troca de modo com o jogo rodando**, inclusive de/para Desligado: sem imagens recriadas por quadro e com o log uma vez só (teste: `log_once_per_state` na Task 2, sobre `scale_state_changed`).
- **Geração de quadros ligada:** os quadros reais já chegam filtrados ao gerador, e a cópia final não reamostra de novo (checagem de código e strings na Task 4).
- **FSR 1 ligado** (desktop): o FSR tem prioridade, e o motivo `"fsr1 upscales"` aparece uma vez (Task 4).
- **Cor uniforme e borda dura:** a uniforme continua idêntica, e os halos do Lanczos ficam dentro de [0,1] na saída (testes `uniform_color` e `clamped_output` na Task 2).

---

### Task 1: A configuração `scaling_filter` (bind 31) e o combo ligado

**Files:**
- Modify: `recomp/runtime/settings.h`, `recomp/runtime/settings.c`
- Modify: `docs/Menu-04/data/menu.json` (campo `scaleFilter`: `"bind": "scaling_filter"`, `"help": "h.scaleFilter"`), `docs/Menu-04/data/pt-BR.json`, `docs/Menu-04/data/en-US.json`
- Modify: `recomp/tools/gen_ps5_menu_data.py` (BINDS += `"scaling_filter"`), `recomp/runtime/ui/ps5menu/MenuData.inc` (regenerado), `recomp/runtime/ui/ps5_menu.mm` (`static_assert`: `B_count == 32 && B_scaling_filter == 31`)
- Test: `recomp/tools/test_settings_bind.c`, `recomp/tools/test_gen_ps5_menu_data.py`

**Interfaces:**
- Produces:
  - em `settings.h`: `enum { SCALE_FILTER_OFF = 0, SCALE_FILTER_CATMULL_ROM = 1, SCALE_FILTER_LANCZOS = 2, SCALE_FILTER_AUTO = 3 };` e `int scaling_filter;` em `Settings`;
  - `settings_bind_get/set(31)` usam o índice do menu: 0 Catmull-Rom, 1 Lanczos, 2 Auto, 3 Desligado.

- [ ] **Step 1: Write the failing tests**
  - Em `test_settings_bind.c` (com um `load_scale_in_child` como `load_aniso_in_child`):
    - começa com `settings_bind_get(31) == 3` e `scaling_filter == SCALE_FILTER_OFF`;
    - `set(31, 0)` dá `CATMULL_ROM` e grava `scaling_filter = catmull_rom`;
    - `set(31, 2)` grava `scaling_filter = auto`;
    - `set(31, 9)` dá 3 (Desligado), e `set(31, -1)` dá 0;
    - carregar `scaling_filter = lanczos` dá `LANCZOS`;
    - carregar `scaling_filter = bicubic` e `scaling_filter = ` (vazio) dá `OFF`.
  - Em `test_gen_ps5_menu_data.py`:
    - `names[31:33] == ["B_scaling_filter", "B_count"]`;
    - a linha do campo `scaleFilter` casa com `Type::Choice, kOpt_scaleFilter, 4, 3, When::Always, S_filters, S_h_scaleFilter,` e termina em `B_scaling_filter, 1, false},`;
    - `h.scaleFilter` existe nos dois idiomas e cita "Auto".
  - Na lista `[-16:]` da ordem dos binds, acrescentar `"B_scaling_filter"` antes de `"B_count"`.
- [ ] **Step 2: Run them to verify they fail**
  - Run: o comando de `test_settings_bind` do `menu_t.sh` (WSL clang) e `python -I tools/test_gen_ps5_menu_data.py`.
  - Expected: falha de compilação (`scaling_filter` não existe) e `FAIL ... B_scaling_filter`.
- [ ] **Step 3: Implement**
  - Configuração: o campo, o padrão `OFF`, a leitura e a gravação (`k_scale_keys[4] = {"off", "catmull_rom", "lanczos", "auto"}`, indexado pelo enum) e os `case 31` de get e set.
  - Mapeamento entre índice do menu e enum: `{CATMULL_ROM, LANCZOS, AUTO, OFF}`.
  - Textos de ajuda:
    - pt-BR: "Amplia a imagem do jogo até a tela. Catmull-Rom é nítido; Lanczos preserva mais detalhes e pode criar halos; Auto escolhe pelo tamanho. Desligado mantém o original.";
    - en-US: "Scales the game image to the screen. Catmull-Rom is sharp; Lanczos keeps finer detail and may ring; Auto picks by size. Off keeps the original."
  - Regenerar com `python -I tools/gen_ps5_menu_data.py ../docs/Menu-04 runtime/ui/ps5menu/MenuData.inc build/ps5_menu_figures.rgba`.
- [ ] **Step 4: Run the menu suite**
  - Run: `bash .superpowers/sdd/2026-12-16-ps5-scale-filter/menu_t.sh`.
  - Expected: todas as partes `all passed`.
- [ ] **Step 5: Commit** (os arquivos acima): "PS5 scaling filter: the Graphics combo bound (scaling_filter, bind 31, live)".

### Task 2: Decisão e kernels puros (`scale_filter.{h,c}`)

**Files:**
- Create: `recomp/runtime/nvn/scale_filter.h`, `recomp/runtime/nvn/scale_filter.c`
- Test: `recomp/tools/test_scale_filter.c`

**Interfaces:**
- Consumes: as constantes `SCALE_FILTER_*` da Task 1 (`settings.h`).
- Produces:

```c
enum { SCALE_KERNEL_NONE = 0, SCALE_KERNEL_CATMULL_ROM = 1, SCALE_KERNEL_LANCZOS = 2 };
typedef struct { int kernel; bool pass_x, pass_y; const char *reason; } ScaleDecision;
// mode: SCALE_FILTER_*; source and destination sizes in pixels (the whole image and its size in the window)
ScaleDecision scale_decide(int mode, uint32_t sw, uint32_t sh, uint32_t dw, uint32_t dh);
double scale_kernel(int kernel, double x);   // K(x): 0 outside the support
double scale_support(int kernel);            // 2 (Catmull-Rom) or 3 (Lanczos)
int scale_max_taps(int kernel, uint32_t n, uint32_t m);  // samples per output pixel on that axis: 2*ceil(R*s)
// one axis, reference (double): src[o .. o+n-1] active, m outputs
void scale_axis_ref(int kernel, const double *src, int len, int o, int n, int m, double *dst);
// the same, in float and in the shader's exact order of operations (the GPU's mirror)
void scale_axis_f(int kernel, const float *src, int len, int o, int n, int m, float *dst);
// a change of (requested, effective, reason, sizes) since the last call: the log's "once per state"
bool scale_state_changed(int mode, const ScaleDecision *d, uint32_t sw, uint32_t sh, uint32_t dw, uint32_t dh);
double scale_percentile(double *v, int n, double p);  // sorts v; p in 0..100, nearest rank
```

- **Motivos** (`reason`, strings fixas):
  - `"off"`;
  - `"empty size"`;
  - `"no resampling"`;
  - `"reduction above 4x"`;
  - `"catmull-rom"` / `"lanczos"` (manual);
  - `"auto: upscale"` / `"auto: downscale"`.

- [ ] **Step 1: Write the failing test** `tools/test_scale_filter.c` (macro `CHECK` como em `test_vk_aniso.c`), com estes casos:
  - **`auto_table`:**
    - 1280×720→1920×1080 e 1920×1080→3840×2160 dão Catmull-Rom com os dois passes;
    - 3840×2160→2560×1440 dá Lanczos;
    - 1920×1080→1920×1080 dá `NONE`, `"no resampling"`;
    - 1440×1080→1440×1080 dá `NONE`.
  - **`single_axis`:** 1280×720→1920×720 só com `pass_x`; 1280×720→1280×1080 só com `pass_y`.
  - **`empty`:** qualquer dimensão 0 dá `NONE`, `"empty size"`, em todos os modos.
  - **`off`:** sempre `NONE`, `"off"`, mesmo em 1280→1920.
  - **`manual`:** Lanczos manual em ampliação dá `LANCZOS`; Catmull-Rom manual em redução de 2× dá `CATMULL_ROM`.
  - **`reduction_cap`:** 3840→800 (4,8×) dá `NONE`, `"reduction above 4x"`; 3200→800 (4×) ainda filtra.
  - **`kernel_values`:**
    - Catmull-Rom: K(0)=1, K(1)=0, K(2)=0, K(0,5)=0,5625, K(1,5)=−0,0625;
    - Lanczos: K(0)=1, K(1)=K(2)=0 (±1e−12), K(3)=0, K(0,5)≈0,6079271;
    - simetria K(x)=K(−x) para 50 valores.
  - **`normalization`:** para fase em [0,1) e s em {1, 2, 3,5}, Σw/Σw = 1 (±1e−9).
  - **`uniform_color`:** linha constante 0,37 em 1280→1920 e 3840→2560 dá 0,37 (±1e−6) em todos os pixels, nas duas funções.
  - **`impulse`:** impulso no centro de 64 → 128 dá resposta simétrica em torno do centro (±1e−9) e soma ≈ 2× a soma da entrada (±1%).
  - **`odd_and_fractional_sizes`:** 641→1919 e 7→3:
    - `scale_axis_f` difere de `scale_axis_ref` em no máximo 2e−5 por pixel;
    - com `src` contendo 1000,0 fora de [o, o+n−1] (o=3, n=10, len=16), nenhuma saída passa de 1,5.
  - **`clamped_output`:** o degrau 0/1 com Lanczos dá overshoot no ref (algum valor > 1); essa é a razão do clamp antes da codificação, testado no shader.
  - **`log_once_per_state`:** dois `scale_state_changed` seguidos com o mesmo estado dão `true` e depois `false`; mudar o modo ou o tamanho dá `true`.
  - **`percentile`:** {5,1,3,2,4}: p50 = 3, p95 = 5, p99 = 5.
- [ ] **Step 2: Run it to verify it fails**
  - Run: `MSYS_NO_PATHCONV=1 wsl -e bash -c "cd /mnt/c/Dev/smm2recomp/recomp && clang -std=gnu11 -Wall -Iruntime tools/test_scale_filter.c runtime/nvn/scale_filter.c -lm -o /tmp/test_scale_filter && /tmp/test_scale_filter"`.
  - Expected: falha de compilação (`scale_filter.h` não existe).
- [ ] **Step 3: Implement `scale_filter.c`**
  - `scale_axis_f` segue a ordem do shader: para cada j, `p`, `s`, `R·s`, i de `floor(p − R·s) + 1` a `floor(p + R·s)`, peso calculado e depois índice limitado.
  - `sinc` usa `x·x < 1e−8 → 1 − x²π²/6`.
- [ ] **Step 4: Run it to verify it passes.** Expected: `all passed`.
- [ ] **Step 5: Commit** `scale_filter.h`, `scale_filter.c`, `test_scale_filter.c`: "Scaling filter: the decision (requested -> effective, reason) and the kernels, pure, against a double reference".

### Task 3: O shader do passe separável

**Files:**
- Create: `recomp/runtime/nvn/vulkan/scale_glsl.h`
- Modify: `recomp/runtime/nvn/vulkan/shaders.c` (em `builtin_src`, `"scale.frag"` devolve `k_scale_frag` com `*stage = STAGE_FRAGMENT`)
- Test: `recomp/tools/test_scale_glsl.sh` (WSL)

**Interfaces:**
- Produces: o shader `"scale.frag"` para `post_pass`.
  - Binding 0: a entrada, lida com `texelFetch`.
  - Push constants (8 floats):
    - `a = (ratio N/M, o, s, N)`;
    - `b = (axis: 0 = x, 1 = y; kernel: 1 ou 2; decode_in: 1 = entrada RGBA8 com sRGB → linear pré-multiplicado; encode_out: 1 = saída limitada a [0,1], despré-multiplicada, sRGB)`.
  - O outro eixo é lido 1:1 (`ivec2(gl_FragCoord.xy)` nesse eixo).
- O `post.vert` existente gera o triângulo de tela cheia; o shader não muda o layout.

- [ ] **Step 1: Write the failing check** `tools/test_scale_glsl.sh`:
  - extrai `k_scale_frag` com um pequeno programa C que inclui `scale_glsl.h` e imprime a string;
  - roda `glslangValidator -V -S frag --target-env vulkan1.3 -o /tmp/scale.spv`, depois `spirv-val --target-env vulkan1.3 /tmp/scale.spv`;
  - imprime `scale glsl: all passed` só se os dois saírem com 0.
- [ ] **Step 2: Run it to verify it fails** (`bash tools/test_scale_glsl.sh` no WSL). Expected: o header não existe.
- [ ] **Step 3: Implement `k_scale_frag`**
  - O mesmo laço de `scale_axis_f`.
  - O número de amostras é limitado por `scale_max_taps`, no máximo 24 (Lanczos com s = 4): `for (int t = 0; t < 24; t++)` com `break` ao passar o limite, sem laço sem fim.
  - Conversão sRGB pela fórmula por partes (0,04045 / 12,92 / 2,4).
- [ ] **Step 4: Run it to verify it passes.** Expected: `scale glsl: all passed`.
- [ ] **Step 5: Commit** "Scaling filter: the separable pass's GLSL (linear light, premultiplied, RGBA16F between the axes), checked by glslang and spirv-val".

### Task 4: O passe em `post_process` e o tempo de GPU

**Files:**
- Modify: `recomp/runtime/nvn/vulkan/exec.c` (`post_process`; dois slots novos, `SCALE_MID` = 22 e `SCALE_OUT` = 23, com `N_POST` = 24; o tempo do passe)
- Modify: `recomp/Makefile` e a lista de objetos do template, se `scale_filter.c` não entrar pelo curinga de `runtime/nvn/*.c` (conferir com `make -n`)

**Interfaces:**
- Consumes: `scale_decide`, `scale_state_changed`, `scale_percentile` (Task 2); `"scale.frag"` (Task 3); `g_settings.scaling_filter` (Task 1).

- [ ] **Step 1: Implementar em `post_process`**, depois do SMAA:
  - `fsr` ativo: o filtro não roda, com o motivo `"fsr1 upscales"`.
  - Caso contrário, `ScaleDecision d = scale_decide(g_settings.scaling_filter, b->width, b->height, ow, oh)`.
  - Com `d.kernel`:
    - `pass_x`: da entrada (com decode) para `post_image(SCALE_MID, ow, ih, F16)`; com `!pass_y`, direto para `SCALE_OUT` (RGBA8, com encode);
    - `pass_y`: de `MID` ou da entrada (decode se `!pass_x`) para `post_image(SCALE_OUT, ow, oh, RGBA8)` com encode;
    - `v = post_view(out)`.
  - Log `[scale] requested <mode> -> <kernel|none> (<reason>) <sw>x<sh> -> <dw>x<dh>` quando `scale_state_changed`.
  - `post_process` hoje retorna antes quando `!smaa && !fsr`. Esse retorno passa a considerar também `d.kernel != NONE`.
  - Desligado continua retornando `raw_view(b)` sem tocar em nada.
- [ ] **Step 2: Tempo de GPU** (só com `SMM2_SCALE_PROF=1`):
  - um `VkQueryPool` de timestamps com 2 por slot de submissão (`SUBS`), escritos antes e depois dos passes de escala;
  - lido sem espera quando o slot é reaproveitado (o fence já passou) em `vk_cmd`, num anel de 600 amostras;
  - a cada 600, log `[scale] gpu p50 %.3f p95 %.3f p99 %.3f ms (n %d, kernel %s)` com `scale_percentile`;
  - sem a variável, nenhuma query.
- [ ] **Step 3: Build do PS5**
  - Run: os objetos do runtime do PS5 (comando do `MEMORY`/ledger) e `bash build/ps5_build_title.sh`.
  - Expected:
    - saída 0, sem `undefined symbol`;
    - fim da imagem < 0xF000000;
    - `strings` mostra `[scale] requested`, `scale.frag` e `reduction above 4x`.
- [ ] **Step 4: Suíte do host**
  - Run: `menu_t.sh` + `test_scale_filter` + `test_scale_glsl.sh` + `test_vk_aniso`.
  - Expected: tudo `all passed`.
- [ ] **Step 5: Commit** "PS5 scaling filter: the separable pass in post_process (Catmull-Rom / Lanczos / Auto, live; Off: the path of before), GPU time percentiles with SMM2_SCALE_PROF".

### Task 5: GPU contra CPU e validação

**Files:**
- Create: `recomp/tools/compare_scale_shot.py` (lê `game.png` e `window.png`, reamostra o jogo na CPU com a mesma matemática em luz linear e reporta o erro médio e o máximo, em níveis de 8 bits, dentro do viewport)

- [ ] **Step 1:** se o build de desktop (`build/smm2-windows-x86_64`) rodar com os dados do jogo:
  - capturar `LARECOMP_SHOT_AT=<n>` (imagem do jogo) e `LARECOMP_WINDOW_SHOT=<n>` (janela), em `scaling_filter = catmull_rom` e `lanczos`;
  - comparar.
  - Expected: erro médio ≤ 1 nível e máximo ≤ 3 níveis (arredondamento de 8 bits e do intermediário F16).
  - Se o build de desktop não rodar, registrar no ledger como ruling e seguir.
- [ ] **Step 2:** registrar no fim deste plano o que foi validado no host, no build cruzado e no console, em separado. O console só com a autorização do dono.
- [ ] **Step 3: Commit** o script e o registro.

## Validação (2026-12-16)

- **Host, sem GPU:** `test_scale_filter`:
  - a tabela do Auto, 1:1, eixo único, tamanhos vazios e o limite de 4×;
  - os valores dos kernels, simetria, normalização, impulso e cor uniforme;
  - tamanhos ímpares e fracionários, sem leitura fora da região ativa;
  - o log uma vez por estado e os percentis.
- **Host, menu:** `test_settings_bind` (bind 31 e `.ini`), `test_gen_ps5_menu_data` e a suíte do menu.
- **Shader:** `glslangValidator` e `spirv-val` (Vulkan 1.3) no WSL (`tools/test_scale_glsl.sh`).
- **GPU do PC contra CPU** (`tools/test_scale_gpu.sh`, NVIDIA RTX 3060 Laptop):
  - o `scale.frag` real, nos passes como o `post_process` os roda, contra a referência de precisão dupla em luz linear;
  - 8 casos (ampliação 1,5× e 3×, redução de 0,67×, eixo único, ímpar 7×5 → 19×11, bordas com linhas de 1 pixel): diferença média ≤ 0,25 e máxima ≤ 0,64 nível de 8 bits;
  - Catmull-Rom e Lanczos ficam a 0,6 nível de distância em 1,5×, ou seja, kernels distintos.
- **Build cruzado:** o título liga, o fim da imagem fica em 0xE7D1218 (< 0xF000000), e as strings `[scale]` estão no executável.
- **Console** (2026-12-16, com a autorização do dono):
  - condições: PS5, RADV NAVI21; 1920×1080 → 3840×2160 (dois passes); Geração de quadros ligada; `SMM2_SCALE_PROF=1`; amostras de 600 quadros;
  - a decisão no log bate com o host: `auto -> catmull-rom (auto: upscale)`, e os modos manuais como pedidos;
  - tempo de GPU do passe: Catmull-Rom p50 0,528–0,539 ms, p95 até 0,545, p99 até 0,547; Lanczos p50 0,950 ms, p95 até 0,960, p99 até 0,965;
  - o jogo seguiu a ~60 quadros reais por segundo (120 com a Geração de quadros) com os dois kernels;
  - não foram medidas outras resoluções de saída nem outros modelos de PS5;
  - o template (`~/SMM2-Template-smm2/ps5/src/main.cpp`, fora do Git) passou a ler `/app0/recomp.env`, como o runtime faz nas outras plataformas: sem isso, a chave de medição não chegava ao jogo.
