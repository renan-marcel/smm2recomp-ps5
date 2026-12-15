# Prompt 03 — Cursor do DualSense no menu de configurações do PS5

Implemente no projeto aberto um cursor virtual de mouse em C++ sobre o menu de configurações existente, com Dear ImGui e backend Vulkan. O jogador deve poder deslizar um dedo pelo touchpad ou inclinar o analógico direito para apontar e clicar em abas, cartões, alternativas e botões. O direcional digital continua navegando por foco. Preserve o layout, o idioma da interface e as funcionalidades das etapas anteriores.

Entregue código integrado e testes. Os arquivos deste pacote fornecem sprites, dados do atlas e desenho do cursor. Implemente a leitura do controle e a interação na arquitetura do projeto.

## 1. Localize os pontos de integração

- Confira as instruções do repositório, a versão local do ImGui, o snapshot físico do controle, a captura de comandos pelo menu e o fluxo da janela de alternativas. No Longshot Plus, procure os equivalentes de `MkwVkHost.pad_raw()`, `menu_tick()`, `draw_menu()`, `menu_record()` e a camada HID. No pacote da etapa 02, confira `GraphicsPreview::tick`, `ChoiceState::handle` e `drawChoice`. Adapte os nomes ao checkout.
- Identifique se o host expõe eixos RX/RY, R3, clique físico do touchpad, número de contatos, coordenadas, ID do dedo e timestamp ou sequência de amostra. Não presuma que o bit do clique contenha coordenadas. Reaproveite a leitura física já feita pelo host. Evite uma segunda leitura concorrente na thread de renderização.
- Se o host entregar apenas botões, encaminhe os dados de toque já disponíveis na camada de plataforma por um adaptador interno. Preserve a compatibilidade com o restante do projeto. Se faltar uma capacidade real, use o analógico direito e o direcional, omita a dica de toque indisponível e informe exatamente o dado faltante. Não invente funções, intervalos do hardware ou valores de entrada.
- Não altere as opções de vídeo, arquivos de preferências ou a política de pausa. Preserve o comportamento já implementado ao confirmar um valor. Na prévia da etapa 02, a confirmação continua sendo local e temporária.

## 2. Contrato de entrada

| Gesto ou botão | Resultado esperado |
| --- | --- |
| Clique físico do touchpad + Options, em qualquer ordem | Alterna o menu uma vez. Fecha também o popup e descarta a alteração pendente. |
| Deslizar um dedo | Move o cursor de forma relativa, como um trackpad. |
| Inclinar o analógico direito | Move o cursor com velocidade proporcional à inclinação e controle fino perto do centro. |
| Clique físico do touchpad sozinho ou R3 | Clique primário sobre o alvo. Execute somente ao soltar sobre o mesmo alvo. |
| Cruz | Com ponteiro ativo, equivale ao clique primário. Com navegação por foco, mantém a confirmação existente. |
| Círculo | Cancela o popup e devolve o foco ao cartão de origem. Fora do popup, preserve a ação de voltar da versão instalada. |
| Direcional digital | Volta à navegação por foco, oculta o cursor e aplica a direção uma única vez. |
| L1 e R1 | Mudam de seção com o menu aberto. O popup bloqueia ambas as ações. |

Um contato sem clique físico apenas posiciona o dedo. Levantar o dedo depois de arrastar não confirma nada. Não adicione toque rápido para confirmar nesta versão. Se o projeto já remapeia confirmar e voltar, respeite os bindings e os ícones correspondentes.

### Prioridade e prevenção de cliques acidentais

1. Trate desconexão, perda de foco e fechamento externo. Limpe o alvo pressionado, os contatos e as ações pendentes. Ao reconectar, sincronize o estado dos botões antes de detectar novas bordas.
2. Antes de qualquer clique, avalie a combinação física de touchpad e Options no mesmo controle. Enquanto ambos estiverem pressionados, alterne uma vez. Rearme apenas quando os dois forem soltos. Cancele o clique pendente mesmo se o touchpad foi pressionado primeiro. Consuma as liberações seguintes. Nenhuma ação deve chegar ao jogo durante a captura ou ao mesmo botão ainda segurado no fechamento.
3. Com a interface fechada, mantenha somente a detecção do atalho e a liberação de comandos capturados. Não desenhe cursor nem bloqueie o analógico da câmera.
4. Com a interface aberta, despache cada evento para apenas uma camada. O popup tem prioridade sobre o painel. Uma borda que abre um popup não pode escolher uma opção nele. Se houver cancelamento e confirmação no mesmo snapshot, prevalece o cancelamento.
5. Registre o ID estável, a camada, o botão de origem e a geração da interface no início de uma pressão. Execute uma única ação na liberação do mesmo botão se a camada e o alvo continuarem válidos. Sair do alvo durante o clique, trocar de seção, abrir ou fechar uma janela, receber outro comando de navegação ou desconectar cancela a pressão. Não redirecione uma liberação para outro elemento. Ignore novas pressões simultâneas até soltar os botões de ativação.

## 3. Movimento e alternância entre ponteiro e foco

Mantenha o estado em memória por usuário ou controle proprietário do menu. Guarde posição flutuante, origem de entrada, ID do dedo, última amostra, alvo sob o ponteiro, alvo pressionado e tempo ocioso. Use coordenadas lógicas de 1920 × 1080 e a mesma transformação de escala do layout.

- Na abertura, deixe o cursor oculto e posicione-o no centro do cartão em foco. Na ausência de cartão, use o centro do painel. Ignore o contato que acionou a abertura até levantar o dedo. Se o analógico já estiver inclinado, espere o retorno à zona morta antes de assumir o controle.
- **Touchpad**. Normalize X e Y com os limites reais do host e alinhe Y com a tela. O primeiro contato estabelece uma referência. Para o mesmo ID, aplique apenas o delta entre amostras novas. Ponto de partida para a sensibilidade: um percurso horizontal completo equivale a 1920 unidades lógicas e o vertical a 1080. Não multiplique o delta do toque por tempo. Um novo ID, perda de contato ou vários dedos reiniciam a referência sem teleporte. Com um dedo em uso, não some movimento do analógico.
- **Analógico direito**. Normalize os dois eixos em [-1, 1] com orientação de tela. Use uma zona morta radial inicial de 0,16, ajustável como constante. Seja `r = length(stick)`. Quando `r <= 0.16`, o movimento é zero. Fora dela, calcule `t = clamp((r - 0.16) / 0.84, 0, 1)` e `delta = (stick / r) * 1500 * pow(t, 1.65) * dt`. Use segundos de tempo monotônico da UI, inclusive se a simulação estiver pausada. Limite `dt` a 0,05 s para evitar saltos após travamentos. Não aplique velocidade extra nas diagonais.
- **Foco**. Um movimento intencional assume o modo ponteiro. Ruído, contato imóvel e amostras repetidas não mudam de modo. Ao voltar ao direcional, aproveite o último alvo navegável e oculte o ponteiro. Aguarde o analógico voltar ao neutro e um novo gesto do dedo antes de reativá-lo. Ao mudar de aba, restaure o foco daquela página. Sugestão inicial de ocultação por inatividade: 3 s, apenas sem pressão nem contato ativo. Ao ocultar, preserve o último foco válido.
- **Limites**. Restrinja o ponto de clique à área útil da UI. Calcule `s = min(W/1920, H/1080)` e `origem = viewport.Pos + ((W,H) - s*(1920,1080))/2` quando essa for a transformação do menu. Use `pTela = origem + s*pLogico`. Se a engine já fornece essa transformação, reutilize-a uma vez. Não use a resolução interna do jogo.

## 4. Interação com painel e popup

Use os retângulos finais dos componentes para detectar o alvo. Compartilhe a geometria entre o desenho e a interação, inclusive a rolagem, o recorte e as margens. A posição usada no teste é a ponta do cursor. Use IDs estáveis independentes dos textos traduzidos.

- **Abas e cartões**. Passar sobre uma aba dá destaque temporário. Um clique muda de seção. Sobre um cartão editável, mostre o contorno de foco do menu. Um clique abre a lista de alternativas com o valor atual selecionado. Clicar em uma área vazia não confirma o último item focado.
- **Popup**. A janela bloqueia o painel inteiro. Aguarde movimento real antes de substituir a seleção inicial por hover. Um clique numa linha escolhe a alternativa pendente. O botão Confirmar aplica a escolha pelo fluxo existente. Cancelar ou círculo descarta a escolha. Manter o marcador de valor atual na opção anterior até a confirmação. Clicar fora do popup não fecha nem aciona o fundo. Retorne ao mesmo cartão após fechar.
- **Listas longas**. Considere apenas as linhas visíveis e calcule o índice real usando o primeiro item da janela. Para mais de quatro itens, ofereça rolagem pelo direcional e por regiões de seta no topo e na base da lista. Cada clique nessas regiões avança uma linha sem confirmar valores. Preserve o destaque visível.
- **Itens bloqueados**. Use o cursor de indisponibilidade e a ajuda existente. Não chame callbacks de ação. Textos informativos e elementos decorativos não são botões.
- **Navegação existente**. Nos widgets próprios via `ImDrawList`, use um controlador único para cliques e foco. Se o apresentador já usa eventos de mouse ImGui, aproveite esse caminho. Não injete um clique no ImGui e despache manualmente o mesmo evento. Evite dois cursores ou dois realces divergentes.

## 5. Sprites e desenho Vulkan

Integre a versão atualizada de `atlas/menu.*` e de `include/MenuAtlas.hpp` junto com `include/CursorSprites.hpp`. Preserve adaptações locais em `MenuDraw.hpp` e `MenuUpload.hpp`. Os 36 IDs originais continuam na mesma ordem. Há seis entradas adicionais no mesmo atlas de 1024 × 1024, RGBA8, alpha reto, nível zero. Carregue somente uma representação da textura. Não empilhe duas versões do atlas. Nenhum upload de textura por frame.

| ID | Uso | Ponto de clique no PNG 112 × 112 |
| --- | --- | --- |
| `CursorArrow` | Fundo e espaço sem ação | (22, 8) |
| `CursorHover` | Mão branca sobre alvo interativo | (46, 7) |
| `CursorPressed` | Mão amarela durante pressão válida | (46, 7) |
| `CursorBlocked` | Ação indisponível | (18, 8) |
| `TouchSwipe` | Dica de gesto | Sem clique |
| `RightStick` | Dica de movimento pelo analógico direito | Sem clique |

Desenhe o cursor por último, acima do popup, após restaurar o recorte dos cartões. O helper recebe o ponto em coordenadas da draw list e aplica o deslocamento do sprite. Não subtraia esse deslocamento duas vezes.

```cpp
#include "CursorSprites.hpp"

// Exemplo de chamada no apresentador, com o atlas já registrado.
if (menuVisible && pointerVisible) {
    using namespace menu_ps5;
    const Id sprite = validPress ? Id::CursorPressed :
                      blocked    ? Id::CursorBlocked :
                      clickable  ? Id::CursorHover   : Id::CursorArrow;
    drawCursor(*ImGui::GetForegroundDrawList(), atlasHandle, sprite, pTela, uiScale);
}
```

Mantenha o tamanho de 56 unidades em 1080p e a mesma ponta de clique durante a troca de imagens. No rodapé, mostre os ícones de touchpad e analógico junto de “Mover cursor” quando houver espaço. Preserve as dicas de fechar e trocar seção. Oculte dicas de entradas indisponíveis. Preserve a grafia e as traduções do projeto.

## 6. Validação e entrega

- Teste snapshots sintéticos com clique curto, botão mantido, liberação fora do alvo, combinação nos dois sentidos, desconexão e troca rápida entre toque, analógico e direcional.
- Confirme ausência de movimento residual no centro e compare o deslocamento do analógico após um segundo a 30, 60 e 120 Hz. O toque deve produzir o mesmo deslocamento independentemente de quantas vezes o quadro for desenhado.
- Verifique em 720p, 1080p e 2160p se a ponta coincide com as bordas dos alvos, inclusive no popup. Confirme que a câmera não recebe RX/RY com o menu aberto e volta ao comportamento normal ao fechar.
- Execute os testes do projeto e `node tools/verify.mjs` na pasta do pacote. O teste do atlas não substitui o ensaio no DualSense físico.
- Informe arquivos alterados, fonte dos dados do touchpad, versão compilada, testes executados e pendências no hardware. Não apresente a prévia gráfica como uma captura de execução no console.
