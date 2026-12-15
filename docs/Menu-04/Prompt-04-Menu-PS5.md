# Prompt 04 — Expandir o menu do PS5 com opções simuladas e aba Amiibo

Trabalhe no projeto C++ do PS5 Longshot Plus com Dear ImGui e backend Vulkan. Implemente a próxima etapa do menu existente. O objetivo é testar a experiência completa de configuração antes de ligar cada opção aos subsistemas do jogo. Entregue alterações de código, testes e instruções para abrir a prévia.

## 1. Escopo da entrega

O jogador precisa conseguir percorrer o conteúdo, abrir listas, alterar valores, comparar estados e cancelar. As mudanças abaixo afetam apenas o modelo de demonstração em memória. A tradução e a rolagem da própria UI devem funcionar. Reabrir o menu durante a sessão preserva as escolhas confirmadas. Reiniciar o processo restaura os padrões.

Não altere resolução, desempenho, HDR, clocks, limite de FPS, qualidade gráfica, áudio real, microfone, memória do jogo, NFC, leitor real, arquivos de configuração ou política de pausa. Não crie outra instância do ImGui. Não baixe SDKs de geração de quadros. Os nomes dos métodos são entradas de demonstração e não constituem uma lista de tecnologias compatíveis com o PS5. Não exponha como disponível em produção um método sem implementação validada.

Preserve o que já estiver funcional no projeto. Quando houver opções reais com os mesmos IDs, use um apresentador de prévia com estado isolado, sem sobrescrever as referências do menu de produção. No modo de prévia, indique **Valores simulados** no rodapé. Não dispare callbacks reais de alteração, gravação ou reinício ao entrar ou sair.

### Material para usar

- Etapa 01. Preserve painel central, fundo de jogo escurecido, cabeçalho amarelo, aba vinho com marcador, cartões brancos, blocos de ícones amarelos e atalhos do DualSense.
- Etapa 02. Reutilize o popup de alternativas. Separe o valor confirmado ✓ Atual da linha em foco e do valor pendente.
- Etapa 03. Reutilize o cursor e o atlas existente de 42 sprites, seus pontos de clique e os IDs já atribuídos. Evite um segundo upload do atlas.
- Consulte o documento `ps5-amiibo-criacao-menu.md` e a estrutura do checkout atual. Confira `menu_tick()`, `draw_menu()`, `menu_record()`, o modelo de opções, as regras de visibilidade e o módulo de Amiibo antes de editar.
- Se fornecido, abra `Previa-Menu-PS5-04.html` no navegador para conhecer o fluxo. Implemente a versão do console com os componentes C++ do projeto. Os arquivos de `data/` registram o modelo inicial, os textos e o catálogo fictício. Use-os como dados de referência ou gere tabelas C++ no build. Não introduza um parser novo no console apenas para esta tela.

## 2. Modelo de estado preparado para integração futura

Separe descritores, escolhas temporárias, estado da navegação e serviços simulados. Cada campo deve ter identidade estável, chave de tradução, tipo, padrão, lista de escolhas ou limites e, se necessário, condição de visibilidade e motivo de bloqueio. Tipos esperados incluem escolha, toggle de dois estados, slider, medidor, ação, leitura e cabeçalho de grupo.

- Use IDs para comparar valores. Textos traduzidos e posições visuais não devem funcionar como chaves. Em uma futura integração, mapeie os IDs da prévia para as chaves reais sem renomear as publicadas pelo jogo.
- Preserve foco por chave, posição de rolagem por aba e estado da janela de escolha. Recalcule a lista visível ao mudar dependências. Caso a chave em foco suma, volte ao controlador da dependência ou ao item navegável mais próximo. Limite novamente o deslocamento.
- O controle de escolha abre com o valor atual. Mover o foco não aplica a opção. Confirmar atualiza exatamente uma vez. Cancelar mantém o valor anterior. Um toggle troca diretamente entre seus dois estados. Os sliders usam uma cópia temporária e restauram o valor confirmado ao cancelar.
- A interface pode receber futuramente provedores de opções e capacidades por domínio. Nesta etapa, use dados locais e um leitor de teste. Nenhuma alocação de textura, acesso ao disco, regularização de opções reais ou leitura de dispositivos deve acontecer no loop de desenho.

## 3. Rolagem, navegação e layout

Ordem das sete abas em português: **Gráficos · Áudio · Jogo · Controles · Amiibo · Mods · Depuração**. Renomeie Jogabilidade para Jogo mantendo o vínculo interno anterior. Preserve as outras abas.

1. Fixe cabeçalho, faixa de abas e rodapé. Apenas o corpo dos itens rola verticalmente. Use duas colunas na TV. Cabeçalhos de grupo ocupam a linha inteira. Em largura reduzida, empilhe os cartões. O corpo deve aproveitar o espaço restante entre as áreas fixas.
2. Em 1920 × 1080, use como referência o painel central de 1690 × 968 da prévia expandida, cabeçalho de 111, faixa de abas de 105, rodapé de 98 e cartões com cerca de 111 de altura, mais o rótulo. Priorize a área segura do projeto. Escale uma única vez pela resolução de saída, independentemente da resolução interna escolhida.
3. Para desenho próprio, aplique `PushClipRect` e `PopClipRect` apenas à área rolável. Calcule `maxScroll = max(0, contentHeight - viewportHeight)` e limite o offset dentro desse intervalo. Desenhe e teste cliques com o mesmo deslocamento. Itens fora do recorte nunca recebem clique. Inclua a altura do rótulo ao revelar o item em foco.
4. Mostre a barra vertical quando houver excesso. Aceite roda do mouse, arraste da barra pelo cursor e movimento do direcional. Ao arrastar, capture o ponteiro até soltar e suprima o clique do cartão. Não transforme todo gesto do touchpad em scroll, pois um dedo já move o cursor.
5. Para listas extensas, abra o seletor estilizado da etapa 02 como um combo modal com até quatro linhas visíveis e rolagem própria. Mantenha o título e Confirmar/Cancelar fixos. O popup captura o scroll, L1/R1 e os cliques. Fechar restaura o foco e a posição do corpo.
6. Clique físico no touchpad + Options continua sendo o atalho de abertura e fechamento. Dê prioridade à combinação nos dois sentidos e aguarde a liberação dos dois botões antes de rearmar. Fechar cancela a edição pendente. Preserve o bloqueio dos comandos ao gameplay enquanto a UI captura o pad.
7. L1/R1 percorrem abas circularmente. O direcional move o foco na grade. Cruz abre ou confirma. Círculo volta ou cancela. No editor de slider, ←/→ alteram 1 ponto percentual por pulso, com repetição ao segurar. Permita arraste e ajuste ao clicar no trilho. Liberação termina o arraste. A confirmação continua explícita no editor. Ao usar os atalhos do ponteiro, preserve R3, clique físico isolado e cruz sobre o alvo. O primeiro evento que abre um popup não pode confirmar uma escolha nele.

## 4. Internacionalização

Implemente i18n desde o início, com **pt-BR** como padrão e **en-US** como segundo idioma de teste. Se o projeto já tem infraestrutura de localização, use-a. Traduza títulos, abas, seções, ações, mensagens de indisponibilidade, ajuda, estados do leitor, rodapé, formatos de percentuais e indicações de simulação. Preserve nomes próprios das tecnologias.

A opção **Idioma do menu** altera todos os textos imediatamente após confirmar. **Idioma do jogo** é uma opção simulada independente. Preserve a aba, o ID selecionado e a posição do foco ao traduzir. Meça novamente largura e altura de textos. Permita duas linhas para nomes longos, especialmente FSR 3.1 Frame Generation (AMD FidelityFX). Mostre o nome integral no popup. Use pt-BR quando faltar uma chave e registre a ausência uma vez em desenvolvimento. Garanta glifos de acentos, ×, %, setas e marca de seleção.

## 5. Gráficos

Mantenha **Resolução de saída** com 1280 × 720, 1920 × 1080, 2560 × 1440 e 3840 × 2160 e selos HD, FHD, QHD e 4K. Preserve o cartão **HDR**. Alterar o perfil, a resolução interna ou o upscaler não altera a resolução de saída.

### Resolução interna

Use uma tabela explícita baseada em 1280 × 720. Exiba nome, percentual e dimensões no popup e no cartão. Preserve estas dimensões mesmo que o arredondamento do percentual sugira outro resultado.

| Preset | Escala | Dimensões |
| --- | ---: | ---: |
| Ultra Performance | 33% | 426 × 240 |
| Performance | 50% | 640 × 360 |
| Balanced | 58% | 746 × 420 |
| Quality | 67% | 854 × 480 |
| High Quality | 75% | 960 × 540 |
| Ultra Quality | 83% | 1066 × 600 |
| Near Native | 92% | 1174 × 660 |
| Native | 100% | 1280 × 720 |

### Imagem

| Campo | Controle e alternativas | Inicial |
| --- | --- | --- |
| Resolução de saída | Escolha independente | 1920 × 1080 |
| Resolução interna | Combo modal com os oito presets | Native 100% |
| Perfil | Toggle com rótulos explícitos Modo TV e Portátil | Modo TV |
| Upscaler | Substitui Ampliação de imagem. Desligado (sem upscaling), AMD FSR 3.1, V-Upscale, Bilinear | Bilinear |
| Nitidez | Slider inteiro de 0% a 100%. Exibir 0% · Desligado no mínimo | **35%** |
| HDR | Ligado ou desligado | Ligado na prévia |

Não invente dependências entre nitidez, filtro e upscaler antes de conhecer o renderer real.

### Geração e desempenho

Mantenha **Geração de quadros** sempre visível. As quatro escolhas abaixo determinam as linhas subordinadas. O método deve aparecer logo abaixo do seletor de modo no fluxo da interface, antes do multiplicador. O limite de FPS fecha esse grupo. Em duas colunas, mantenha essa mesma ordem de leitura.

| Modo | Método | Multiplicador | Limite de FPS do jogo |
| --- | --- | --- | --- |
| Desligado, padrão | Oculto | Oculto | Oculto |
| Completar até 60 FPS | Visível | Oculto | Visível |
| Completar até 120 FPS | Visível | Oculto | Visível |
| Fixo | Visível | Visível | Visível |

**Método de geração** usa um combo modal com MihawkGen, FSR 3.1 Frame Generation (AMD FidelityFX), ZeroFG, FidelityFX Optical Flow e MAKO FG. Use MihawkGen como primeira escolha da prévia. São rótulos solicitados para prototipagem. A futura implementação deve distinguir um algoritmo completo de um componente auxiliar e validar cada integração.

**Multiplicador fixo** começa em 2×. Mantenha os FPS de referência fornecidos, inclusive os exemplos de 7× e 8×. Não apresente esses valores como medições ou garantia de atingir 60 FPS.

| Multiplicador | Texto auxiliar |
| --- | --- |
| 2× | Jogo a 30 FPS |
| 3× | Jogo a 20 FPS |
| 4× | Jogo a 15 FPS |
| 5× | Jogo a 12 FPS |
| 6× | Jogo a 10 FPS |
| 7× | Jogo a 8 FPS |
| 8× | Jogo a 7 FPS |

**Limite de FPS do jogo** oferece 30, 60 (console), 90, 120, 144, 165, 240 e Sem limites. Inicial de demonstração em 60 FPS (console). Separe limite do jogo, alvo da geração e frequência da tela. Não esconda os valores de teste com base na TV atual. Na integração futura, valide as capacidades antes de permitir aplicação real.

Ao desligar a geração, preserve método, multiplicador e limite em memória. Oculte as linhas, remova suas áreas de interação e recalcule o scroll. Ao reativar, restaure as escolhas anteriores.

### Filtros e Detalhes

| Campo | Alternativas do combo modal | Inicial |
| --- | --- | --- |
| Filtro de escala | Catmull-Rom, Lanczos, Auto, Desligado | **Desligado** |
| Filtro CRT | Lottes aperture grille, Lottes consumer TV, Hyllian Fast, zfast CRT, Desligado | **Desligado** |
| Detalhes → Filtragem anisotrópica | Desligado, 2×, 4×, 8×, 16× | Desligado |

**Detalhes** é uma seção dentro de Gráficos. A lista anisotrópica é uma proposta de presets do protótipo. Não configure samplers Vulkan nesta etapa.

## 6. Áudio

- Preserve o volume geral com valor inicial de 80% da prévia anterior. Adicione **Configuração dos alto-falantes** com Auto, Estéreo, 5.1 e Mono. Inicial Auto.
- Sob o cabeçalho Microfone, exiba o toggle **Microfone**, depois **Ganho do microfone** e **Nível do microfone**, nessa ordem. O toggle inicia desligado. Permita ajustar o ganho enquanto estiver desligado sem produzir sinal.
- Ganho é um slider independente de 0% a 100%, passo 1, inicial **45%**. No mínimo, mostre 0% · Desligado.
- Nível é um medidor horizontal informativo de **12 quadrados**. Não o inclua como botão navegável. Use oito verdes, dois âmbar e dois vermelhos, com os demais apagados. Calcule `acesos = clamp(round(12 * sinalSimulado * ganho / 100), 0, 12)` para um sinal entre 0 e 1. Com microfone desligado ou ganho zero, apague os doze. Use o tempo da UI e identifique a simulação. Não abra dispositivos, peça permissões ou grave som.

## 7. Jogo

Preserve Idioma do jogo e Idioma do menu. Adicione o toggle **Gráfico de memória** (Memory Graph), inicialmente desligado. Na aba Jogo exiba somente o interruptor. Mantenha o cabeçalho, o corpo, o rodapé e os popups de configurações livres de gráficos e valores de memória.

### HUD de memória durante o jogo

- Depois de fechar as configurações, se o interruptor estiver ligado, desenhe um **bloco de memória independente sobre a imagem do jogo**, no mesmo estilo, escala, alinhamento e área segura do contador de FPS. Ao reabrir as configurações, oculte o bloco sem alterar a preferência. Ao desativá-lo, o bloco não volta no próximo fechamento.
- Reutilize a composição de overlays do contador de FPS. O desenho precisa ocorrer inclusive quando o apresentador do menu estiver fechado. Verifique o retorno antecipado do passe de UI e inclua o HUD de memória entre os motivos para gravá-lo. Não abra uma janela interativa, não capture input e não crie outro contexto ou passe Vulkan.
- A visibilidade da memória depende de `graph && !menuVisible`, independentemente de `fpsCounter`. Se ambos estiverem ativos, alinhe os blocos sem sobreposição, com memória abaixo do FPS. Se apenas memória estiver ativa, ela ocupa a primeira posição livre. Preserve a posição já usada pelo contador no projeto. A prévia HTML usa o canto superior esquerdo.
- Mostre o título localizado Memória, valor em GiB, histórico curto e indicação Valores simulados. Atualize as amostras fictícias a cada 500 ms durante a exibição. Não consulte a memória real, não altere o limite do processo e não gere amostras quando o bloco estiver oculto. O contador de FPS da prévia também usa um valor fictício. Preserve qualquer implementação real de FPS já existente no jogo.

Exiba **Tamanho do menu · 100% · Em breve** desabilitado, sem clique e sem efeito de escala. Implemente o ajuste global somente na etapa final, após a ligação das funcionalidades. A escala automática por resolução de saída continua ativa.

## 8. Amiibo — desenho e comportamento do protótipo

Substitua os dois cartões informativos antigos por um painel em duas colunas. À esquerda, use linhas brancas compactas com rótulo à esquerda e controle à direita. À direita, mantenha um cartão branco com fundo amarelo na área da figura, nome em destaque, série, ID com 16 dígitos, estado do leitor e ajuda da linha em foco. A figura selecionada pode ser diferente da que está no leitor. Mostre explicitamente o nome da figura montada ao lado do estado. Em largura reduzida, priorize a lista e compacte a prévia, mantendo estado e ajuda acessíveis.

### Linhas e chaves

| Linha | Chave | Comportamento |
| --- | --- | --- |
| Emulação de Amiibo | `amiibo_emulation` | Ligada. Desligar limpa a leitura simulada e preserva o catálogo e a seleção. |
| Série | `series` | Todas, Órbita, Expedição polar. Trocar o filtro seleciona a primeira figura disponível. |
| Figura | `figure` | Lista dinâmica do filtro. Preserve o ID estável em `amiibo_figure_id` durante a sessão. A linha transitória não grava seu índice. |
| Escolher ao acaso | `surprise_me` | Sorteie no filtro, evitando a figura atual se houver outra. Com uma só, mantenha-a. |
| UID aleatório | `random_tag_id` | Ligado. Simule a escolha de política, sem criar dados de tags reais. |
| Toque automático | `touch_when_the_game_asks` | Ligado. Em busca ativa, ao fechar o menu apresente somente a escolha final, no máximo uma vez por solicitação. |
| Toque / remoção | `touch_remove` | Tocar durante busca com figura válida. Remover com figura no leitor ou já lida. Desabilitado nos demais casos. |
| Leitor de teste | `simulate` | Linha adicional exclusiva da prévia. Permite Simular busca, Parar busca ou Concluir leitura conforme o estado. |

No direcional, ↑/↓ percorrem as linhas. ←/→ alteram a série, a figura ou o toggle da linha. Cruz abre a lista ou executa a ação. Clique e foco devem usar as mesmas regras. Deixe uma explicação sob a prévia ao focar cada controle.

### Catálogo sintético

| ID textual | Nome | Série | Imagem |
| --- | --- | --- | --- |
| `0000000000000001` | Nico | Órbita | Gato astronauta, metade esquerda de `assets/figures.png` |
| `0000000000000002` | Lumi | Órbita | Sem imagem. Use uma silhueta e mantenha os metadados. |
| `0000000000000003` | Pico | Expedição polar | Pinguim explorador, metade direita da mesma imagem |

A imagem contém duas células quadradas de 887 × 887, com fundo transparente. Preserve a proporção com ajuste pelo menor eixo, centralize a figura e use UV da célula correta. Mantenha esta textura separada do atlas dos 42 sprites. Use o sistema existente de imagens ou formas simples se a imagem falhar. Ao trocar rapidamente, a última seleção deve prevalecer. Não aloque uma textura por mudança. Com catálogo vazio, exiba Nenhuma figura e instrução de instalação. Bloqueie Figura, Sortear e Tocar.

Mantenha separadamente catálogo, configurações, foco, figura selecionada e estado do leitor. Represente IDs como strings para conservar zeros à esquerda. Se um ID restaurado existir em outra série, use Todas e recupere-o. Se faltar, mostre Nenhuma figura. Não ative persistência nesta entrega.

### Leitor simulado

Isole as operações `configure(emulation, randomUid, autoTouch)`, `select(figureOrNone)`, `touch(on)` e `status()` atrás de uma implementação local. O controle de teste injeta o evento de busca, sem chamadas ao host real.

- Inicialmente exiba Aguardando busca do jogo. Simular busca muda para Buscando figura.
- Tocar registra o ID selecionado em outro campo e muda para No leitor. Trocar a escolha depois disso não substitui o ID montado.
- Concluir leitura muda para Lida. Remover limpa o ID montado e mostra Removida. Permita uma nova busca.
- Parar busca cancela a solicitação. Desativar a emulação exibe Emulação desligada. Ao religar, volte ao estado inicial.
- Com toque automático e busca ativa, feche o menu para apresentar a seleção final. Ao reabrir, preserve o estado do leitor. Não apresente cada figura percorrida. Com toque automático desligado, fechar não monta uma figura.

A futura integração poderá consultar `amiibo.idx`, `figures.pak`, callbacks `MkwVkHost.amiibo_*` e rotinas de criação e descarte de textura. Essas integrações ficam fora do protótipo.

## 9. Critérios de aceite

- [ ] As sete abas, o cursor e os atalhos anteriores continuam funcionais. O corpo rola independentemente das abas e do rodapé. Teste 720p, 1080p, 2160p e janela estreita.
- [ ] Confirmar e cancelar um popup longo no último item conserva o foco de origem. O clique em área recortada não atinge itens invisíveis.
- [ ] Trocar pt-BR ↔ en-US atualiza a interface sem mudar as opções do jogo. Uma ausência de tradução usa o fallback e não exibe a chave bruta.
- [ ] Os oito presets exibem exatamente as dimensões da tabela. Fixo revela sete multiplicadores. Os outros modos ativos mostram método e limite. Desligado oculta os três campos subordinados.
- [ ] Nitidez e ganho iniciam em 35% e 45%. Valide 0%, 1%, 99%, 100% e cancelamento. O medidor tem 12 células, zera ao desligar e nunca solicita microfone real.
- [ ] Dentro das configurações e dos popups, só existe o interruptor em Jogo. Com o menu fechado, teste os quatro estados do HUD — nenhum bloco, apenas FPS, apenas memória e ambos sem sobreposição. Reabrir e fechar mantém a escolha. Desligar somente a memória preserva os FPS.
- [ ] O HUD não captura o controle. Tamanho do menu não altera a escala. Nenhuma opção desta fase modifica a renderização da cena ou grava preferências.
- [ ] Em Amiibo, teste filtro com uma figura, sorteio com duas, imagem ausente, catálogo vazio, ID ausente, troca de série, busca, leitura manual, remoção, emulação desligada e toque automático único.
- [ ] Execute build e testes disponíveis. Descreva arquivos alterados, decisões, limitações e o que aguarda teste no PS5 físico. Diferencie a demonstração HTML dos testes do renderer.
