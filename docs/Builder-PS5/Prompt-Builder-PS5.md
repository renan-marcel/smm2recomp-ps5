# Prompt — Menu do Builder SMM2 para PS5 em Rust

Trabalhe na aplicação Windows em `recomp/ps5/windows/app/`. Consulte primeiro as instruções do repositório, a especificação `2026-12-27-ps5-builder-app-design.md`, a prévia HTML e o código Rust fornecido. Localize o builder real, o template e as interfaces existentes antes de propor mudanças no contrato. Preserve o funcionamento do `Build-PS5.cmd`. O usuário final precisa operar uma janela nativa sem terminal, sem WSL2 e sem Docker.

## Resultado esperado

Entregue uma janela redimensionável com egui/eframe, textos em português do Brasil e seletor nativo de arquivos e pastas. O código fornecido implementa uma prévia local. O caminho de produção só poderá indicar sucesso após receber e conferir o resultado do builder existente. Quando esse contrato não estiver disponível, mantenha o modo **Simular preparo** claramente identificado. Separe os eventos ilustrativos de qualquer execução real.

## Identidade e estrutura

Mantenha o formato do menu de configurações do PS5 usado pelo projeto. Use Nunito Bold, a chave de boca em círculo branco, amarelo #FFCE0D com quadriculado suave no topo, aba vinho #601D22, botões auxiliares azul-marinho #292944 e cartões brancos com cantos arredondados e sombra curta sobre cinza quente #EBE9DF. No desktop, dê prioridade aos rótulos de ação, Tab, Enter, Esc, teclado e mouse. Dispense a legenda de botões do console.

Use 1100 × 780 pontos como tamanho inicial. Preserve o dimensionamento do sistema em 100%, 125%, 150% e 200%. Cabeçalho e rodapé ficam fixos. Role somente a área de conteúdo. Duas colunas em largura confortável, uma coluna em largura reduzida. Em cada cartão, alinhe número, título e ações. Mostre o caminho com reticências centrais e acesso ao caminho completo no foco. Nenhuma mensagem deve revelar o conteúdo de uma chave.

| Aba | Conteúdo | Ação principal |
| --- | --- | --- |
| Arquivos | 01 Jogo base e atualização, 02 Chaves do Switch, 03 Firmware, 04 SMM1 opcional | Adicionar, remover, limpar, verificar |
| Opções do jogo | 05 Cinco opções iniciais e dependências do Wii U | Alterar as escolhas |
| Destino | 06 Pasta, espaço, saída prevista, refazer do zero | Conferir e iniciar |

O rodapé apresenta o primeiro impedimento e um atalho para o cartão correspondente. Com tudo válido, ofereça **Preparar SMMP20001** no modo real ou **Simular preparo de SMMP20001** na prévia. Erros bloqueiam. Avisos deixam prosseguir. Durante a checagem exiba spinner e texto, bloqueando a ação. Um item opcional sem seleção é neutro. Ao preencher o item, todos os seus erros passam a bloquear o preparo.

## Inicialização e checagem

- Ao abrir, exiba o ícone e “Conferindo as pastas do projeto…”. Inicie uma tarefa local e mantenha a janela responsiva. Exiba o formulário assim que houver resultados. Evite tempos de espera artificiais na versão final.
- Para a integração completa, aplique a prioridade de caminhos do anexo. Primeiro as escolhas anteriores ainda válidas, depois `Rom`, `Keys`, `Firmeware` e `Firmware` no projeto. Se houver suporte aos aplicativos locais citados no anexo, ofereça caminhos encontrados como sugestões revisáveis. Não importe conteúdo para a pasta do aplicativo.
- Aceite arquivos avulsos e múltiplas seleções, pasta, caminhos com espaços e acentos, arraste e remoção individual. Elimine entradas duplicadas. Não use o nome como prova de identidade. Informe “Será identificado no preparo” quando o nome não permitir concluir. Uma atualização sem base ou uma base reconhecida sem 3.0.3 exige correção. Rejeite NSZ e XCZ e explique os formatos aceitos.
- Em prod.keys, verifique apenas presença dos nomes requeridos na inspeção rápida. Sempre mostre mensagem fixa. A pasta de firmware precisa conter arquivos .nca legíveis. Mostre a contagem recursiva. Evite links circulares.
- SMM1 é opcional. Diferencie pasta extraída, WUX, formato incorreto e 3DS. Para WUX, exiba o seletor de keys.txt. Reserve linhas separadas para chave do disco e common key. Só marque cada uma como conferida após um resultado afirmativo e independente do serviço responsável. A presença do arquivo é insuficiente. A pasta com v16 sem v208 recebe aviso sobre Super Expert.
- Mantenha um único resultado vigente por revisão das entradas. Se a escolha mudar durante uma verificação, descarte resultados antigos e encerre o trabalho obsoleto. O botão Verificar deve executar uma checagem nova.
- Antes da integração de produção, valide permissões reais, espaço de pico e separação entre origens, área de trabalho e saída. O pico ainda não foi medido. Evite declarar “Espaço suficiente” com base apenas no tamanho final. Uma SMMP20001 existente requer aviso e preservação dos arquivos externos.

## Opções do jogo

| Campo | Padrão | Campo futuro em smm2mods.ini | Exige SMM1 |
| --- | --- | --- | --- |
| Desafio 100 Mario (SMM1) | Ligado | ruleset=hundred ou smm2 | Não |
| Todas as dificuldades abertas | Ligado | unlock_all=1 ou 0 | Não |
| Trajes do Cogumelo Misterioso | Desligado | costumes=1 ou 0 | Sim |
| Mario Esquisito | Desligado | lanky=1 ou 0 | Sim |
| Letras do título do SMM1 | Desligado | smm1_title_letters=1 ou 0 | Sim |

Explique o bloqueio das três últimas opções e ofereça “Escolher SMM1”. Limpe opções dependentes se o usuário remover a origem. Em produção, só libere essas opções após a validação necessária. Não sobrescreva preferências existentes em `/data/smm2/config`. A cópia inicial depende de uma alteração separada no runtime. Exclua token, serviços online, pacote de cursos, tela cheia e V-Sync do PC.

## Progresso e resultado

No modo real, separe o adaptador de `build.py` das funções de desenho. Inspecione a CLI e a gramática atual dos eventos antes de implementar chamadas. Nunca invente flags nem use concatenação de comandos do shell. Use caminhos explícitos, o Python fornecido pelo projeto e uma fila de eventos para a UI. Preserve o histórico de etapas durante o cancelamento.

| Evento | Resposta da interface |
| --- | --- |
| `@step` | Concluir a etapa anterior e destacar a atual |
| `@progress` | Exibir unidades concluídas, total e percentual da etapa quando conhecidos |
| `@found` | Atualizar o resumo apenas com metadados permitidos |
| `@error` | Traduzir o código e oferecer uma correção. Nunca repassar texto bruto sem filtragem |

Liste as oito etapas previstas no anexo. A etapa do SMM1 pode aparecer como ignorada. Use barra indeterminada quando o total for desconhecido. Não confunda progresso de compilação com progresso geral. O número 908 e o tempo restante da prévia são exemplos. Contabilize dados reais no adaptador de produção. Desabilite mudanças durante o preparo. Detalhes mostra somente eventos aprovados e sanitizados.

- **Cancelar e fechar** pedem confirmação. No modo real, aguarde o encerramento da árvore de processos antes de liberar o formulário. Mantenha o trabalho reutilizável. Use trava entre instâncias para impedir dois preparos simultâneos.
- **Refazer tudo do zero** pede confirmação separada. Limite a limpeza à lista de diretórios temporários pertencentes ao builder, recusando links ou sobreposição com origens e destino. A simulação não exclui arquivos.
- **Sucesso** exige código de saída correto, validação de todos os artefatos esperados e publicação completa. Nunca mostre uma pasta parcial como pronta. Preserve a última saída válida. Mostre caminho, tempo, Abrir pasta e Preparar outra. A orientação de cópia para `/data/homebrew` aparece apenas no sucesso real.
- **Erro** apresenta a etapa, causa e correção, com Tentar de novo, Voltar e Abrir log sanitizado. Cubra a tabela de erros do anexo, inclusive códigos desconhecidos. Preserve as entradas corrigíveis.
- **Privacidade** exclui telemetria, envio de arquivos e registro de chaves. Se adicionar persistência, guarde somente caminhos e escolhas em `%APPDATA%/smm2-ps5-builder/config.json`. Nunca grave material do jogo ou dados sensíveis no Git.

## Validação e ordem

Primeiro consolide a interface e o caminho SMM2 com as duas opções independentes. Em seguida, habilite o fluxo de pasta SMM1. Trate o WUX na última etapa, condicionado ao suporte do backend. Cubra os estados com fixtures sintéticas e teste no Windows a seleção nativa, DPI, travas, volumes com pouco espaço, permissão negada e processos cancelados. Faça uma comparação com a saída da CLI somente quando o backend real estiver disponível. Registre separadamente o que foi testado no console e o que permanece em aberto. Não declare validado o executável compilado no Windows sem execução no PS5.
