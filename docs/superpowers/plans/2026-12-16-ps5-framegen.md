# Geração de quadros no PS5: plano de implementação

> **Para agentes:** SUB-SKILL OBRIGATÓRIA: superpowers:subagent-driven-development ou superpowers:executing-plans,
> tarefa por tarefa. Os passos usam checkbox (`- [ ]`).

**Objetivo:** o SMM2 no PS5 apresenta um quadro intermediário por quadro real em 119,88 Hz. O intermediário é feito
pelo gerador escolhido no menu (Integrado, MihawkGen, ZeroFG, FidelityFX Optical Flow + interpolação própria ou
MAKO FG), e o Integrado assume quando o escolhido não pode rodar.

**Arquitetura:**
- Uma camada C pura (`framegen_by`) decide qual gerador vale e por quê.
- Uma fachada C sobre C++ (`fg_ext`) dá a cada gerador externo as mesmas cinco operações: preparar, gravar,
  invalidar, liberar e consultar se foi compilado.
- `device.c` `backend_present` chama a fachada no lugar de `vk_framegen_encode` e cuida de barreiras, aquisição e
  apresentação.
- Os geradores trabalham sobre o quadro já composto, em RGBA8 no tamanho da janela.

**Tecnologias:** C11/C++20, Vulkan 1.3 via volk (`VK_NO_PROTOTYPES`), RADV do PS5_Vulkan, glslangValidator no host
(WSL), clang no Windows e no WSL para os testes.

**Spec:** `docs/superpowers/specs/2026-12-16-ps5-framegen-design.md`

## Restrições globais

- **Revisões fixadas:**
  - MihawkGen: `mihawk-99/PS5_MihawkGen` em `c57232a9f16bcb6df5fe07c9bb631518f2b1cc0e`.
  - ZeroFG: `ZeroFGLabs/ZeroFG` v1.3.0 = `1e4b887c535d68d94051a9603026d04f60994e0b`.
  - FidelityFX SDK v1.1.4 = `c6efa6bf7f2027b3ec94f28578bb5965eabb9e55`: só o Optical Flow, com a cópia de
    `PS5_Longshot_Plus/third_party/fidelityfx-sdk` e os `fsr3_of_*_comp_spv.h` dele.
- **Licenças:**
  - MihawkGen e Longshot: GPL-3.0-or-later.
  - ZeroFG: usado sob Apache-2.0; manter `LICENSE` e `LICENSE-GPL-2.0` junto.
  - FidelityFX: MIT; manter `LICENSE.txt`.
  - MAKO: CC BY-NC 4.0. Nada dele entra no repositório nem na imagem.
- **Arquivos dos geradores:**
  - Rede do MihawkGen: `/app0/framegen/network.fgw` no console e `dist/PPSA99015/framegen/network.fgw` no build.
  - Pacote do MAKO, fornecido pelo jogador: `/app0/framegen/mako/`.
- **Imagem:** o fim da imagem continua abaixo de `0xF000000`; hoje está em `0xE60D7E0`. Confira a cada build do
  título.
- **ini (`smm2.ini`):**
  - `frame_gen = off|120` já existe;
  - nova chave `frame_gen_by = builtin|mihawkgen|zerofg|ffx_of|mako`; um valor desconhecido vira `builtin`.
- **Binds novos:**
  - 23 `frame_gen`: 0 = off, 1 = 120;
  - 24 `frame_gen_by`: 0..4, na ordem de `FG_BY_*`.
- **Nomes no menu:** "Integrado", "MihawkGen", "ZeroFG", "FidelityFX Optical Flow" e "MAKO FG" (iguais em pt-BR e
  en-US, menos Integrado / Built-in).
- **Proibido:**
  - dar um passo extra de lógica ou de entrada do jogo;
  - um quadro sintético entrar no histórico;
  - `vkDeviceWaitIdle` ou `vkQueueWaitIdle` por quadro;
  - ler a GPU pela CPU por quadro;
  - rotular um fallback como gerador.
- **Estados:** cada gerador relata `ready`, `unavailable` (com motivo) ou `failed` (com motivo). O MAKO sempre
  termina em `unavailable`, com o motivo dizendo o que falta.
- **Commits:** terminam com `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>`.

## Foco da revisão

1. **Trocar de gerador no menu com a geração ligada.** O próximo intermediário sai do novo gerador, ou do Integrado
   com motivo, sem misturar o histórico do anterior. O teste vai na Tarefa 1 (`fg_by_pick` pede reset na troca) e
   na Tarefa 5 (a troca chama `fgx_reset`).
2. **Rede ausente ou pacote MAKO incompleto.** Cai no Integrado, com o log uma vez só por gerador e tamanho, e sem
   tentar de novo a cada quadro. Testes na Tarefa 1 (a recusa fica gravada até `fg_by_clear_refusals`) e na
   Tarefa 9 (pacote truncado).
3. **Tela sem 120 Hz.** A geração fica desligada pela regra do `framegen.c`, que já exige 100 Hz ou mais. O log diz
   "59.94 Hz" e o menu não trava. Teste na Tarefa 2: o pedido de 120 Hz sem modo de 120 cai em 59,94 Hz.
4. **Janela que muda de tamanho** (troca de Resolução de saída ou de pasta do jogo). Os geradores recriam o contexto
   no tamanho novo, sem usar imagens velhas. Teste na Tarefa 5: o tamanho diferente invalida o contexto.
5. **Falha ao gravar no meio de um quadro.** Aquele intermediário é feito pelo Integrado e nada escrito pela metade
   é apresentado. Teste na Tarefa 5: um gerador de teste que falha produz o estado `failed`, o fallback e a recusa
   gravada.

---

### Task 1: escolha do gerador e configurações

**Arquivos:**
- Criar: `recomp/runtime/nvn/framegen_by.h`, `recomp/runtime/nvn/framegen_by.c`
- Modificar: `recomp/runtime/settings.h` (campo `int frame_gen_by`), `recomp/runtime/settings.c` (load, save e
  binds 23/24)
- Testes: criar `recomp/tools/test_framegen_by.c`; modificar `recomp/tools/test_settings_bind.c`

**Interfaces produzidas:**
```c
enum { FG_BY_BUILTIN, FG_BY_MIHAWKGEN, FG_BY_ZEROFG, FG_BY_FFX_OF, FG_BY_MAKO, FG_BY_COUNT };
const char *fg_by_key(int by);         // "builtin" "mihawkgen" "zerofg" "ffx_of" "mako"
int fg_by_parse(const char *key);      // unknown/NULL -> FG_BY_BUILTIN
const char *fg_by_name(int by);        // "Built-in" "MihawkGen" "ZeroFG" "FidelityFX Optical Flow" "MAKO FG"
typedef struct { int chosen; bool reset; bool refused[FG_BY_COUNT]; char why[FG_BY_COUNT][192]; } FgByState;
int  fg_by_pick(FgByState *s, int chosen);                 // the generator to try this frame: chosen unless refused,
                                                            // else FG_BY_BUILTIN; a change of chosen sets s->reset
bool fg_by_refuse(FgByState *s, int by, const char *why);  // true the first time (log then); builtin is never refused
void fg_by_clear_refusals(FgByState *s);                   // new size / new device: try them again
bool fg_by_take_reset(FgByState *s);                       // true once after a change of chosen
```

- [ ] **Passo 1: escrever `test_framegen_by.c`** (main que imprime `all passed`, como os outros testes do host).
  Asserções:
  - `fg_by_parse("zerofg") == FG_BY_ZEROFG`; `fg_by_parse("x") == FG_BY_BUILTIN`; `fg_by_parse(NULL) == FG_BY_BUILTIN`.
  - Ida e volta `fg_by_parse(fg_by_key(i)) == i` para todo `i`.
  - `fg_by_pick(&s, FG_BY_MIHAWKGEN) == FG_BY_MIHAWKGEN`, e `fg_by_take_reset(&s)` é true na primeira escolha e
    false em seguida.
  - `fg_by_refuse(&s, FG_BY_MIHAWKGEN, "no network")` é true; a segunda chamada é false; agora
    `fg_by_pick(&s, FG_BY_MIHAWKGEN) == FG_BY_BUILTIN` e `s.why[FG_BY_MIHAWKGEN]` contém "no network".
  - Depois de `fg_by_clear_refusals`, `pick` devolve MihawkGen de novo.
  - `fg_by_refuse(&s, FG_BY_BUILTIN, "x")` é false e `pick(BUILTIN) == BUILTIN`.
  - A troca de MihawkGen para ZeroFG faz `take_reset` dar true.
- [ ] **Passo 2: rodar e ver falhar.** `wsl clang -std=gnu11 -Iruntime tools/test_framegen_by.c runtime/nvn/framegen_by.c`
  deve falhar por falta de `framegen_by.c`.
- [ ] **Passo 3: implementar `framegen_by.c`.** É C puro, sem SDL nem Vulkan.
- [ ] **Passo 4: estender `test_settings_bind.c`.**
  - `frame_gen_by = mako` carregado num processo filho (o padrão `load_in_child` do arquivo) dá `FG_BY_MAKO`.
  - `frame_gen_by = lixo` dá `FG_BY_BUILTIN`.
  - O save grava `frame_gen_by = ffx_of`.
  - Bind 24: set 3, get 3; set 9 é ajustado para 4.
  - Bind 23: set 1 faz `frame_gen == FRAMEGEN_120`; set 0 faz OFF; get com `FRAMEGEN_REPLAY` dá 0.
- [ ] **Passo 5: implementar no `settings.c`.** O padrão é `FG_BY_BUILTIN`. A chave e os binds seguem os `case 21`
  e `case 22`.
- [ ] **Passo 6: rodar os dois testes.** Os dois devem dar `all passed`.
- [ ] **Passo 7: commit** de framegen_by, settings e os dois testes.

### Task 2: saída em 119,88 Hz com a geração ligada

**Arquivos:**
- Modificar: `recomp/runtime/platform/ps5/sdl_video.c`, `recomp/runtime/platform/ps5/display_mode.h`
- Teste: `recomp/tools/test_ps5_display_mode.c`

**Interfaces:**
- Consome: `g_settings.frame_gen` (já lido antes do `SDL_Init`, conforme verificado no plano de resolução).
- Produz: `uint32_t Smm2PS5_TargetRefresh(int frame_gen)`, que devolve 119880 com `FRAMEGEN_120` e 60000 nos
  outros casos.

- [ ] **Passo 1: estender o teste.** Asserções:
  - `Smm2PS5_TargetRefresh(FRAMEGEN_120) == 119880` e `Smm2PS5_TargetRefresh(FRAMEGEN_OFF) == 60000`.
  - `Smm2PS5_PickMode` com a lista real do driver (3 tamanhos × {119880, 59940}), um pedido de 1920×1080 e alvo
    119880, escolhe o modo 1920×1080 a 119880.
  - Com uma lista só de 59940, escolhe o de 59940.
- [ ] **Passo 2: rodar e ver falhar** (o compilador não encontra `Smm2PS5_TargetRefresh`).
- [ ] **Passo 3: implementar.**
  - `display_mode.h` ganha `Smm2PS5_TargetRefresh`.
  - `PS_Vulkan_CreateSurface` passa a usá-la no lugar de `PS_TARGET_REFRESH_MILLIHERTZ`.
  - O modo de exibição que o SDL reporta (linhas 32-33, hoje fixo em 60000/1001) passa a ser a taxa do modo
    escolhido, em `refresh / 1000 / 1001` arredondado: 120000/1001 para 119880 e 60000/1001 para 59940.
  - O log `[ps5] output WxH at N mHz` continua igual.
- [ ] **Passo 4: rodar o teste.** Deve dar `all passed`.
- [ ] **Passo 5: commit.**

### Task 3: cartões do menu

**Arquivos:**
- Modificar:
  - `docs/Menu-04/data/menu.json`, `pt-BR.json`, `en-US.json`;
  - `recomp/tools/gen_ps5_menu_data.py` (`BINDS += ["frame_gen", "frame_gen_by"]`);
  - `recomp/runtime/ui/ps5menu/MenuData.inc` (gerado);
  - `recomp/runtime/ui/ps5_menu.mm` (`static_assert B_count == 25` e o selo);
- Testes: `recomp/tools/test_gen_ps5_menu_data.py`, `recomp/tools/test_ps5_menu.cpp`

**Interfaces:**
- Consome: `fg_by_name` (Tarefa 1).
- Produz: `int framegen_by_active(void)` em `ps5_menu.mm`, declarada `extern`. É o gerador que fez o último
  intermediário. A definição real vem na Tarefa 5; o teste do menu define a sua.

- [ ] **Passo 1: testes.**
  - `test_gen_ps5_menu_data.py`:
    - `generation` tem `bind: frame_gen`, `restart: true` e as opções `off` e `to120`;
    - `fgMethod` tem `bind: frame_gen_by` e as opções `builtin`, `MihawkGen`, `ZeroFG`,
      `FidelityFX Optical Flow` e `MAKO FG`, nessa ordem, sem a opção FSR 3.1.
  - `test_ps5_menu.cpp`: com `frame_gen_by = 1` e `framegen_by_active()` devolvendo 0, o selo do cartão
    `fgMethod` mostra "Integrado". Com os dois iguais, não há selo.
- [ ] **Passo 2: rodar e ver falhar.**
- [ ] **Passo 3: editar `menu.json` e as traduções, e regenerar `MenuData.inc`** com
  `python -I tools/gen_ps5_menu_data.py`. Textos:
  - pt-BR: `o.to120` = "Completar até 120 FPS", `o.builtin` = "Integrado";
  - en-US: "Fill to 120 FPS" e "Built-in";
  - ajuda do `generation`: "Precisa de uma TV com 120 Hz; o jogo reinicia." / "Needs a 120 Hz display; the game
    restarts.";
  - ajuda do `fgMethod`: "Se o escolhido não puder rodar, o Integrado faz os quadros." / "If the chosen one cannot
    run, Built-in makes the frames."
- [ ] **Passo 4: selo no `ps5_menu.mm`.** É desenhado pelo mesmo caminho dos selos da Resolução interna.
- [ ] **Passo 5: rodar a suíte do menu** (`build/ps5_menu_tests.sh`). Tudo deve dar `all passed`.
- [ ] **Passo 6: commit.**

### Task 4: dependências e build

**Arquivos:**
- Criar: `recomp/ps5/fetch_framegen.sh`, `recomp/third_party/fidelityfx-opticalflow/`
- Modificar: `recomp/Makefile`, `recomp/build/ps5_build_title.sh`

**O que entra:**
- **`fetch_framegen.sh`:**
  - clona MihawkGen e ZeroFG em `.local/deps/framegen/` nos SHAs fixados e para se `git rev-parse HEAD` não bater;
  - sem rede, aceita os diretórios que já existem se o SHA bater;
  - roda `framegen/compile-shaders.sh` do MihawkGen no WSL, que gera `framegen/src/shaders/*.comp.h`.
- **`third_party/fidelityfx-opticalflow/`:**
  - `LICENSE.txt` e `PROVENANCE.md` (SDK v1.1.4, o commit, os arquivos copiados e a origem no Longshot `c359be1e`);
  - os 7 `fsr3_of_*_comp_spv.h` do Longshot `gpu/vk/shaders/`;
  - os headers GPU `include/FidelityFX/gpu/opticalflow/*.h` e `ffx_core*.h`, para consulta das constantes.
- **Makefile, no ramo `PLATFORM=ps5` e no Windows:**
  - `SMM2_FG_MIHAWKGEN := $(if $(wildcard .local/deps/framegen/PS5_MihawkGen/framegen/src/fg_neural.cpp),1)`;
  - o mesmo para o ZeroFG (`ZeroFG/src/zerofg.cc`);
  - FFX OF sempre (está em third_party).
- **Objetos de cada dependência presente:**
  - MihawkGen: `$(B)/fg/mihawkgen_{fg_common,fg_vulkan,fg_neural,fg_splat}.o`, com
    `$(CXXFLAGS) -std=c++20 -include volk.h -I<MihawkGen>/framegen/include -I<MihawkGen>/framegen/src`;
  - ZeroFG: `$(B)/fg/zerofg_{zerofg,df_context,rc7_context,hud_layer}.o`, com
    `-std=c++20 -include volk.h -I<ZeroFG>/include -I<ZeroFG>/src -I<ZeroFG>/shaders/prebuilt/rc3`;
  - eles entram em `ps5-runtime-objects`;
  - `fg_ext.cpp` e `fg_*.cpp` recebem `-DSMM2_FG_MIHAWKGEN=1` / `-DSMM2_FG_ZEROFG=1` / `-DSMM2_FG_FFX_OF=1`.
- **`ps5_build_title.sh`:** depois do build, copia `network.fgw` para `dist/PPSA99015/framegen/` quando o
  MihawkGen existir.

- [ ] **Passo 1:** `bash ps5/fetch_framegen.sh` duas vezes. A segunda passa sem rede, só com a checagem dos SHAs.
- [ ] **Passo 2:** `make TARGET=ps5-x86_64 GAME=smm2 ... ps5-runtime-objects` compila os objetos novos sem erro (a
  linha do `ps5_build_title.sh`). Se aparecer um erro de exceções ou RTTI no ZeroFG, use `-fno-exceptions` só se a
  biblioteca não usar `try`; senão, `-fexceptions` só nesses objetos, e registre a escolha no `PROVENANCE`.
- [ ] **Passo 3:** com `.local/deps/framegen` renomeado temporariamente, `ps5-runtime-objects` ainda compila, sem
  objetos de MihawkGen e ZeroFG.
- [ ] **Passo 4: commit** do script, do third_party, do Makefile e do build.

### Task 5: fachada `fg_ext` e apresentação

**Arquivos:**
- Criar: `recomp/runtime/nvn/vulkan/fg_ext.h`, `recomp/runtime/nvn/vulkan/fg_ext.cpp`
- Modificar:
  - `recomp/runtime/nvn/vulkan/exec.c`: `FG_OUT` no enum de `post_image`, com `VK_IMAGE_USAGE_STORAGE_BIT` só nessa
    imagem; e `vk_framegen_out(w,h)`;
  - `recomp/runtime/nvn/vulkan/device.c`: `backend_present`; os features
    `shaderStorageImageExtendedFormats`/`WriteWithoutFormat` pedidos quando o dispositivo tem;
    `int framegen_by_active(void)`;
- Teste: criar `recomp/tools/test_fg_ext.cpp` (no host, com volk e o Vulkan do Windows)

**Interfaces produzidas** (C, `fg_ext.h`):
```c
typedef enum { FGX_READY, FGX_UNAVAILABLE, FGX_FAILED } FgxStatus;
typedef struct { VkInstance inst; VkPhysicalDevice phys; VkDevice dev; uint32_t qfam;
                 PFN_vkGetInstanceProcAddr gipa; bool storage_ext_formats; } FgxDevice;
typedef struct { VkImage image; VkImageView view; VkFormat format; uint32_t w, h;
                 VkImageUsageFlags usage; VkImageLayout layout; uint64_t seq; } FgxImage;  // seq: real frame number, 0 unknown
bool      fgx_built(int by);  // compiled in (builtin: false; the facade is only for the external ones)
FgxStatus fgx_prepare(int by, const FgxDevice *d, uint32_t w, uint32_t h, char *why, size_t n);  // idempotent per size
FgxStatus fgx_record(int by, VkCommandBuffer cb, uint32_t slot, const FgxImage *prev, const FgxImage *cur,
                     float t, const FgxImage *out, char *why, size_t n);
void      fgx_reset(int by);        // history gone (switch, cut, gap)
void      fgx_release(int by);      // destroys the context (caller made sure its work is done)
void      fgx_release_all(void);
// tests only: a generator that copies prev (FGX_TEST_COPY) or fails at record (FGX_TEST_FAIL)
#ifdef FGX_TESTING
enum { FGX_TEST_COPY = 100, FGX_TEST_FAIL = 101 };
#endif
```

**Contrato do chamador:**
- `prev` e `cur` em `SHADER_READ_ONLY_OPTIMAL`, `out` em `GENERAL`, com as escritas anteriores visíveis ao compute.
- Depois, a escrita de `out` precisa ficar visível ao fragment shader.
- Slot = índice do quadro em voo (0..`FRAMES`-1, `FRAMES` = 3 em `device.c`).

**`backend_present`, no ramo `fg_gen && cur_frame.ok`:**
1. `by = fg_by_pick(&g_fgby, g_settings.frame_gen_by)`. Se `fg_by_take_reset` der true, chama `fgx_reset` em todos e
   força `reset` no Integrado.
2. Com `by != BUILTIN`, antes do `vk_frame_begin`, chama `vk_frame_suspend`, monta o `FgxDevice` a partir de
   `g_vk` e roda `fgx_prepare`.
   - **READY:** faz as barreiras (A e B de GENERAL para SHADER_READ_ONLY_OPTIMAL, `out` para GENERAL) e o
     `fgx_record`.
     - Com READY, faz a barreira de compute para fragment e devolve A e B a GENERAL. A janela recebe
       `vk_present_copy(out)` e o `menu_render`.
     - Com FAILED, segue como na falha de preparação abaixo.
   - **UNAVAILABLE ou FAILED:** `fg_by_refuse`; se for a primeira vez, loga
     `[framegen] <nome> unavailable: <motivo>; Built-in makes the frames`. Esse intermediário é do Integrado.
3. O Integrado segue o caminho de hoje.
4. `g_fg_active` guarda quem fez o último intermediário.
5. Ao mudar o tamanho de `fgc`: `fg_by_clear_refusals` e `fgx_release_all`, depois de esperar as fences dos
   quadros em voo pelo mecanismo que `recreate_swapchain` já usa.

- [ ] **Passo 1: escrever `test_fg_ext.cpp`.**
  - Usa volk, cria instância e dispositivo no Vulkan do PC, e duas imagens RGBA8 256×256: um padrão xadrez
    texturizado em A, e B igual a A deslocado 16 px para a direita. Grava e espera numa fence.
  - Com `FGX_TEST_COPY`, prepara e grava, e a leitura mostra `out == A`.
  - Com `FGX_TEST_FAIL`, `fgx_record` devolve `FGX_FAILED` com motivo.
  - Com `fgx_prepare` de 256×256 e depois 128×128, o contexto de teste conta duas criações.
  - **Utilitários de deslocamento** para as Tarefas 6-8: `int measure_shift_x(const uint8_t *img, const uint8_t *ref,
    int w, int h)` e `measure_shift_y` com a mesma assinatura. Cada um faz uma correlação em ±24 px na faixa central e
    devolve o deslocamento de `img` em relação a `ref`. A cena de teste também gera B com deslocamento vertical, e A
    igual a B para o caso estático.
  - Saída final: `all passed`. Sem dispositivo Vulkan no host, imprime `skipped: no Vulkan device` e sai com 0.
- [ ] **Passo 2: rodar e ver falhar.**
- [ ] **Passo 3: implementar `fg_ext.cpp`** (despacho por `by`; os casos de MihawkGen, ZeroFG, FFX OF e MAKO
  devolvem `FGX_UNAVAILABLE`, "not built", até as Tarefas 6-9), o `FG_OUT` em `exec.c` e a integração em
  `device.c`.
- [ ] **Passo 4: rodar `test_fg_ext` e a suíte do menu.** Devem dar `all passed`. Compile também os objetos do PS5
  (`ps5-runtime-objects`).
- [ ] **Passo 5: commit.**

### Task 6: MihawkGen

**Arquivos:** criar `recomp/runtime/nvn/vulkan/fg_mihawkgen.cpp`; modificar `fg_ext.cpp` (despacho) e
`tools/test_fg_ext.cpp`.

**Interfaces:**
- Consome: `framegen.h` do MihawkGen (`fg_context_create`, `fg_context_load_network`, `fg_record_generate`,
  `fg_context_destroy`).
- Produz: os casos `FG_BY_MIHAWKGEN` da fachada.

**Detalhes:**
- `prepare` lê a rede inteira, nesta ordem:
  1. `getenv("SMM2_FG_MIHAWKGEN_NET")`;
  2. `/app0/framegen/network.fgw` no PS5;
  3. `.local/deps/framegen/PS5_MihawkGen/framegen/models/network.fgw` no host.
- Arquivo ausente: UNAVAILABLE, "network.fgw not found at <path>".
- Contexto: `fg_context_create({dev, phys, w, h, slots = 3, VK_FORMAT_R8G8B8A8_UNORM, 0, 0})` seguido de
  `fg_context_load_network`. Uma falha devolve FAILED com o `error` da biblioteca.
- `record`: `fg_frame_pair{prev, cur, prev, cur, cur, t}` (depth e motion preenchidos com views de cor, que o NEURAL
  não lê) e `fg_record_generate(ctx, cb, slot, FG_METHOD_NEURAL, &pair, out->view)`.
- O log da primeira preparação: `[framegen] MihawkGen: WxH, N bytes of weights`.

- [ ] **Passo 1: teste em `test_fg_ext.cpp`** (só com `SMM2_FG_MIHAWKGEN`). O par 16 px dá um intermediário com
  `measure_shift_x(out, A)` entre 6 e 10. Repetir com o deslocamento vertical (`measure_shift_y`, mesma regra), o
  inverso (−16 dá de −10 a −6) e a imagem estática (0 ± 1). Sem a rede, o resultado é UNAVAILABLE com o caminho no
  motivo.
- [ ] **Passo 2: rodar e ver falhar** ("not built").
- [ ] **Passo 3: implementar.**
- [ ] **Passo 4: rodar.** Deve dar `all passed`, ou `skipped` sem GPU.
- [ ] **Passo 5: commit.**

### Task 7: ZeroFG

**Arquivos:** criar `recomp/runtime/nvn/vulkan/fg_zerofg.cpp`; modificar `fg_ext.cpp` e `tools/test_fg_ext.cpp`.

**Detalhes:**
- **Criação:**
  - `CreateInfo{ {inst, phys, dev, gipa, nullptr}, Mode::kZero, Backend::kAuto, caps, frame_context_count = 3 }`,
    com `caps` preenchido a partir do dispositivo criado (`backend_capabilities.h`): `storage_ext_formats` e
    `synchronization2`, que o `device.c` liga;
  - `Resize(w, h, R8G8B8A8_UNORM, R8G8B8A8_UNORM)`.
- **`zerofg::Image` de cada entrada e da saída:**
  - `layout` vem do `FgxImage`;
  - `usage` real: as imagens do jogo são SAMPLED|COLOR_ATTACHMENT|TRANSFER_SRC; o `FG_OUT` acrescenta STORAGE;
  - `creation_facts_known = true` só para imagens criadas por `post_image`, cujos fatos são conhecidos;
  - `sequence = seq`, o número do quadro real.
- **Gravação:** `Interpolate(cb, slot, prev, cur, t, out)`, com `Status` mapeado: `kUnsupported` vira UNAVAILABLE e
  o resto vira FAILED.
- O log da primeira vez registra o backend escolhido (Compat ou Modern), se a biblioteca o expõe; senão, "auto".

- [ ] **Passo 1: teste** com as mesmas quatro asserções de deslocamento da Tarefa 6, para o ZeroFG.
- [ ] **Passo 2: rodar e ver falhar.**
- [ ] **Passo 3: implementar.**
- [ ] **Passo 4: rodar.**
- [ ] **Passo 5: commit.**

### Task 8: FidelityFX Optical Flow e interpolação própria

**Arquivos:**
- Criar:
  - `recomp/runtime/nvn/vulkan/fg_ffx_of.cpp`, com os passes, os recursos e as constantes portados do Longshot
    `vk_fsr3fi.cpp`, só a parte `of_*`;
  - `recomp/runtime/nvn/vulkan/shaders/fg_of_interp.comp` e o `fg_of_interp_comp_spv.h` gerado por
    `glslangValidator -V --target-env vulkan1.3 --vn FG_OF_INTERP_COMP_SPV`.
- Modificar: `fg_ext.cpp` e `tools/test_fg_ext.cpp`.

**Detalhes:**
- **Optical Flow:**
  - um dispatch dos 7 passes por quadro real (`prepare_luma`, `luminance_pyramid`, `generate_scd_histogram`,
    `compute_scd_divergence`, `compute_optical_flow_v5`, `filter_optical_flow_v5`, `scale_optical_flow_v5`), com 7
    níveis e blocos de 8×8;
  - saída `R16G16_SINT` por bloco de 8×8 e SCD `R32_UINT` 3×1;
  - o histórico de luminância do SDK fica no contexto; o primeiro quadro, e o primeiro depois de `fgx_reset`, só
    aquece;
  - as ordens e os bindings vêm do arquivo do Longshot, não se derivam de novo.
- **`fg_of_interp.comp`** (8×8 threads, um pixel cada):
  - entradas: A e B amostrados, os vetores com `texelFetch` inteiro e o SCD;
  - push `{float t; uint w, h; float vec_scale}`;
  - o sinal e a escala dos vetores são os medidos no Passo 1;
  - para o pixel p: `v` = vetor do bloco, interpolado bilinearmente entre os 4 blocos vizinhos, mas só entre os que
    diferem menos de 2 px do bloco central, para respeitar as bordas de movimento;
  - `a = A(p − t·v)` e `b = B(p + (1−t)·v)`;
  - confiança `c = exp(−|a−b|²·k)` com `k = 8`;
  - saída `mix(a, b, t)` com peso c, mais `(1−c)` vezes o real mais próximo no tempo (A se t ≤ 0,5);
  - coordenada fora da imagem: usa o real válido;
  - SCD indicando corte: saída = B, contada como repetição no log a cada 600 quadros (`[framegen] ffx_of: N cuts
    repeated`).
- **Barreiras:** escritas do SDK para leituras do interpolador, entre cada passe, com
  `vkCmdPipelineBarrier2` compute→compute.

- [ ] **Passo 1: teste de vetores**, antes de sintetizar. Em `test_fg_ext.cpp`:
  - grava só o Optical Flow do par +8, −8 e +16 px nos dois eixos e lê os vetores depois da fence;
  - a mediana dos blocos internos é proporcional ao deslocamento (registre o sinal e a unidade num comentário no
    `fg_ffx_of.cpp`);
  - a imagem estática dá mediana 0;
  - um corte (B totalmente diferente) acende o SCD.
- [ ] **Passo 2: teste do intermediário**, com as mesmas quatro asserções da Tarefa 6. Num corte, a saída é igual a B.
- [ ] **Passo 3: rodar e ver falhar.**
- [ ] **Passo 4: implementar.**
- [ ] **Passo 5: rodar.**
- [ ] **Passo 6: commit**, com o `PROVENANCE` atualizado.

### Task 9: MAKO FG (carregador e validador)

**Arquivos:** criar `recomp/runtime/nvn/vulkan/fg_mako.c`, `recomp/runtime/nvn/vulkan/fg_mako.h` e
`recomp/tools/test_fg_mako.c`; modificar `fg_ext.cpp`.

**Interfaces:**
```c
typedef struct { char version[32]; uint64_t sizes[4]; bool ok; char why[192]; } MakoPackage;
bool mako_validate(const char *root, MakoPackage *out);  // root: the package directory
```

**Validação:**
- `MANIFEST.json` existe e é JSON com `version` e `files`.
- Os quatro arquivos `model/weights.bin`, `model/ops.spv`, `model/transport.spv` e `model/mixture.spv` constam no
  manifesto com `sha256` e `size`.
- Cada arquivo existe, tem o tamanho exato e no máximo 64 MiB, e o SHA-256 confere. O SHA-256 vem do mbedTLS, que já
  está no build.
- Nenhum caminho contém `..` nem começa com `/`.
- Cada `.spv` começa com o número mágico `0x07230203`.

**Comportamento na fachada:**
- Pacote ausente: UNAVAILABLE, "MAKO FG package not found in /app0/framegen/mako".
- Pacote inválido: UNAVAILABLE com o `why` do validador.
- Pacote válido: UNAVAILABLE, "MAKO FG V<version> validated; its pass order and bindings are not published (the
  runtime is closed), so no pass runs". O log dá a atribuição "MAKO FG by Eugenio Segala, CC BY-NC 4.0".
- Nenhum dispatch nunca.

- [ ] **Passo 1: `test_fg_mako.c`.** O teste monta pacotes falsos num diretório temporário: um válido, um truncado,
  um com hash errado, um com versão misturada (manifesto V1.30 e arquivo de outro), um com caminho `../x` e um com
  `.spv` sem o número mágico. Só o válido dá `ok`, e cada inválido traz no `why` o nome do arquivo e o problema.
- [ ] **Passo 2: rodar e ver falhar.**
- [ ] **Passo 3: implementar.**
- [ ] **Passo 4: rodar.**
- [ ] **Passo 5: commit.**

### Task 10: build do título, envio e teste no console

**Arquivos:**
- Modificar (fora do Git): `~/SMM2-Template-smm2/ps5/CMakeLists.txt`. Acrescentar `rt/nvn/framegen_by.o`,
  `rt/nvn/vulkan/fg_ext.o`, `fg_mihawkgen.o`, `fg_zerofg.o`, `fg_ffx_of.o`, `fg_mako.o` e os objetos de
  `$(B)/fg/`, ao lado de `rt/nvn/framegen.o`.
- Criar: `recomp/ps5/deploy_files.py`, que envia por FTP uma lista de arquivos locais para caminhos sob
  `/data/homebrew/PPSA99015/` (cria as pastas com `MKD`, faz `STOR` e confere o `SIZE`).

- [ ] **Passo 1:** recompilar o SDL (`ps5/build_sdl.sh`), por causa do `sdl_video.c`, e depois o título
  (`build/ps5_build_title.sh`).
- [ ] **Passo 2: conferir o executável.**
  - `strings` nele mostra `[framegen] MihawkGen`, `ZeroFG`, `ffx_of` e `MAKO FG by Eugenio Segala`;
  - o fim da imagem está abaixo de `0xF000000` (mesmo comando do plano de resolução).
- [ ] **Passo 3: rodar a suíte inteira do host**, a do menu e os testes das Tarefas 1, 2, 5, 6, 7, 8 e 9. Tudo deve
  dar `all passed` ou `skipped` sem GPU.
- [ ] **Passo 4: enviar.**
  - Confirmar PID 0 com `ps5_foreground_app`.
  - `deploy_eboot.py --label before-framegen`, rodado do Windows.
  - `deploy_files.py` com `dist/PPSA99015/framegen/network.fgw` para `framegen/network.fgw`.
- [ ] **Passo 5: roteiro de teste no console**, passado ao dono. Perguntar antes se a TV recebe 120 Hz.
  1. Ligar "Completar até 120 FPS" e reiniciar. O klog mostra `[ps5] output ... at 119880 mHz`, ou o motivo dos
     59,94 Hz.
  2. Escolher cada gerador. O selo e o log mostram quem faz os quadros. O MAKO mostra Integrado, com o motivo no log.
  3. Fazer 20 trocas de gerador sem travar.
  4. Apagar `framegen/network.fgw` pelo FTP: o MihawkGen cai no Integrado com o motivo. Depois, enviar o arquivo de
     novo.
- [ ] **Passo 6: commit** do script de envio e de qualquer ajuste. Registrar no fim deste plano o que foi validado
  no host, no build cruzado e no console, separadamente.

## Validação (2026-12-16)

**No host** (RTX 3060 Laptop, Vulkan por volk; `.superpowers/sdd/2026-12-16-ps5-framegen/t.sh`): suíte inteira em
`all passed`.
- Menu: `mods`, `settings`, `gen`, `nofig`, `full`, `cursor` (125 verificações) e `pad`.
- `framegen_by`, `display_mode`, `fg_mako` (um pacote inteiro e oito quebrados) e `fg_ext`.
- `fg_ext` cobre a fachada (cópia, falha, "não incluído") e os geradores:
  - MihawkGen, ZeroFG e FidelityFX Optical Flow levam movimentos de 16 px a 8 px no quadro intermediário;
  - a imagem parada continua parada;
  - no corte, o Optical Flow devolve o quadro real;
  - o MAKO fica sempre indisponível, com o motivo.

**No build cruzado** (prospero-clang18):
- os objetos do runtime e o título compilam e ligam; o título agora liga também o `sha256` e o `platform_util` do mbedTLS;
- o fim da imagem é `0xE780E78`, abaixo de `0xF000000`, com 8,5 MiB de folga;
- o executável traz as strings `[framegen] MihawkGen`, `ZeroFG`, `ffx_of` e `MAKO FG by Eugenio Segala`.

**No console** (192.168.1.177, firmware 1360):
- `eboot.bin` enviado com `--label before-framegen`; o armazenado tem o tamanho do ELF;
- `framegen/network.fgw` enviado, com 1.757.240 B conferidos byte a byte;
- falta o roteiro do Passo 5, que o dono roda na TV de 120 Hz.
