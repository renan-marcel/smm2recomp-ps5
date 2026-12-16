# Design: geração de quadros no PS5 (MihawkGen, ZeroFG, FidelityFX Optical Flow, MAKO FG)

## Intenção

O SMM2 no PS5 roda a 60 FPS. O dono quer quadros intermediários para ver o jogo a 120 Hz e poder comparar
geradores pelo menu do PS5. Os geradores vêm de seis documentos:
- `01-ZeroFG-PS5-Vulkan.md`, `02-MAKO-FG-PS5-Vulkan.md` e `03-FidelityFX-Optical-Flow-PS5-Vulkan.md` (Downloads);
- `ps5-mihawkgen-implementacao.md` e `ps5-upscaler-framegen-reference.md` (Longshot Plus);
- `PS5_FSR4.md`, que é um upscaler e fica de fora.

A implementação é um gerador por vez, com o envio ao console no fim do último.

## O que existe hoje

- **Geração de quadros própria do SMM2, em Vulkan** (o "Integrado"), usada no Windows e no Android:
  - `runtime/nvn/framegen.{h,c}` decide, por quadro real, se um intermediário é feito. A regra exige um intervalo de
    12 a 22 ms e uma tela de 100 Hz ou mais.
  - `vulkan/exec.c` `vk_framegen_encode` grava os passes (fragment shaders de `framegen_src.c`).
  - `vulkan/device.c` `backend_present` apresenta o intermediário e depois o real, meio período depois.
- **Menu do PS5:** os cartões "Geração de quadros" (`generation`), "Gerador" (`fgMethod`) e "Múltiplo"
  (`multiple`) existem só como protótipo, sem bind.
- **120 Hz:** o título declara 120 Hz (`attribute3 = 0x80040`). O driver só configura 119,88 Hz se a saída atual do
  console aceitar (`wsi_common_videoout.c`). Hoje `sdl_video.c` pede sempre o modo mais próximo de 60 Hz
  (`PS_TARGET_REFRESH_MILLIHERTZ`).

## Objetivos

1. **Saída em 120 Hz quando a geração de quadros estiver ligada.**
   - O cartão "Geração de quadros" ganha bind e reinicia o jogo ao mudar.
   - Ligado, `sdl_video.c` pede o modo de 119,88 Hz. Se o console não oferecer, a saída fica em 59,94 Hz, a regra
     do `framegen.c` mantém a geração desligada e o log diz o motivo.
2. **Seletor "Gerador" ao vivo**, com cinco opções: Integrado, MihawkGen, ZeroFG, FidelityFX Optical Flow e MAKO FG.
   - Um gerador por vez; o Integrado é o padrão.
   - A troca vale no quadro seguinte, sem reiniciar.
   - Um gerador que não puder rodar (arquivos ausentes, falha de criação, recurso do driver ausente) cede ao
     Integrado. O motivo vai para o log uma vez e o menu mostra qual gerador está de fato fazendo os quadros.
3. **Os quatro geradores implementados e enviados ao console**, na ordem MihawkGen, ZeroFG, Optical Flow e MAKO.

## Fora do escopo e o que não se quer

- **FSR 3.1 Frame Generation:** precisa de profundidade e vetores de movimento do jogo, que o SMM2 não fornece. Sai
  da lista do cartão.
- **Lossless Scaling:** depende de um `Lossless.dll` do jogador. Não está na lista do dono.
- **FSR 4:** é upscaler.
- **3× ou mais:** o SMM2 é 60 → 120, então só existe 2×. O cartão "Múltiplo" continua como Prévia.
- **Nunca rotular como gerador** um fallback, uma mistura linear ou um stub.
- **Nunca fazer o jogo dar um passo extra de lógica ou de entrada.** Um quadro sintético nunca entra no histórico.
- **Não aumentar a imagem sem necessidade.** Faltam cerca de 26 MB até o limite `0xF000000`. Pesos e modelos ficam
  em arquivos em `/app0/framegen/`, fora do executável.

## Restrições

- **Projeto GPL-3.0. Licenças dos geradores:**
  - MihawkGen: GPL-3.0-or-later.
  - ZeroFG: Apache-2.0 OR GPL-2.0-or-later (usado aqui sob Apache-2.0).
  - FidelityFX SDK: MIT.
  - Longshot: GPL-3.0.

  Os avisos de licença acompanham o código importado.
- **MAKO FG:** os pesos e shaders são CC BY-NC 4.0, e o runtime e o código-fonte são fechados (só há binários
  Linux e macOS). O documento do MAKO proíbe adaptar o binário ou inventar a semântica de um passe. Por isso, o que
  se pode entregar no PS5 é:
  - o carregador e o validador do pacote fornecido pelo jogador (`MANIFEST.json`, SHA-256, `weights.bin`,
    `ops.spv`, `transport.spv`, `mixture.spv`);
  - a integração com o seletor;
  - o estado `unsupported`, com o motivo exato, antes de qualquer dispatch.

  Nada do MAKO entra no repositório nem na imagem. Isso foi verificado no model card V1.30 ("the source code is not
  published"; o Spectral Edge é um shader compilado do runtime).
- **Vulkan no título:** usa o volk (`VK_NO_PROTOTYPES`), RADV 1.4, C++17 no Makefile e C++20 disponível no
  prospero-clang18.
  - O MihawkGen foi escrito para isso: é compilado com `-include volk.h`.
  - O ZeroFG resolve as funções pelo `vkGetInstanceProcAddr` que recebe, aqui o do volk.
- **Template do título** (`~/SMM2-Template-smm2`, fora do Git): lista os objetos do runtime um a um. Cada objeto
  novo precisa entrar nessa lista.

## Abordagem escolhida

Tudo dentro do título do SMM2, aproveitando o módulo de geração de quadros que já existe. Os prompts dos Downloads
pediam um programa de teste no repositório PS5_Vulkan, sem envio ao console; o dono quer o resultado no console.
Alternativas descartadas:
- **Programa de teste separado no PS5_Vulkan:** não chega ao jogo.
- **Interceptar `vkQueuePresentKHR`:** os prompts proíbem e o apresentador já é nosso.

## Como funciona

**Escolha do gerador** (`runtime/nvn/framegen_by.{h,c}`, C puro, testável no PC):
- `enum { FG_BY_BUILTIN, FG_BY_MIHAWKGEN, FG_BY_ZEROFG, FG_BY_FFX_OF, FG_BY_MAKO }`.
- Chave do ini: `frame_gen_by = builtin|mihawkgen|zerofg|ffx_of|mako`. Um valor desconhecido vira `builtin`.
- Ordem de fallback: o escolhido e, se ele não rodar, o Integrado.
- Guarda o motivo da última recusa de cada gerador.

**Fachada dos geradores externos** (`runtime/nvn/vulkan/fg_ext.{h,cpp}`, API em C):
- `fgx_prepare(by, w, h)`: cria ou recria o contexto do gerador no tamanho do quadro. Devolve pronto, indisponível
  (com motivo) ou falha.
- `fgx_record(by, cb, slot, prev, cur, t, out)`: grava o trabalho e devolve um estado explícito.
- `fgx_release(by)` e `fgx_release_all()`: liberam o contexto do gerador, ou de todos, ao trocar de gerador, mudar
  de tamanho ou desligar.
- Um arquivo por gerador: `fg_mihawkgen.cpp`, `fg_zerofg.cpp`, `fg_ffx_of.cpp` (com o shader de interpolação
  próprio) e `fg_mako.cpp`.
- Cada um é compilado só se a dependência foi baixada (`SMM2_FG_MIHAWKGEN`, `SMM2_FG_ZEROFG`, `SMM2_FG_FFX_OF`).
  Sem nenhuma, nada de geração externa é compilado nem alocado.

**Apresentação** (`device.c` `backend_present`, no lugar de `vk_framegen_encode` quando o gerador escolhido estiver
pronto):
1. Fora de qualquer renderização, as duas imagens do jogo (`vk_framegen_image(fg_k ^ 1)` = A, `fg_k` = B, RGBA8)
   passam a `SHADER_READ_ONLY_OPTIMAL`, e a imagem de saída (`FG_OUT`, RGBA8, storage + sampled) a `GENERAL`.
2. `fgx_record` grava o intermediário em t = 0,5.
3. Uma barreira torna a escrita visível ao fragment shader, e as entradas voltam a `GENERAL`.
4. A imagem da janela é adquirida e recebe `vk_present_copy(FG_OUT)` e o menu. O resto segue o caminho do
   Integrado: o real meio período depois, pelo `framegen_real_present_at`.
5. **Slots:** um por quadro em voo do renderizador. Um slot só volta a ser usado depois que a submissão anterior
   dele terminou; o renderizador já espera essa fence.
6. **Histórico:** é invalidado (reset) na troca de gerador, na mudança de tamanho e onde o Integrado já faz isso.
   Os casos são `framegen_step`: atraso acima do intervalo, jogo parado (held) e quadro escondido.
7. **Falha ao gravar:** aquele intermediário vira o do Integrado e o gerador é marcado indisponível, com o motivo.
   Nunca se apresenta uma saída escrita pela metade.

**Os geradores:**
- **MihawkGen** (`mihawk-99/PS5_MihawkGen` em `c57232a9`):
  - `fg_vulkan`, `fg_neural`, `fg_common` e `fg_splat`, compilados com `-include volk.h`; os headers SPIR-V são
    gerados pelo `compile-shaders.sh`.
  - `FG_METHOD_NEURAL` com rede `network.fgw` (1,7 MB). O build copia a rede para
    `dist/PPSA99015/framegen/network.fgw`, e o título a lê em `/app0/framegen/network.fgw`.
- **ZeroFG** (`ZeroFGLabs/ZeroFG` v1.3.0 = `1e4b887c`):
  - a biblioteca estática (`zerofg.cc`, `df_context.cc`, `rc7_context.cc`, `hud_layer.cc`) com o SPIR-V que ela
    traz pronto;
  - `Mode::kZero`, `Backend::kAuto` e 3 contextos;
  - as capacidades vêm do dispositivo de fato criado.
- **FidelityFX Optical Flow + interpolação própria:**
  - Os 7 passes do Optical Flow do SDK v1.1.4 (MIT), com a ordem, os bindings e as constantes do Longshot
    `vk_fsr3fi.cpp` (GPL-3.0). O SPIR-V é gerado no host a partir do GLSL do SDK.
  - Por fim, um compute shader nosso: lê A, B, os vetores (`R16G16_SINT`, blocos de 8×8) e o SCD; faz a
    compensação de movimento em t = 0,5, com confiança por erro fotométrico; num corte de cena, repete o real.
- **MAKO FG:** carregador e validador do pacote em `/app0/framegen/mako/`, e o estado `unsupported` com o motivo,
  conforme a restrição acima.

**Menu e configurações:**
- `generation`: opções Desligada e "Completar até 120 FPS", bind `frame_gen` (off / 120), reinicia o jogo. As
  opções "até 60" e "fixo" saem, porque o SMM2 já roda a 60.
- `fgMethod`: as cinco opções acima, bind `frame_gen_by`, efeito na hora. O selo mostra o gerador que está
  fazendo os quadros quando ele difere do escolhido.
- Textos em pt-BR e en-US.

**Dependências:**
- `ps5/fetch_framegen.sh` baixa MihawkGen e ZeroFG em `.local/deps/framegen/` nos commits fixados e confere os
  SHAs. Funciona offline se o diretório já existir.
- Os shaders do Optical Flow vêm de uma cópia do SDK feita pelo mesmo script.

## Testes

- **No PC (C, sem GPU):**
  - `framegen_by`: parse e gravação no ini, fallback, motivo, bind do menu.
  - Sequência 2×: A → I(A,B) → B → I(B,C) → C, cinco saídas para três reais, e sem I(B,C) com um corte antes de C.
  - Validador do MAKO com pacotes de teste próprios: truncado, hash errado, versão misturada, caminho que escapa da
    raiz.
- **No PC com Vulkan, se o host tiver GPU:** padrão texturizado deslocado 16 px entre A e B. O intermediário de cada
  gerador deve deslocar cerca de 8 px (horizontal, vertical, inverso e estático). Do contrário, esse teste vai para o
  console.
- **No console:**
  1. log de 119,88 Hz;
  2. cada gerador escolhido pelo menu aparece no log como o que faz os quadros;
  3. 20 trocas de gerador sem travar;
  4. o fallback ao remover `network.fgw`;
  5. a imagem abaixo de `0xF000000`.

## Deixado para quem implementa

- O nome e o desenho do selo de status no menu.
- Os números de slot e contexto por gerador.
- O formato do log por gerador.
- Se o teste com GPU roda no Windows ou só no console.
