# Filtro de Escala, Filtro CRT e HDR10 no jogo (PS5): design

Pedido: o "Prompt 04 · Filtro de Escala, HDR10 e Filtro CRT no PS5_Vulkan", trazido pelo dono para o **smm2recomp** (decisão dele, 2026-12-16): ligar os combos que já existem no menu do PS5 (Gráficos) ao renderer Vulkan do jogo, como foi feito com a Geração de quadros e a Filtragem anisotrópica. O submódulo PS5_Vulkan e o PS5_Mesa não mudam.

## Intenção

Melhorar a imagem final do jogo no PS5 sem mudar o jogo:
- **Filtro de Escala:** uma ampliação mais nítida que a bilinear (Catmull-Rom, Lanczos);
- **Filtro CRT:** um visual de TV de tubo, com três perfis de CRT e um perfil só de linhas de varredura;
- **HDR10:** saída HDR10 quando a plataforma permitir, sempre com retorno seguro ao SDR.

Tudo pelo menu, trocando ao vivo, salvo no `smm2.ini`.

## Como a imagem chega à tela hoje

`backend_present` (`runtime/nvn/vulkan/device.c`) segue estes passos:
1. Pega a imagem do jogo `b`: RGBA8 com valores já codificados em sRGB (`raw_view` dá uma view UNORM), na resolução interna, até 1280×720.
2. `vk_present_draw` (`exec.c`) roda `post_process`: SMAA e FSR 1, passes de fragmento em imagens `post_image`, já no tamanho de saída.
3. Desenha o resultado no viewport do jogo dentro da imagem da janela (1080p, 1440p ou 2160p), com sampler bilinear, barras e recorte.
4. Desenha o menu e o HUD do PS5 por cima (`menu_render`).

Com a Geração de quadros, o jogo é desenhado numa imagem própria do tamanho da janela (`fgc`). O gerador interpola entre essas imagens, e `vk_present_copy` copia 1:1 o quadro real ou o gerado para a janela, antes do menu.

Os shaders dos passes são GLSL em strings (`shaders.c builtin_src`), compilados em tempo de execução pelo shaderc e guardados no arquivo de SPIR-V. O `post_layout` tem 32 bytes de push constants e até 4 texturas.

## Objetivos

### 1. Filtro de Escala

**Opções:** combo `scaleFilter`, na ordem Catmull-Rom, Lanczos, Auto, Desligado.
- Salvo em `scaling_filter = catmull_rom|lanczos|auto|off`; o padrão é `off`.
- Valor ausente, desconhecido ou inválido vale `off`.
- `auto` é salvo como `auto`, nunca como o filtro efetivo.
- Vale ao vivo, sem reiniciar.

**Decisão** (pura, testada no host):
- origem ou destino vazio: nenhum passe;
- `off`: o caminho de hoje;
- sem reamostragem (1:1 nos dois eixos): nenhum passe extra;
- manual: o filtro escolhido;
- `auto`: Lanczos se algum eixo diminuir, senão Catmull-Rom.

O modo pedido e o efetivo ficam separados, e o motivo vai ao log uma vez por mudança de estado.

**Passe na GPU:** separável, horizontal e depois vertical, com um eixo omitido quando não muda de escala.
- **Mapeamento por eixo:**
  - posição na origem: `p = o + (j + 0.5)·N/M − 0.5`;
  - fator de alargamento: `s = max(1, N/M)`;
  - peso de cada amostra: `w(i) = K((p − i)/s)/s`;
  - normalização pela soma dos pesos;
  - índices limitados à região ativa, depois dos pesos calculados;
  - soma quase nula: usa uma amostra válida.
- **Kernels:**
  - Catmull-Rom: Keys com a = −0,5, suporte 2;
  - Lanczos: 3 lóbulos, com `sinc` tratado perto de zero.
- **Cor:** em luz linear. Decodifica sRGB na entrada e codifica sRGB na saída RGBA8. O intermediário é RGBA16F, que guarda pesos negativos sem saturar entre os passes. A imagem é tratada como opaca, como a apresentação já faz (`present.frag` escreve `rgb, 1`): o alfa que o jogo deixou não é usado, porque pré-multiplicar por ele escureceria a imagem.
- **Custo:** a janela nunca é cortada. Numa redução de mais de 4× num eixo, o passe não roda e o caminho de hoje volta, com o motivo no log ("redução acima de 4×"). No PS5 isso não acontece: a resolução interna (até 1280×720) é sempre menor que a de saída (1080p ou mais).
- **Onde:** em `post_process`, no lugar da ampliação final.
  - A saída é a imagem inteira no tamanho que ocupa na janela. A apresentação depois a desenha 1:1, então barras e recorte ficam como estão.
  - Com o FSR 1 ligado (só no desktop), o FSR tem prioridade e o filtro não roda, com o motivo no log.
  - Com a Geração de quadros, os quadros reais já entram filtrados no gerador (o backend usa imagens do tamanho da janela), e a saída não é ampliada de novo.
- **Interface do jogo:** o HUD do próprio jogo faz parte da imagem e é filtrado junto. O menu, o HUD do PS5 e o ponteiro são camadas separadas e não passam pelo filtro.

### 2. Filtro CRT

**Opções:** combo `crt` na ordem Lottes consumer TV, Hyllian Fast, zfast CRT, Scanlines e Desligado. A opção "Lottes aperture grille" sai do combo, que fica entre Filtro de Escala e HDR.
- Salvo em `crt = off|lottes_consumer_tv|hyllian_fast|zfast_crt|scanlines`; o padrão é `off`.
- Vale ao vivo.

**Ajustes do perfil:** só os controles do perfil ativo, mostrados apenas com o CRT ligado, com valor e unidade, mais a ação "Restaurar este perfil".
- **Valores iniciais** (os do prompt):
  - Lottes: `hardScan` −8, `hardPix` −3, `warpX` 0,031, `warpY` 0,041, `maskDark` 0,5, `maskLight` 1,5, `brightBoost` 1,0, `bloomAmount` 0,15;
  - Hyllian: `SCANLINES` 0,72, `MASK_INTENSITY` 0,50, `BRIGHTBOOST` 1,50, `SHARPER` desligado;
  - zfast: `BLURSCALEX` 0,30, `LOWLUMSCAN` 6, `HILUMSCAN` 8, `BRIGHTBOOST` 1,25, `MASK_DARK` 0,25, `MASK_FADE` 0,80;
  - Scanlines: intensidade 35%, de 0 a 100%, com passo de 5 pontos percentuais.
- **Faixas dos perfis de TV:** as dos `#pragma parameter` dos shaders, na revisão fixada.
- **Gravação:** cada perfil é salvo à parte (`crt_lottes_hardScan = -8`, ...), como float, de modo que os valores iniciais exatos sobrevivem a um slider com passo maior. Valor não finito ou fora da faixa é recusado ou limitado; perfil desconhecido vale `off`.

**Shaders:** os três perfis de TV são portados de libretro/slang-shaders num commit fixado e registrado. Scanlines usa um shader original.
- **Licenças e créditos:** Lottes é domínio público, Hyllian é MIT, zfast é GPLv2+, todas compatíveis com a GPLv3 do projeto. Autoria, revisão e alterações vão num `NOTICE` ao lado das fontes.
- **Perfis:**
  - Lottes: `shadowMask = 1` (máscara de TV comprimida), com feixe, máscara, bloom e curvatura. Fora do tubo fica preto.
  - Hyllian Fast: reconstrução cúbica horizontal, Hermite com `SHARPER`, linhas de varredura e máscara magenta/verde.
  - zfast: `FINEMASK`, um passe só.
  - Scanlines: escurece os intervalos da grade vertical da origem. Usa amostragem bilinear quando recebe a textura da origem e o resultado do Filtro de Escala quando já ampliado. A intensidade é neutra em 1:1.
- **Parâmetros:** push constants. O `post_layout` cresce para 128 bytes, o mínimo garantido pelo Vulkan. Mudar um parâmetro não recompila nada.

**Onde:** uma vez por imagem apresentada, depois da Geração de quadros e antes do menu e do HUD do PS5.
- **Sem Geração de quadros:** em `vk_present_draw`, depois da escala.
- **Com Geração de quadros:** em `vk_present_copy`, nos quadros reais e nos gerados. O histórico do gerador fica limpo.

**Com e sem escala:**
- Com a escala desligada, o próprio CRT reconstrói da origem ao destino, num passe só.
- Com a escala ligada (ou com Geração de quadros), o CRT lê a imagem já ampliada sem a sua reconstrução horizontal, para não acumular dois filtros. As linhas de varredura seguem a grade da resolução interna.

**Estabilidade:** a máscara fica ancorada na grade de pixels da saída. As linhas seguem a resolução lógica da origem, numa fase fixa, sem depender do número do quadro.

### 3. HDR

**A trava:** o Mesa fixado no build (`1ba9874`) não tem `wsi_videoout_set_hdr10`. A revisão `1c38fdd` tem, mas exige o formato de pixel BT.2100 PQ do VideoOut, que não está em nenhum header disponível e não será adivinhado.

**O que é entregue:**
- **Configurações:**
  - `hdr_mode = off|auto|hdr10`;
  - `hdr_peak_nits` 400..4000 (passo 50, padrão 1000);
  - `hdr_paper_white_nits` 80..300 (passo 5, padrão 200);
  - `hdr_ui_white_nits` 60..300 (passo 5, padrão 160).
  - Os valores são validados: um valor corrompido volta ao padrão sem afetar os outros.
- **Seção HDR no menu**, abaixo do Filtro CRT: o modo, os três controles em nits, "Calibrar HDR", "Restaurar ajustes de HDR" e "Saída atual" (só leitura).
- **Estado:** pedido e efetivo, com o motivo. Hoje o efetivo é sempre SDR, com o motivo "Formato de pixel HDR10 do VideoOut indisponível". Os controles que não se aplicam ficam desativados, e o caminho de volta ao SDR está sempre acessível.
- **Adaptador:**
  - procura `wsi_videoout_set_hdr10` como símbolo fraco: o build continua sem o símbolo;
  - aceita o formato de pixel só de uma chave explícita, `hdr_videoout_pixel_format`, vazia por padrão;
  - com os dois presentes, oferece o formato `A2B10G10R10` ou `A2R10G10B10` em `HDR10_ST2084` e recria a swapchain;
  - a troca tem confirmação de 15 segundos ("Manter esta configuração?") em tempo monotônico, e o retorno acontece mesmo sem quadros novos;
  - grava só depois de confirmar.
- **Cor:**
  - SDR conhecido é decodificado para linear e posto no contêiner HDR10 com o branco de referência;
  - a conversão é BT.709 → BT.2020, com PQ codificado uma vez, a partir de nits absolutos, na escala de 10.000 nits;
  - sem invenção de altas luzes.
  - A codificação PQ e a curva são testadas contra uma referência em CPU de precisão dupla (0, 100, 1.000 e 10.000 nits).
- **Calibração:**
  - padrões próprios: preto, sombras, branco difuso, rampa até o pico e texto;
  - o CRT fica desligado nos padrões;
  - "cancelar" restaura os valores anteriores;
  - disponível só quando o HDR10 está efetivamente ativo.

## Não-objetivos

- Mudar o PS5_Vulkan, o PS5_Mesa ou a configuração do sistema do PS5.
- Escala de texturas, nitidez ou resolução dentro do Filtro de Escala.
- Novos backends de Geração de quadros.
- O renderer Metal (macOS).
- Adivinhar o formato de pixel HDR10 do VideoOut.

## Anti-objetivos

- Mudar a imagem com tudo desligado: com os três em Desligado, a apresentação tem que ser a de hoje.
- Aplicar o CRT duas vezes, ou no histórico da Geração de quadros.
- Apresentar uma imagem PQ como SDR, ou ficar preso num modo sem imagem.
- Alocar, compilar ou esperar a GPU por quadro. Os pipelines são criados antes, e os recursos são reaproveitados por slot.

## Abordagens consideradas

1. **Passes no `post_process` e no `vk_present_copy` do runtime** (escolhida). Reaproveita o encadeamento de passes, as imagens por slot e o cache de pipelines que o SMAA, o FSR 1 e a Geração de quadros já usam.
2. **Módulo novo no PS5_Vulkan, com demonstração.** O dono descartou: o menu e o jogo estão no smm2recomp.
3. **Shader de compute.** Descartado: a imagem da janela não tem uso de armazenamento no PS5, e o caminho de fragmento já existe e foi validado.

## Ordem e validação

Cada fase é entregue por inteiro (testes no host, build do título e, com autorização, o console) antes da próxima: **1. Escala → 2. CRT → 3. HDR.**

**Na escala:**
- **Host:**
  - a tabela do Auto;
  - dimensões nulas, ímpares e fracionárias;
  - redução num só eixo;
  - normalização, simetria, impulso e cor uniforme.
- **Shaders:** compilados pelo `glslangValidator` e validados pelo `spirv-val` no WSL.
- **GPU contra CPU:** no build de desktop, quando der para rodar.
- **Console:** só com a autorização do dono, como pede o prompt. Mede o tempo de GPU do passe (p50, p95, p99).

Em cada fase, o que foi validado no host, no build cruzado e no console vai registrado separadamente.
