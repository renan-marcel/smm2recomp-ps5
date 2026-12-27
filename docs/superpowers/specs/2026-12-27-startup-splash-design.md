# Splash de abertura "Gangue do Machado by Recapix"

Tela de 5 s mostrada uma vez, antes do jogo: fundo `#FFCE0D`, logo original centralizado, som tocado uma vez.

## Arquitetura

| Arquivo | Papel |
|---|---|
| `recomp/runtime/splash.{h,c}` | Regras puras: tempos e estados, posição do logo, redução da imagem, corte e fade do som. Sem SDL nem Vulkan, testável no PC. |
| `recomp/runtime/nvn/vulkan/splash_screen.{h,c}` | A tela: carrega, desenha, toca, libera. `splash_screen_run()` é a única entrada. |
| `recomp/runtime/nvn/vulkan/shaders/splash.{vert,frag}` e `splash_*_spv.h` | Shaders e o SPIR-V já compilado (nada é compilado na abertura). |
| `recomp/runtime/nvn/vulkan/device.c`, `ui_prepare_ps5_startup()` | Chama a splash no PS5. |
| `recomp/ps5/link_title.sh` | Copia os originais para o pacote. |
| template `ps5/CMakeLists.txt` | Inclui `rt/splash.o` e `rt/nvn/vulkan/splash_screen.o` no título. |

## Fluxo

1. `ui_prepare_ps5_startup()` abre janela e Vulkan e inicia a thread que prepara o jogo (RomFS, shaders, pipelines).
2. A splash carrega logo, pipeline e som. Esse tempo não conta nos 5 s.
3. O relógio (monotônico) e o som começam quando o primeiro quadro é entregue. Ele tem só o fundo.
4. Estados: `UNINITIALIZED → LOADING → READY → FADE_IN → DISPLAYING → FADE_OUT → COMPLETED`, ou `FAILED`.
5. Os recursos são liberados e o fluxo anterior segue: a barra de progresso, se ainda houver preparo, e o jogo.

`SDL_EVENT_QUIT` libera tudo e encerra. Ao voltar de uma suspensão, o relógio pode já ter passado de 5 s; a splash termina.

## Assets

Os originais ficam em `docs/Splashscreen/` (`logo.png`, `splash.wav.wav`) e não são alterados. O pacote os leva para
`assets/splash/logo.png` e `assets/splash/splash.wav`, lidos pela raiz de dados (`rt_data_file`).

**Trocar:** substitua os dois arquivos com os mesmos nomes e gere o título. PNG RGBA de até 5 MiB (limite de
`scripts/check_no_proprietary.py`); WAV de qualquer taxa que o `SDL_LoadWAV` aceite. Só a parte visível do PNG conta para o tamanho e o centro.

**Desligar:** `.enabled = false` em `splash_config_default()`; num pacote pronto, apague `assets/splash/logo.png`.

## Configuração (`SplashConfig`)

`enabled` true, `allow_skip` false, `duration` 5,0 s, `fade_in` e `fade_out` 0,6 s (SmoothStep), `audio_fade_out` 0,25 s,
`logo_max_height` 60 %, `logo_max_width` 80 %, `audio_volume` 1,0, `background` 255, 206, 13.

## Vulkan

- Mesmo dispositivo, fila, swapchain e funções de quadro do runtime. Um pipeline, um descriptor, uma textura, um quad.
- Swapchain UNORM: os bytes escritos são os mostrados, sem conversão de gama. Com HDR10, o desenho cai na camada SDR.
- Os pixels invisíveis do PNG são cinza (média 131, 128, 122); filtrá-los direto criaria um halo. A CPU reduz a imagem
  com peso pelo alfa, já no tamanho exato em pixels, e a GPU copia 1:1. Por isso não há mipmaps.
- Alfa direto: `SRC_ALPHA`, `ONE_MINUS_SRC_ALPHA`. A opacidade vai por push constant.
- A liberação espera só a última submissão da splash (`vk_wait_seq`), sem `vkDeviceWaitIdle`.
- O ritmo vem do V-Sync; em mailbox, uma espera de até 90 % do período evita girar em vazio.

## Áudio

`SDL_AudioStream` sobre o driver AudioOut do projeto, que converte para 48 kHz. O aparelho é aberto antes do primeiro quadro, com o som
inteiro na fila e pausado; o início é só um `resume`. Som de 5 s ou mais é cortado em 5 s com fade de 250 ms; mais curto toca
inteiro. A saída é fechada antes de o jogo abrir a dele.

## Falhas

Sem logo, ou com textura/pipeline recusados: registra e segue para o jogo. Sem som: splash muda. Nenhum quadro em 2 s: segue.
`VK_ERROR_DEVICE_LOST` continua fatal. O log usa o prefixo `[SplashScreen]`.

## Memória

Em 4K: textura 1171×1296 (5,8 MiB) e som em float (1,7 MiB). O PNG decodificado (15,5 MiB) é solto antes do primeiro quadro.

## Testes

- `recomp/tools/test_splash.c`: tempos (24 a 144 Hz), posições, pixels, som. ASan e UBSan.
- `recomp/tools/test_splash_screen.c`: roda a splash real sem janela, no lavapipe, com camadas de validação. Casos `normal`, `noaudio`, `badaudio`, `noimage`,
  `badimage`, `quit`, `noframes`, `skip`; 720p a 4K; 6 a 120 Hz.

Resultados de 2026-12-27: todos passaram, sem mensagem de validação, sem memória da GPU sobrando. O som gravado é igual ao WAV até 4,75 s.

No PS5 (firmware 13.60, saída 4K a 60 Hz), pelo log e por uma gravação da tela:

| Medida | Valor |
|---|---|
| Duração | 5,011 s, 303 quadros, maior intervalo 16,7 ms |
| Carga do logo / Vulkan / som | 186 / 8 / 12 ms |
| Som após o primeiro quadro | 11 ms no log, 12 ms na gravação |
| Som gravado contra o WAV | correlação 0,9999 |
| Cor gravada | 253, 205, 11 (H.264; o código escreve 255, 206, 13) |
| Liberação | 22 ms |

**Não testado no console:** 720p, 1080p, 1440p, 120 Hz, HDR10, sair ou suspender durante a splash, arquivos ausentes ou inválidos.

## Validar no PS5

1. Gere e envie o título (`recomp/ps5/BUILD.md`); confira `assets/splash/` na pasta dele.
2. Abra o jogo e veja fundo, logo, fades e som.
3. Em `smm2-runtime.log`, procure `[SplashScreen] Playback completed` (5,0 s mais até um quadro).
4. Apague `splash.wav`: a tela fica muda. Apague `logo.png`: o jogo abre direto.

## Limites e pendências

- O WAV original começa já com volume (não parte do silêncio); foi mantido assim.
- O centro é o da parte visível. O machado avança mais que o pirulito, então a caveira fica 13 px à direita em 1080p.
- **Visto uma vez:** numa sessão, a cena 3D do Story Mode apareceu sem o azul abaixo de cerca de 49 % da altura (interface normal). Em outra sessão,
  com o mesmo executável e a splash ativa, a mesma cena saiu certa. A causa não é conhecida. Na sessão com defeito os pipelines da cena ainda estavam sendo
  compilados pela primeira vez com o driver novo; na boa, a maior parte já vinha do cache. É só uma pista, não testada.
