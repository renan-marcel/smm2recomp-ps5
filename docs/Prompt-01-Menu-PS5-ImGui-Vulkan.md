# Prompt 01 — Layout do menu de configurações para PS5

Atue como desenvolvedor C++ especializado em interfaces de jogos para TV, Dear ImGui, Vulkan e DualSense. Trabalhe no projeto aberto. Implemente a primeira versão visual do menu de configurações sobre a imagem do jogo. Entregue as alterações de código e valide o que o ambiente permitir.

O jogador deve conseguir abrir e fechar o painel com **clique físico do touchpad + Options**, voltar uma seção com **L1** e avançar uma seção com **R1**. Estes são os únicos comandos funcionais desta etapa. Os cartões mostram dados fictícios e permanecem somente para leitura.

## 1. Referências e integração

Leia as instruções do repositório e localize a entrada do controle, a captura de input, o ciclo de vida do Dear ImGui e a composição final Vulkan antes de editar. Use os documentos do PS5 Longshot Plus como referência de arquitetura.

- `ps5-menu-configuracoes.md` descreve a revisão `c359be1e`. Confira no checkout atual os equivalentes de `gpu/vk/vk_menu.cpp`, `vk_ui.h`, `vk_imgui.cpp`, `vk_replay.cpp` e `vk_menu_keys.h`. Os nomes e a versão podem variar.
- `ps5-settings(1).md` orienta a ordem das seções e os assuntos dos cartões. A edição de opções e a persistência ficam para fases futuras.
- Se já existir um menu com o mesmo atalho, reutilize seu ponto de entrada e encaminhe a abertura para o novo apresentador em modo de prévia. Preserve o apresentador anterior e a lógica das opções. Use o mecanismo de seleção de interface existente ou uma escolha local reversível em compilação. Garanta que apenas uma interface processe o atalho e desenhe por vez. Evite efeitos do fluxo antigo ao abrir e fechar a prévia, inclusive gravação de preferências.

## 2. Composição visual

Use **uma única janela central**. A tela de configurações de Super Mario Maker 2 em `02.webp` é a referência principal. O jogador deve enxergar o cenário escurecido ao redor, um cabeçalho amarelo, rótulos acima dos cartões e valores grandes em duas colunas.

- De `01.webp`, aproveite o contraste entre a seleção vinho e as opções brancas, as sombras curtas e o tratamento dos ícones. Dispense o menu lateral e a etapa intermediária de menu principal.
- De `02.webp`, aproveite o ícone de ferramenta em um círculo branco, o fundo cinza quente e o bloco amarelo com ícone branco à esquerda de cada valor. Substitua o botão OK pelas instruções do DualSense.
- De `03.webp`, aproveite os cantos arredondados, a grade regular e o azul-marinho nos botões de controle. Dispense a tela de multiplayer.
- Se fornecida, `Previa-Menu-PS5.html` é a referência visual navegável para proporções, alinhamentos e conteúdo. O cenário ilustrativo e os atalhos de teclado pertencem apenas à demonstração. No PS5, mantenha a cena real ao fundo. Toda a UI deve ser desenhada em C++ com Dear ImGui e backend Vulkan. Não adicione HTML, navegador, captura das referências como textura, personagens ou sprites do jogo de referência.

### Geometria de referência em 1920 × 1080

| Região | Desenho esperado |
| --- | --- |
| Fundo | Sobreponha azul-escuro `#0E1335` com 46% de opacidade à cena. Evite um passe extra de desfoque. |
| Painel | Origem (160, 100), tamanho 1600 × 880, raio 26, corpo `#E5E3D9` e sombra curta. |
| Cabeçalho | Altura 126, amarelo `#FFCC06`, padrão quadriculado discreto. À esquerda, círculo de 80 com chave de boca e título **Configurações** em 56 px. À direita, sete pontos e contador de **01 / 07** até **07 / 07**. |
| Abas | Faixa amarela de 120 de altura abaixo do título. Distribua L1, sete abas e R1 em uma linha. Reserve 88 × 59 para cada botão de ombro. Abas de 74 de altura, texto de 32, largura proporcional ao texto e intervalos de 15. |
| Aba selecionada | Fundo vinho `#601D22`, letras brancas e pequeno triângulo inferior apontando para o corpo. Inativas brancas com texto `#451F22`. Mantenha as posições estáveis durante a troca. |
| Corpo | Margens laterais de 72, duas colunas de 697 com vão de 62. Primeira linha de rótulos a 49 do fim da faixa de abas. Distância de 224 entre inícios das linhas. Preencha da esquerda para a direita. |
| Cartões | Rótulos em 33 px e cor `#655953`. Após 10 de espaço, cartão branco de 128 de altura com raio 14 e sombra de 6. Área amarela de 130 à esquerda, pictograma branco centralizado e valor em 42 px com recuo de 34 após o ícone. |
| Rodapé | Reserve os 121 inferiores do painel, com uma linha fina de separação. À esquerda, **[L1] [R1] Trocar seção**. No centro, **Prévia de layout**. À direita, **[ícone do touchpad] + [OPTIONS] Fechar**. Desenhe os botões em azul-marinho `#292944` com texto branco. |

Use a área útil da saída final. Calcule `s = min(largura / 1920, altura / 1080)`, centralize o retângulo de referência escalado e aplique a escala uma única vez a posições, espessuras, ícones e fontes. O escurecimento cobre toda a saída. Teste 720p, 1080p e 2160p, inclusive quando a resolução interna divergir da saída. Respeite a área segura da TV.

Use uma fonte arredondada e legível, com acentos em português. Prefira os recursos disponíveis no projeto. Meça os textos com a fonte efetiva e distribua a sobra de largura entre as abas. Verifique especialmente **Jogabilidade** e **Depuração**. Use ícones próprios do projeto ou primitivas vetoriais simples via `ImDrawList`. Evite emojis, glifos ausentes, barras de janela, cursores e widgets padrão de depuração do ImGui.

## 3. Conteúdo estático das seções

Mostre uma seção por vez. Mantenha as sete abas visíveis mesmo que o jogo não ofereça determinado recurso. Todos os valores abaixo são exemplos editoriais. Não consulte hardware, arquivos, catálogo de mods, dispositivos de áudio nem opções do jogo para preenchê-los.

| Ordem | Seção | Cartões em ordem de leitura |
| --- | --- | --- |
| 01 | Gráficos | Resolução de saída **1920 × 1080** com selo **FHD** · Ampliação de imagem **Bilinear** · Geração de quadros **Desativada** · HDR **Ativado** |
| 02 | Áudio | Volume geral **80%** · Microfone **Desativado** · Nível do microfone **0%** |
| 03 | Jogabilidade | Idioma do jogo **Português (Brasil)** · Idioma do menu **Português (Brasil)** |
| 04 | Controles | Mapeamento **Padrão** · Intensidade da vibração **70%** |
| 05 | Amiibo | Leitura **Em espera** · Última leitura **Nenhuma** |
| 06 | Mods | Mods ativos **2 de 3** · Ordem de carregamento **Personalizada** |
| 07 | Depuração | Contador de FPS **Desativado** · Gráfico de tempo por quadro **Desativado** |

Para percentuais, desenhe dez segmentos proporcionais ao valor ao lado do número. Use ícones de monitor, ampliação, quadros, sol, alto-falante, microfone, idioma, controle e equivalentes. Mantenha o espaço restante vazio quando houver menos de quatro cartões. Não mostre caixas vazias, setas de alteração ou foco sobre cartões.

## 4. Controle e estados

O estado inicial é fechado, com **Gráficos** selecionada. Preserve a última seção apenas em memória até o fim da execução. Leia os botões físicos do mesmo controle no mesmo snapshot, antes da filtragem destinada ao jogo. No Longshot, confira `MkwVkHost.pad_raw()` e o fluxo de `menu_tick()`.

| Evento | Resultado |
| --- | --- |
| Clique do touchpad e Options pressionados juntos, em qualquer ordem | Alternar entre visível e oculto uma vez. Só o toque na superfície ou um botão isolado não ativa o menu. |
| Manter a combinação | Conservar o estado. Rearmar o atalho após soltar ambos. |
| L1 com menu aberto | Seção anterior. De Gráficos, ir para Depuração. |
| R1 com menu aberto | Próxima seção. De Depuração, ir para Gráficos. |
| Segurar um botão de ombro | Uma única mudança por pressionamento, sem repetição automática. |
| L1 e R1 juntos | Manter a seção. O atalho de abrir ou fechar tem prioridade sobre os ombros. |
| Direcional, analógicos, cruz ou círculo | Nenhuma ação na interface desta fase. |

Use o detector de bordas existente se atender ao comportamento. Caso precise adaptar, siga esta lógica por controle em cada atualização de entrada, inclusive com a prévia fechada.

```text
se touchpad e options estão ambos soltos
    armar combinação

se combinação armada e clique do touchpad ativo e options ativo
    inverter visibilidade
    desarmar combinação
senão se visível e apenas um dos dois ombros está pressionado
    se L1 acabou de ser pressionado, seção = (seção + total - 1) % total
    se R1 acabou de ser pressionado, seção = (seção + 1) % total

atualizar histórico dos botões inclusive ao abrir e fechar
```

Capture o controle para a interface enquanto estiver aberta. Consuma a combinação reconhecida antes que chegue ao jogo. Ao fechar, bloqueie somente os botões ainda capturados até serem soltos. Preserve o comportamento normal do controle com o painel fechado. Evite processar uma entrada duas vezes pelo host e pela navegação automática do ImGui. Mantenha a política atual de pausa do projeto. Não introduza freeze, suspensão de threads ou alteração do relógio do jogo.

## 5. Implementação mínima e limites

1. Separe o estado transitório de navegação, os descritores constantes das sete páginas e as funções de desenho. Use identificadores estáveis separados dos rótulos. Centralize os textos para facilitar localização posterior.
2. Reaproveite o contexto Dear ImGui, fontes, backend `imgui_impl_vulkan` e ciclo de frame existentes. Se faltarem, adicione somente a integração mínima compatível com a versão incorporada e o pipeline real. Desenhe painel, abas, cartões e rodapé com `ImDrawList` e os auxiliares locais, sem alterar permanentemente o estilo global.
3. No fluxo descrito nos anexos, confira `ui::begin()`, `draw_menu()`, `menu_record()`, `ui::record_to()` e `present_image()`. Componha na resolução de saída após os efeitos e a ampliação, antes da apresentação. Preserve a imagem do jogo com a semântica de `LOAD` e `STORE` do passe existente. Não duplique chamadas de início de frame, renderização, submissão ou apresentação.
4. Com o menu oculto, não emita comandos de desenho desta prévia. Mantenha o detector do atalho e as demais overlays do projeto funcionando. Evite criar recursos Vulkan, carregar fontes ou reconstruir coleções de itens a cada quadro.
5. Não chame `set_row()`, callbacks de alteração ou ativação, rotinas de reinício ou salvamento. Não altere `opts`, `longshot_options.ini`, bindings, ABI, resolução, HDR, áudio, idioma, mods ou lógica do jogo. Não implemente Aplicar, OK, Voltar, submenus, edição de valores ou persistência nesta entrega.

## 6. Critérios de aceite e entrega

- [ ] Começa oculto. Touchpad isolado, toque sem clique e Options isolado não abrem o painel.
- [ ] Segurar o atalho por dois segundos abre uma vez. Soltar ambos e repetir fecha uma vez. Não há ação residual no jogo.
- [ ] Sete pulsos de R1 percorrem as sete seções e retornam à inicial. Sete de L1 fazem o inverso. Confirme também a passagem direta entre as extremidades.
- [ ] Segurar L1 ou R1 não percorre várias abas. Os dois juntos não movimentam a seleção. Reabrir mantém a última aba da sessão.
- [ ] A aba, o marcador, o contador e os cartões mudam juntos. Todos os textos estão legíveis, sem sobreposição ou cortes. A imagem do jogo continua visível ao redor do painel.
- [ ] Nenhum cartão responde a comandos. Abrir, navegar e fechar não altera preferências nem solicita reinício. O menu antigo não aparece simultaneamente.
- [ ] Compile o alvo disponível. Teste a navegação com snapshots simulados quando possível. Se houver acesso ao runtime, anexe capturas de Gráficos, Áudio e Depuração e compare-as com as referências.

Ao terminar, informe arquivos alterados, ponto de integração, comandos executados e resultados. Identifique separadamente o que foi validado em testes locais e o que ainda precisa de PS5 físico. Não apresente a prévia HTML como evidência de execução em Vulkan.
