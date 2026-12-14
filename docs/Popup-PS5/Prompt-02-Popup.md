# Prompt 02 — Seletor de alternativas no menu do PS5

Implemente sobre o menu existente da etapa 01 uma janela de escolha única em C++17, Dear ImGui e Vulkan. Use os componentes deste pacote e preserve o renderer e o atalho existentes. O objetivo é avaliar a interface com dados em memória. Uma confirmação muda apenas o texto e o selo do cartão da prévia. Não altere o modo de vídeo, a swapchain, o áudio, o jogo ou arquivos de preferências.

## Fluxo de controle

1. No menu principal, L1/R1 mudam de seção. O direcional move o foco na grade em duas colunas. Pule elementos informativos. Realce o cartão com contorno laranja e indique o comando de escolha com o botão cruz.
2. Na aba Gráficos, cruz abre o seletor de Resolução de saída, Ampliação de imagem, Geração de quadros ou HDR. Abra com a alternativa atual em foco. Consuma o evento de abertura uma única vez. Mantenha o menu principal desenhado por baixo.
3. Dentro do popup, direcional para cima e para baixo move apenas o cursor, com limites nas extremidades. L1, R1, esquerda e direita não produzem ação. A combinação de clique físico do touchpad com Options tem prioridade e fecha os dois níveis descartando a escolha pendente.
4. Cruz confirma e círculo cancela. Em ambos os casos, volte ao cartão original e mantenha a aba. Impeça que a mesma pressão reabra o popup ou chegue ao gameplay. Use eventos de borda, com liberação antes da repetição de cruz, círculo e do atalho.
5. O marcador ✓ Atual acompanha o último valor confirmado, mesmo quando o foco está em outra linha. Na abertura do exemplo, 1920 × 1080 é o valor atual. Um toque para baixo coloca 2560 × 1440 em vinho. O selo do cartão continua FHD até a confirmação. Ao confirmar, mude o texto e o selo para QHD. Ao cancelar, preserve FHD.

## Desenho

Use `include/ChoicePopup.hpp` após a janela principal no mesmo frame. O layout de referência é 1920 × 1080. Centralize o painel amarelo com 976 px de largura e altura igual a 270 + 123 × número de linhas visíveis. Mostre no máximo quatro linhas e role o conteúdo quando necessário. O véu azul-marinho cobre a saída inteira. O cabeçalho traz o ícone do cartão em um disco vinho e o título da opção. Reserve margem para o selo, a indicação de valor atual e a seta do foco. Mantenha o rodapé com cruz para confirmar e círculo para cancelar. Use os bindings efetivos quando personalizados.

Reutilize o atlas, fontes, frame ImGui e descritor do menu. O pacote contém o atlas da etapa anterior para uso independente. Se já existir, não faça um segundo upload. Os ícones de cruz, círculo, check e seta são primitivas da draw list. Use a fonte com suporte a acentos e ao sinal ×. Para localização, substitua os textos estáticos pelos recursos do projeto, mantendo IDs separados do texto. Conserve as alternativas estáveis enquanto a janela estiver aberta.

## Integração

- `include/ChoiceState.hpp` contém a máquina de estados independente do renderer.
- `include/ChoicePopup.hpp` usa o atlas por meio de `MenuDraw.hpp`.
- `include/GraphicsPreview.hpp` liga os quatro cartões à máquina de estados. Os índices de 0 a 3 seguem a ordem de leitura da grade.
- Consulte `Atlas.md` para registrar a textura caso ainda não exista. As opções são ilustrativas e não atestam suporte do monitor ou console.

Mantenha uma única instância de `menu_ps5::GraphicsPreview preview` no estado do apresentador. No processamento de entrada, com o menu visível, converta o snapshot em um único `Command` por atualização, inclusive `None` quando houver apenas L1 ou R1. Adapte os nomes do exemplo ao projeto.

```cpp
const auto result = preview.tick(isGraphicsTab, focusedCard, event);
if (result == menu_ps5::Result::CloseMenu) {
    closeMenuWithoutSaving();
}
if (result != menu_ps5::Result::Inactive) {
    return; // Encerra apenas o processamento de entrada desta atualização.
}
// Prossegue a navegação normal da grade e das abas.
```

Leia `preview.value(cardId).label` e `preview.value(cardId).badge` ao desenhar cada cartão de Gráficos. O selo pode ser nulo. Após o menu e antes de ImGui::Render, use a draw list superior no viewport da apresentação.

```cpp
const auto* vp = ImGui::GetMainViewport();
preview.paint(*ImGui::GetForegroundDrawList(), atlasHandle,
              ImGui::GetFont(), vp->Pos, vp->Size);
```

Este componente desenha uma modal controlada pelo host. Ele não abre uma segunda janela nativa, não trata o DualSense sozinho e depende da captura de entrada do menu principal. Um fechamento forçado externo deve descartar também o estado transitório do popup.

## Testes

Execute os testes de estado em um ambiente com compilador C++17, a partir da raiz do pacote.

```sh
g++ -std=c++17 -Iinclude tests/state.cpp -o test-popup
./test-popup
```

Valide na integração a abertura com um único clique, o bloqueio das abas, a navegação, a restauração do foco, a rolagem, o fechamento integral e a ausência de gravação. Confira o resultado em 720p, 1080p e 2160p. Informe o que foi comprovado no console e o que ficou pendente.

## Prévia de navegador

Abra `Popup-Configuracoes-PS5.html`. Use as setas para escolher um cartão, Enter para abrir, ↑ e ↓ para navegar, Enter para confirmar e Esc para cancelar. Q e E trocam de aba, Espaço alterna o menu. Com mouse, clique no cartão, depois na linha e em Confirmar. Os valores são temporários. A prévia permite experimentar também escolhas de outras seções. O exemplo C++ cobre os quatro cartões de Gráficos e deixa o seletor reutilizável para as demais seções.
