# App "SMM2 para PS5": detalhamento da tela

Status: **proposta, ainda não implementada.** Itens marcados com (proposta) são escolhas minhas, abertas a mudança.

## 1. Objetivo

Uma janela no Windows onde se escolhem os dumps, as keys e a firmware e, com um clique, sai a pasta `SMMP20001`
pronta para o PS5. Sem terminal, Docker ou WSL2.

- **Quem usa (proposta):** o dono do projeto, neste PC. O app fica na pasta do projeto e usa `builder/` e o template.
- **Fora desta versão:** envio ao PS5 pela rede, versão portátil para outras pessoas, verificação de atualizações.
- **Não pode acontecer:** apagar ou alterar um dump, mostrar uma chave, enviar algo à internet ou deixar uma pasta
  incompleta parecer pronta.

## 2. Tela principal

```text
┌ SMM2 para PS5 ───────────────────────────────────────────────┐
│ 1. Super Mario Maker 2                                       │
│    [ Adicionar arquivos ]  [ Adicionar pasta ]               │
│    ✔ Jogo base (NSP)                              [Remover]  │
│    ✔ Atualização 3.0.3 (NSP)                      [Remover]  │
│                                                              │
│ 2. Keys do Switch                                            │
│    [ C:\...\Keys\prod.keys                   ] [ Escolher ]  │
│    ✔ Chaves necessárias encontradas                          │
│                                                              │
│ 3. Firmware do Switch                                        │
│    [ C:\...\Firmeware\Firmware 23.0.0        ] [ Escolher ]  │
│    ✔ N arquivos de sistema                                   │
│                                                              │
│ 4. Super Mario Maker 1 (Wii U) - opcional                    │
│    [ C:\...\Rom\Super Mario Maker (USA)...wux ]              │
│                              [ Arquivo ] [ Pasta ] [Limpar]  │
│    ✔ Super Mario Maker (USA), disco do Wii U                 │
│    Chaves do Wii U                                           │
│    [ C:\...\Keys\keys.txt                    ] [ Escolher ]  │
│    ✔ Chave do disco    ✔ Common key                          │
│                                                              │
│ 5. Opções do jogo                                            │
│    [x] Desafio 100 Mario (SMM1)                              │
│    [x] Todas as dificuldades abertas                         │
│    [ ] Trajes do Cogumelo Misterioso              (usa o 4)  │
│    [ ] Mario Esquisito                            (usa o 4)  │
│    [ ] Letras do título do SMM1                   (usa o 4)  │
│                                                              │
│ 6. Salvar em                                                 │
│    [ C:\...\dist                             ] [ Escolher ]  │
│    ✔ Espaço em disco suficiente                              │
│    [ ] Refazer tudo do zero                                  │
│                                                              │
│ [ Preparar SMMP20001 ]                                       │
└──────────────────────────────────────────────────────────────┘
```

A janela pode ser redimensionada, e o conteúdo rola quando não couber. O botão principal fica sempre visível. Também
dá para arrastar arquivos e pastas para ela (proposta).

### Símbolos

| Símbolo | Significado | Bloqueia o botão? |
|---|---|---|
| ✔ verde | Conferido | Não |
| ⚠ amarelo | Funciona, mas merece atenção | Não |
| ✘ vermelho | Falta ou não serve; o texto diz o que fazer | Sim |
| … cinza | Conferindo | Sim, até terminar |

O símbolo vem sempre com texto, nunca só a cor.

## 3. Campos e conferências

As conferências são rápidas e só de leitura. As completas (versão, hashes, descriptografia) acontecem no preparo.

### 3.1 Super Mario Maker 2 (obrigatório)

Aceita `.nsp`, `.xci` ou pasta com o jogo extraído (ExeFS / RomFS).

| Situação | Mensagem |
|---|---|
| Jogo base | ✔ Jogo base (NSP) |
| Atualização 3.0.3 | ✔ Atualização 3.0.3 (NSP) |
| Pasta com a 3.0.3 | ✔ Pasta com o código do jogo 3.0.3 |
| Pasta com a 1.0.0 | ⚠ Código do jogo 1.0.0: adicione também a atualização 3.0.3 |
| Só a atualização | ✘ Falta o jogo base |
| Só o jogo base | ✘ Falta a atualização 3.0.3 |
| `.nsz` / `.xcz` | ✘ Arquivo compactado: converta para NSP ou XCI antes |
| Não dá para saber pelo nome | ⚠ Será identificado no preparo |
| Outro arquivo | ✘ Não é NSP, XCI nem pasta |

Hoje o build do PS5 acha os NSPs pelo código do título no **nome** do arquivo. Ele passará a receber os arquivos
escolhidos, e o `setup.py` os identifica pelo conteúdo, como já faz na versão do Windows.

### 3.2 Keys do Switch (obrigatório)

| Situação | Mensagem |
|---|---|
| Tem `header_key` e alguma `master_key_` | ✔ Chaves necessárias encontradas |
| Faltam essas chaves | ✘ Não parece um prod.keys |
| Não existe | ✘ Arquivo não encontrado |

São lidos apenas os nomes das chaves. Se são novas o bastante para a firmware só se sabe no preparo.

### 3.3 Firmware do Switch (obrigatório)

| Situação | Mensagem |
|---|---|
| Pasta, ou subpasta, com `.nca` | ✔ N arquivos de sistema |
| Sem `.nca` | ✘ Nenhum arquivo .nca nesta pasta |
| Não existe | ✘ Pasta não encontrada |

### 3.4 Super Mario Maker 1, Wii U (opcional)

| Situação | Mensagem |
|---|---|
| Vazio | Opcional: libera os três mods do SMM1 |
| Pasta descriptografada (`meta/meta.xml` do jogo e `content/`) | ✔ Encontrado: v16, v208 |
| Só a v16 em pasta | ⚠ Adicione a atualização v208 para ter o Super Expert |
| `.wux` do jogo | ✔ Super Mario Maker (USA), disco do Wii U |
| `.wux` de outro jogo | ✘ Este disco não é o Super Mario Maker |
| `.3ds` | ✘ Esta é a versão de 3DS: é preciso a de Wii U |

Para um `.wux`, aparece também o campo **Chaves do Wii U** (`keys.txt`):

| Situação | Mensagem |
|---|---|
| Alguma chave abre o índice do disco | ✔ Chave do disco |
| Nenhuma abre | ✘ Nenhuma chave deste arquivo abre o disco |
| Alguma common key abre a partição do jogo | ✔ Common key |
| Nenhuma abre | ✘ Falta a common key do Wii U |

As chaves são testadas no próprio disco: não basta existir uma linha com o nome certo. O app não traz chave embutida.
Um erro neste campo bloqueia o botão até ser corrigido ou o campo ser limpo.

**Já verificado com os arquivos deste projeto (2026-12-27):** `Super Mario Maker (USA) (En,Fr,Es).wux` é o jogo base v16
da USA. O `Keys/keys.txt` contém a chave do disco e uma common key que abre a partição do jogo. O histórico do
projeto (`PROGRESS.md`) registra um disco com a v208 junto; **este não a traz** (partições SI, UP e GM, sem GI). O leitor
abre só o jogo do disco: uma v208 dentro de outra cópia não é lida.

### 3.5 Opções do jogo

| Opção | Padrão | Em `smm2mods.ini` | Depende do SMM1 |
|---|---|---|---|
| Desafio 100 Mario (SMM1) | Ligada | `ruleset=hundred` / `smm2` | Não |
| Todas as dificuldades abertas | Ligada | `unlock_all=1` / `0` | Não |
| Trajes do Cogumelo Misterioso | Desligada | `costumes=1` / `0` | Sim |
| Mario Esquisito | Desligada | `lanky=1` / `0` | Sim |
| Letras do título do SMM1 | Desligada | `smm1_title_letters=1` / `0` | Sim |

Sem o SMM1 conferido, as três últimas ficam desabilitadas, com a dica "Escolha o SMM1 no item 4".

**Como chegam ao console:** o PS5 guarda as opções em `/data/smm2/config`, fora da `SMMP20001`. O app grava um arquivo de
opções iniciais no pacote, e o jogo o copia **só se ainda não houver** um `smm2mods.ini` no console. Quem já joga mantém
o que configurou e muda as opções pelo menu do jogo; a tela avisa isso. Exige uma pequena mudança no runtime do PS5.

**Aba Online (2026-12-28):** o serviço e o token vão direto ao console por FTP, só no clique em "Enviar ao PS5"; nunca
entram no pacote. É a exceção, pedida pelo dono, à regra de não enviar arquivos nem mexer em `/data/smm2/config`. A
alternativa (gravar arquivos no PC para copiar à mão) foi descartada. Detalhes: `recomp/ps5/BUILD.md`, "A aba Online".

**Opções do Windows que ficam de fora:** pacote de cursos
offline (o build do PS5 não inclui o servidor que ele usa), tela cheia e V-Sync (são da janela do PC).

### 3.6 Salvar em

| Situação | Mensagem |
|---|---|
| Pasta gravável, com espaço | ✔ Espaço em disco suficiente |
| Pouco espaço | ✘ Faltam X GB em C: |
| Sem permissão | ✘ Não é possível gravar nesta pasta |
| Já existe uma `SMMP20001` | ⚠ A pasta será atualizada; arquivos que não são do app ficam |

Tamanhos medidos: `SMMP20001` 3,2 GB (sem o SMM1), dados extraídos 2,9 GB, código gerado 0,6 GB e compilação 1,0 GB. O
mínimo exigido será definido medindo o pico de um preparo do zero.

**Refazer tudo do zero** mostra uma confirmação e apaga só o trabalho do próprio build: dados extraídos, código gerado e
compilação. Nunca apaga dumps, keys, firmware nem a `SMMP20001`. Desmarcada, reaproveita o que não mudou.

### 3.7 Preenchimento automático

1. O que foi escolhido da última vez (só os caminhos).
2. As pastas `Rom`, `Keys` e `Firmeware` do projeto.
3. Keys e firmware do Ryujinx, yuzu, suyu, eden ou citron, se instalados.

## 4. Durante o preparo

```text
│ Preparando SMMP20001                                         │
│  ✔ Conferir ferramentas e arquivos                           │
│  ✔ Extrair o jogo 3.0.3                                      │
│  ✔ Fontes e dados da firmware                                │
│  ✔ Arquivos do SMM1                                          │
│  ✔ Gerar o código                                            │
│  ▶ Compilar             412/908   ▓▓▓▓▓░░░░░  45%            │
│  · Ligar e assinar                                           │
│  · Montar a pasta                                            │
│ Faltam uns 6 min                                             │
│ ▸ Detalhes                                      [ Cancelar ] │
```

Os campos ficam bloqueados. "Detalhes" abre as mensagens do build, sem chaves.

| Etapa | O que faz |
|---|---|
| Conferir | Ferramentas de `builder/`, template, arquivos escolhidos, espaço |
| Extrair o jogo | Abre os NSPs/XCIs, aplica a 3.0.3 e confere versão e hashes |
| Firmware | Extrai fontes, dados do Mii e dados de sistema |
| Arquivos do SMM1 | Só com o item 4: descriptografa e gera `mods-generated` |
| Gerar o código | Recompila o código do jogo para C |
| Compilar | Runtime e 908 módulos do jogo; a etapa mais longa |
| Ligar e assinar | Gera o `eboot.bin` e confere tamanho, funções usadas e assinatura |
| Montar a pasta | Copia só o que mudou, com o `eboot.bin` por último |

**Tempo neste PC, sem o SMM1:** uns 15 min do zero (estimativa), 8 s após mudar um arquivo do runtime e 2 s sem mudança
(medidos). O tempo do SMM1 ainda não foi medido.

**Cancelar** encerra o build e tudo o que ele abriu. O próximo preparo continua de onde parou. Fechar a janela durante o
preparo pergunta antes e faz o mesmo.

## 5. Resultado

**Sucesso**

```text
│ ✔ SMMP20001 pronta em 14 min 52 s                            │
│   C:\...\dist\SMMP20001                                      │
│   [ Abrir pasta ]                        [ Preparar outra ]  │
│   Copie a pasta para /data/homebrew no PS5, jogo fechado.    │
```

**Erro**

```text
│ ✘ Não foi possível preparar: Fontes e dados da firmware      │
│   As keys são mais antigas que a firmware.                   │
│   Extraia as keys de novo do seu console e tente outra vez.  │
│   [ Tentar de novo ]  [ Voltar ]  [ Abrir log ]              │
```

### Erros traduzidos

| Código do build | Mensagem |
|---|---|
| `NOT_SMM2`, `NOT_NSO`, `NOT_CONTAINER` | Os arquivos escolhidos não são do Super Mario Maker 2 |
| `NO_BASE` | Falta o jogo base |
| `WRONG_VERSION` | A versão não é a 3.0.3: adicione a atualização 3.0.3 |
| `COMPRESSED` | Arquivo compactado (NSZ / XCZ): converta antes |
| `MISSING`, `NO_EXEFS`, `NO_ROMFS`, `ROMFS_SMALL` | O jogo extraído está incompleto |
| `BAD_HASH` | Um arquivo do jogo está diferente do original 3.0.3 |
| `TRUNCATED`, `INCOMPLETE` | O arquivo do jogo está cortado: faça o dump de novo |
| `PERSONAL_TICKET` | O NSP tem um ticket pessoal, que não pode ser aberto assim |
| `NOT_FOUND` | O arquivo escolhido não existe mais |
| `NO_KEYS`, `KEYS`, `DECRYPT` | As keys não abrem estes arquivos |
| `KEYS_OLD` | As keys são mais antigas que a firmware |
| `NO_FIRMWARE`, `MII_DATA`, `FONTS_MISSING`, `FONT_EXT` | A firmware está incompleta |
| `DISK` | Falta espaço em disco |
| `NO_HACTOOL`, `HACTOOL`, `HACTOOL_CRASH` | A ferramenta de extração falhou: veja o log |
| Outro | O texto original do build e o botão "Abrir log" |

## 6. Regras do botão "Preparar SMMP20001"

Libera quando os itens 1, 2, 3 e 6 estão sem ✘ e o item 4 está vazio ou sem ✘. Bloqueado, mostra ao lado o primeiro item
que falta. Só um preparo roda por vez, mesmo com duas janelas abertas.

## 7. Privacidade

- Nada é enviado à internet.
- As keys são lidas onde estão. O app não as copia, não as mostra e não as grava em log.
- O app guarda só os caminhos e as opções, em `%APPDATA%\smm2-ps5-builder\config.json` (proposta).
- Nada do jogo, das keys ou do que é gerado entra no Git.

## 8. Como é construído

### Caminhos considerados

| Caminho | Prós e contras |
|---|---|
| **Janela em Rust que chama o `build.py`** (escolhido) | Reusa o build já conferido; o `Build-PS5.cmd` continua funcionando |
| Reescrever o build em Rust | Muito trabalho e dois builds para manter, sem ganho na tela |
| Tela em ImGui, como a do Windows | Traria a tela pronta, mas ela faz parte do jogo de PC e não é em Rust |

### Partes

| Parte | Mudança |
|---|---|
| `recomp/ps5/windows/app/` (novo) | O app: Rust com `egui`/`eframe`, um `.exe` sem instalador |
| `recomp/ps5/windows/build.py` | Aceitar arquivos avulsos, opções e SMM1; "do zero"; avisos de andamento para o app |
| `recomp/tools/gen_smm1_mods.c` | Rodar no Windows (hoje usa recursos só de Linux) |
| Runtime do PS5 | Copiar as opções iniciais na primeira abertura |

O app inicia o `python.exe` de `builder/` e lê linhas no formato que o `setup.py` já usa: `@step`, `@progress`, `@found` e
`@error código<TAB>o que houve<TAB>o que fazer`.

### Ordem

1. App com o SMM2 completo e as duas opções que não dependem do SMM1.
2. SMM1 por pasta descriptografada e os três mods.
3. SMM1 direto do `.wux`.

## 9. Critérios de aceite

- [x] Com os campos preenchidos sozinhos, um clique gera a `SMMP20001`.
- [x] O pacote é igual ao do `Build-PS5.cmd` com as mesmas entradas, fora as opções iniciais.
- [ ] Cada linha das tabelas da seção 3 tem um teste, sem usar arquivos reais do jogo.
- [x] Cancelar não deixa processos abertos, e o preparo seguinte continua de onde parou.
- [x] "Do zero" não toca em dumps, keys, firmware nem na `SMMP20001`.
- [x] Nenhuma chave aparece na tela, no log ou na configuração.
- [x] Caminhos com espaços e acentos funcionam.
- [x] No PS5: o jogo abre e chega ao menu.
- [ ] No PS5: as opções iniciais valem na primeira vez e não substituem as existentes.
- [ ] No PS5: os três mods do SMM1 funcionam com os arquivos gerados no Windows.

## 10. Pendências

- O `eboot.bin` compilado inteiro no Windows (sha256 `7e80964d…`) abriu no PS5 em 27/12/2026: splash com som, título a
  60 fps, controle e menu; o usuário fechou o jogo, sem erro no registro. Falta jogar fases (História, 3D World), o editor,
  o Course World e conferir o progresso ao reabrir.
- Fases 1, 2 e 3 prontas em 2026-12-27, testadas no Windows pela janela real (as três opções ligadas, chaves erradas e
  primeira abertura). O `.wux` e a pasta extraída dão os mesmos 698 arquivos, idênticos aos que o PS5 já usa, feitos antes
  no Linux. A etapa leva uns 3 s e deixa 160 MB de trabalho e outro tanto no pacote.
- Os mods não foram abertos no PS5 a partir de um pacote deste app: a prova é a igualdade dos arquivos.
- A v208 (Super Expert) só pela pasta extraída, e sem teste com uma v208 real: não há uma aqui.
- Disco: a extração chegou a 4,9 GB (medido a cada 4 s); no fim ficam 4,6 GB de trabalho e 3,2 GB de pacote. O app avisa
  abaixo de 12 GB, com folga.
- Tempo: 611 dos 908 módulos levaram 7 min 35 s com o PC em uso. Um preparo do zero sem interrupção não foi cronometrado.
- Não testados com o mouse: as janelas de escolher arquivos e pastas do Windows e arrastar arquivos.
