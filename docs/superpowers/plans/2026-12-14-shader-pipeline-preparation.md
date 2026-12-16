# Preparação de shaders e pipelines (modelo Longshot) — plano

Referência: `%USERPROFILE%\Desktop\Longshot\PS5_Longshot_Plus\docs\precarregamento-caches-pipelines.md`
(PS5 Longshot Plus, revisão `c359be1e`). Alvo: backend Vulkan do runtime (`recomp/runtime/nvn/vulkan`) no title PS5
`PPSA99015` e no desktop.

## Fluxo atual rastreado

| Etapa | Código |
| --- | --- |
| Censo de shaders na RomFS (BNSH, SARC, Yaz0, zstd) | `nvn/shader_ahead.c` (`shader_ahead_scan`) |
| Compilação adiantada para SPIR-V (`cache/spirv`) | `nvn/vulkan/ahead.c`, `nvn/vulkan/shaders.c` |
| Programa: chave por endereço do código, tradução Maxwell→GLSL, SPIR-V, módulos, layout | `nvn/vulkan/exec.c` `get_program`, `translate_program`, `compile_program` |
| Estado de pipeline gráfica (zerado, por valor, exceto `Prog *`) | `exec.c` `pipe_key` → `PipeKey` |
| Ponto real de criação gráfica | `exec.c` `build_pipeline` (`vkCreateGraphicsPipelines`, `g_vk.pcache`) |
| Ponto real de criação de compute | `exec.c` `build_compute` (`vkCreateComputePipelines`, tamanho local por especialização) |
| `VkPipelineCache` | `device.c` lê `cache/vk_pipelines.bin` sem validar identidade; grava só no `atexit` (no PS5 nunca roda) |
| Cache do driver | RADV do port: `/app0/radv-shader-cache` (Mesa disk cache, `radv_ps5_platform.c`) |
| Primeiro quadro | `device.c` `backend_present` (`total_frames`) |
| Builder PS5 | `recomp/ps5/build_smm2.sh`, `build_game.py` (linhas `progress:`), `Build-PS5.ps1` |

Diferença central em relação a um projeto com shaders próprios: o estado completo (formatos de destino, vértices,
blend, chaves de tradução) só existe em runtime. As receitas são registradas no ponto real de criação e o programa é
identificado pelo **hash do conteúdo** do código (o endereço do guest não é estável).

## Blocos

### P1 — Formato, captura e cache Vulkan persistido (runtime)
- `nvn/vulkan/pipeline_catalog.{h,c}`: sem Vulkan; registros versionados com hash por registro (inválidos descartados
  um a um, cauda truncada ignorada), deduplicação, armazenamento de programas por hash (`programs/<hash>.bin`,
  gravação atômica, verificação ao ler), arquivo do `VkPipelineCache` com cabeçalho próprio + validação do cabeçalho
  Vulkan (`vendorID`, `deviceID`, `pipelineCacheUUID`) e substituição atômica.
- `maxwell_code_size`: o mesmo cálculo de fim de código da tradução (último EXIT + preenchimento).
- `exec.c`: receita gráfica (hashes e tamanhos dos estágios, `ShaderKey` canônicas, `PipeKey` sem ponteiro) e de
  compute (hash, tamanho, tamanho local) gravadas após criação bem-sucedida, com o quadro da primeira ocorrência
  (prioridade: menu e primeira cena primeiro).
- `device.c`: cache em `cache/vk/<vendor>-<device>-<driver>-<uuid>/pipelines.vkcache`, lido com validação; gravado a
  cada lote de compilações novas por uma thread, por substituição atômica.
- Teste de host com fixtures sintéticas: `tools/test_pipeline_catalog.c`, `make test-pipeline-catalog`.

### P2 — Aquecimento no boot
- Worker com concorrência limitada antes do jogo: lê o catálogo, ordena por quadro da primeira ocorrência, reconstrói
  cada programa a partir de `programs/<hash>.bin` com `translate_program`/`compile_program` e cria a pipeline com
  `build_pipeline` (mesma função e mesma chave do jogo), destruindo as temporárias; compute por `build_compute`.
- Checkpoint (`preparation.state`: geração do catálogo, identidade do dispositivo, receitas concluídas) gravado por
  lote; retomada após interrupção; pressão de memória: menos workers e checkpoint (relançamento só se medido).
- Criação sob demanda inalterada (miss fora do catálogo continua funcionando e é registrado).

### P3 — Tela de loading
- Estados reais (lendo catálogo, preparando shaders, preparando pipelines, salvando cache, iniciando o jogo), contagem
  e percentual; janela responsiva (thread de eventos separada do worker); transição só no primeiro quadro do jogo;
  boot quente pula fases concluídas.

### P4 — Job no build
- Após validar os arquivos, censo com os leitores existentes (`shader_ahead_scan`) num utilitário de host: manifesto
  (ID estável, hash, estágio, origem) e SPIR-V pré-traduzido; catálogo semente a partir de receitas trazidas do
  console (`observed.bin`), mesclado de forma determinística. Incremental por hash de entrada + opções + versão do
  formato; progresso no builder; empacotamento espera os artefatos. Tudo derivado do jogo fica local (git-ignored).

### P5 — Verificação e entrega
- Boot frio, quente, cache incompatível, interrupção e retomada; miss fora do catálogo; tempo até o primeiro quadro,
  pico de memória, compilações na primeira cena. Documento `docs/ps5-shader-pipeline-preparation.md`.

## Estado
- O startup PS5 monta `cache/romfs.bin` a partir da árvore local, valida a imagem e conserva até 16 MiB de blocos lidos em RAM. `cache/romfs.source` associa a imagem ao índice e aos metadados da origem. O título tem uma tela de progresso com worker separado da apresentação. A montagem exige espaço para aproximadamente 3,04 GB adicionais nesta instalação.
- O arquivo `cache/cache_smm2.bin` guarda SPIR-V por hash da origem e das opções, com cabeçalho versionado, checksum por registro e índice de offsets em memória. Shaders válidos do formato anterior entram no arquivo conforme são usados. O censo de boot percorre até 128 itens prioritários com uma meta de 10 s por passe. O compile-ahead normal continua completando a cobertura.
- O cache Vulkan no PS5 passa a `cache/vk/<vendor>-<device>-<driver>-<uuid>/pipelines_smm2.bin`. O catálogo `observed.bin` continua sendo a fonte das receitas. Até 64 das primeiras 256 receitas ordenadas pelo primeiro quadro são admitidas por boot, com uma meta de 12 s e reserva de memória direta de 2 GiB. Pipelines temporárias são destruídas. O progresso é salvo com a geração do blob. Receitas que falham duas vezes ficam fora do aquecimento até mudar a geração ou a configuração.
- O primeiro boot sem receitas conhecidas cria o arquivo de cache Vulkan e deixa novas receitas serem registradas durante o jogo. Instalações com `observed.bin` já podem aquecer as receitas no primeiro boot do novo executável. Sem um catálogo gerado por uma rota de cobertura, a fase inicial não pode antecipar todos os estados de desenho de cada level.
- A montagem da imagem e o cache de shaders foram verificados no host. Falta executar a matriz de boot frio, quente, recuperação após interrupção e medição de consumo no PS5. A preparação usa apenas um worker e deixa lotes incompletos para o próximo boot. Relançamento automático dependeria da medição de retenção de memória no console. A geração offline de receitas no builder permanece fora deste fluxo de primeiro boot.
- P1 (2026-12-14): implementado e confirmado no PS5 (log 41: `pipelines.vkcache` carregado 11 KB na 2ª abertura e salvo;
  catálogo reaberto com 2 receitas). Poucas pipelines por execução até agora: medir numa sessão mais longa.
  - `runtime/nvn/vulkan/pipeline_catalog.{h,c}`: `observed.bin` (cabeçalho `SMPC` v1; registros `REC1` com tamanho e
    hash FNV-1a do corpo; inválido descartado sozinho; cauda cortada truncada pelo writer; outra versão → `.old`),
    `programs/<hash>.bin` (gravação atômica, hash verificado ao ler), `pipelines.vkcache` (cabeçalho `SMVK` com
    vendor/device/driver/UUID, tamanho e hash; cabeçalho Vulkan v1 conferido; substituição atômica com `fsync`).
  - `tools/test_pipeline_catalog.c` + `make test-pipeline-catalog`: passa no host (WSL) com fixtures sintéticas.
  - `maxwell_code_size` (`translate.c`, mesmo cálculo de fim de código da tradução, `code_end_words`).
  - `exec.c`: `Prog.code_hash/code_len` (após tradução bem-sucedida, código gravado em `programs/`);
    `GfxRecipe` v1 (chaves canônicas + `PipeKey` com `prog=NULL`) em `build_pipeline`; `CsRecipe` v1 (chave + tamanho
    local) em `build_compute`; `first_frame` = quadros apresentados. `LARECOMP_PIPELINE_RECORD=0` desliga.
  - `device.c`: `vk_pipeline_cache_open/save/note_new`; `cache/vk/<vendor>-<device>-<driver>-<uuid>/pipelines.vkcache`;
    thread grava após 64 pipelines novas ou 10 s com novas pendentes; `VK_INCOMPLETE` tratado;
    `LARECOMP_VK_NO_PCACHE` começa vazio. O antigo `cache/vk_pipelines.bin` não é mais usado.
