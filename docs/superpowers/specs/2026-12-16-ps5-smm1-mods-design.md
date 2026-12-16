# Mods do SMM1 (Wii U) no PS5 — design

**Pedido do dono:** "Pode preparar e enviar os mods baseados no smm1 do wiiu e os envie para o ps5". Na conversa, o dono
escolheu "todos os mods possíveis" e, para tocar no jogo, a opção 1: o touchpad do DualSense vira a tela de toque do
Switch no jogo inteiro.

## Intenção

O dono tem o Super Mario Maker de Wii U (o disco dos EUA, v16) extraído em `Rom/smm1-wiiu/`. No PC, três mods usam esse
dump. O objetivo é que eles funcionem também no PS5, com cartões na aba Mods, sem mandar o dump de 2,1 GB para o
console.

## Objetivos

1. **Mario Esquisito** (`lanky.c`): a forma do Cogumelo Estranho do SMM1 nos cursos SMB1.
2. **Trajes do Cogumelo Misterioso** (`costume.c`): os 99 trajes do SMM1 nos cursos SMB1, com os sons próprios.
   - No PS5, **todos os trajes vêm liberados**. No PC eles se ganham no fim do Desafio dos 100 Marios, que não existe no
     PS5.
3. **Letras do título** (`title_letters/`): tocar as letras do logo faz o que fazia no SMM1.
4. **Touchpad como tela de toque.** O dedo no touchpad vira um toque na tela do jogo, e um ponto mostra onde está.
   - Fica numa opção nova do menu, em Controles, ligada por padrão.
   - As letras do título precisam disso, e o Editor de Cursos ganha os toques também.

## Fora do escopo

- **O Desafio dos 100 Marios e as telas dele** (fluxo, cartão de curso, final, resgate da Peach): dependem do Endless e do
  online, que o título não tem.
- **O ganho de trajes como prêmio** e o "experimentar traje agora" do menu do PC.
- **A transição do final do SMW no PS5**: fica como está hoje.

## O que não pode acontecer (anti-objetivos)

- Dump ou arquivo da Nintendo no Git. O dump também não vai para o console: só os arquivos gerados a partir dele.
- Gerar arquivos no console. O PS5 só lê o que o PC gerou.
- Mudar o comportamento no Windows, no Linux ou no macOS. O que é só do PS5 fica atrás de `__PROSPERO__` ou em arquivos
  que só o título liga.
- O fim da imagem passar de `0xF000000`. Hoje ele está em `0xE781198`, com 8,5 MiB de folga.
- Espera da GPU por quadro, ou leitura de arquivo na thread do jogo a cada quadro.

## Abordagens

**De onde vêm os arquivos dos mods:**
- **A. Gerar no PC e enviar só o resultado (escolhida).** Uma ferramenta de linha de comando roda, no PC, os mesmos
  geradores que o jogo de desktop roda na primeira abertura. A saída vai para `/app0/mods-generated/` por FTP.
  - Vantagens: o dump não vai ao console, a primeira abertura no PS5 não demora, e o gerador (BFRES, conversão de
    texturas, zstd) fica fora do executável do PS5.
  - Custo: escrever essa ferramenta e manter as versões dos geradores iguais dos dois lados.
- **B. Mandar parte do dump e gerar no console.** Seriam centenas de MB, a maioria sons. O PS5 gastaria tempo e memória na
  primeira abertura e precisaria do gerador inteiro no executável. Descartada.

**Como tocar no jogo:** o dono escolheu o touchpad como tela de toque em todo o jogo. As alternativas descartadas eram
o touchpad só na tela de título e um ponteiro movido pelo analógico.

## Como fica

### 1. A ferramenta do PC: `tools/gen_smm1_mods.c`

- É um programa de host (Linux/WSL), ligado com:
  - `romfs_overlay.c`;
  - `smm1/costume_gen.c`, `smm1/bfres.c` e `smm1/smm1_data.c`;
  - os leitores de `lyt` e o zstd.
- **Entradas:**
  - `--dump`: o dump do Wii U;
  - `--romfs`: o RomFS extraído do SMM2 v3.0.3 (no WSL, `~/smm2-local-build/private/smm2/extracted/romfs`).
- **O que roda:**
  - os geradores do overlay do RomFS, `costumes` e `lanky`, com os dois mods tratados como ligados;
  - o cache das telas do SMM1 (`smm1-ui-v6`): os layouts, as fontes, os textos e os sons que as letras do título e os
    trajes usam.
- **Saída:** uma pasta pronta para o console:
  - `romfs/`: os arquivos servidos por cima do RomFS, como o `Pack/M1_Model.pack`;
  - `smm1-ui-v6/`: o cache das telas do SMM1;
  - `costumes.txt`: a lista dos trajes, um por linha, na ordem do dump. O PS5 não tem o dump para listar os trajes;
  - um selo com os nomes e as versões dos geradores e a versão do dump.
- **No fim, a ferramenta imprime** o tamanho de cada parte.
- **Rodar duas vezes** com as mesmas entradas dá os mesmos arquivos.

### 2. O lado do PS5 (runtime)

- **Raiz absoluta.** No PS5 a pasta de dados dos mods é `/app0/mods-generated`, porque o diretório de trabalho do título
  não é `/app0`.
- **O overlay do RomFS só serve, nunca gera.**
  - Com `__PROSPERO__`, `romfs_overlay.c` lê o selo e serve `romfs/` por cima do RomFS do jogo, depois dos mods do
    jogador.
  - Se o selo não bate com as versões dos geradores do executável, ou se a pasta não existe, o overlay não é servido. O
    log diz o motivo e os mods ficam sem efeito.
- **`smm1_data` em modo só-cache.** Sem dump, ele usa `smm1-ui-v6/` quando o selo está lá.
- **Os trajes vêm do índice.** `costume_count` e `costume_res` leem o `costumes.txt`.
  - Todos os trajes contam como possuídos.
  - O sorteio ao pegar o Cogumelo Misterioso é uniforme sobre os 99, como o SMM1 faz sobre os trajes possuídos.
- **O título passa a ligar:**
  - `lanky`, `costume` e `player_model`;
  - `title_letters/*`;
  - `smm1_data`, `lyt_player` e `lyt_raster`;
  - `romfs_overlay`.

  Os geradores (`costume_gen`, `bfres`) ficam de fora: com `__PROSPERO__`, `costume_gen` contribui só a leitura do índice.

### 3. A imagem por cima do jogo no PS5

- O `ps5_mods.c` fornece `game_overlay_image`, que devolve a imagem das letras do título (`title_letters_image`).
- O apresentador do PS5 desenha essa imagem por baixo do menu e do HUD, como o `menu.mm` faz no PC. A textura é
  atualizada só quando a sequência da imagem muda (`vk_imgui_texture_stream`).
- Enquanto há imagem, o ImGui roda com o menu fechado, como já acontece quando o HUD está ligado.

### 4. O touchpad como tela de toque

- **De onde vem o toque.** Em `Smm2PS5_PadInput`, o primeiro dedo do primeiro controle conectado vira um toque. A
  posição `x / touch_w` e `y / touch_h` cobre o retângulo do jogo na tela.
  - O toque começa quando o dedo encosta, se move com ele e termina quando ele sai.
  - Entra por uma função nova, `touch_feed(finger, x, y, kind)`, em `runtime/hle/touch.c`, a mesma usada pelo mouse e
    pelos dedos.
- **Quando não toca:**
  - com o menu aberto;
  - com a opção desligada;
  - se o controle não informou a resolução do touchpad.
- **O clique do touchpad** continua sendo o botão de sempre, e o atalho do menu (touchpad + Options) não muda.
- **O ponto na tela.** Enquanto o dedo está no touchpad, um ponto discreto aparece onde o jogo recebe o toque. Ele é
  desenhado na camada do HUD.
- **A opção nova.** Em Controles, "Touchpad como tela de toque" (en-US: "Touchpad as touch screen"), ligada por padrão.
  Fica no `smm2.ini` como `touchpad_touch = 1`, bind 26.

### 5. O menu

- **Cartões novos na aba Mods:**
  - "Mario Esquisito (SMM1)";
  - "Trajes do Cogumelo Misterioso (SMM1)";
  - "Letras do título (SMM1)".
- Eles ligam e desligam as mesmas chaves do `smm2mods.ini` que o PC usa: `lanky`, `costumes` e `smm1_title_letters`.
- **Reinício:** os dois primeiros pedem reinício, porque os modelos são servidos na abertura do RomFS. As letras valem na
  hora.
- **Sem a pasta gerada:** os três cartões continuam visíveis, e a ajuda de cada um diz que faltam os arquivos do PC.
- **Binds novos:** 27, 28 e 29, que vão para o `game_mod_bind` como os mods de hoje.

### 6. O envio

- `deploy_files.py` aceita uma pasta (`LOCAL_DIR=REMOTE_DIR`) e envia tudo o que há dentro dela.
- Cada arquivo é lido de volta e conferido antes de receber o nome final, como já acontece hoje.

## Restrições

- **Tamanho da imagem.** Estimativa: cerca de 0,5 MB a mais (11 mil linhas de C mais o BSS). Cada build é medida.
- **Arquivos.** O tamanho da pasta gerada só se conhece depois de gerar. O número vai para o ledger e para a mensagem final.
  O envio segue direto, a não ser que a pasta passe de 500 MB: nesse caso, para e pergunta ao dono.
- **Privacidade.** O dump, a pasta gerada e o RomFS ficam fora do Git: em `Rom/` e `recomp/.local/`, ou no WSL.

## Testes

- **Host, sem arquivos da Nintendo:**
  - o mapeamento do touchpad para o toque: posições, começo e fim, menu aberto, opção desligada e resolução zero;
  - os binds novos no `smm2.ini`;
  - os cartões do menu e a opção de Controles;
  - o índice dos trajes, lido de um `costumes.txt` feito à mão;
  - o selo do overlay: quando bate e quando não bate.
- **Host, com o dump** (só nesta máquina, pulado sem ele): a ferramenta gera a pasta, o selo e o índice com 99 trajes,
  e roda duas vezes com o mesmo resultado.
- **Build cruzado:** o título liga, o fim da imagem fica abaixo de `0xF000000` e as strings novas estão no executável.
- **Console, pelo dono:**
  - um curso SMB1 com o Cogumelo Estranho e o Cogumelo Misterioso;
  - os sons dos trajes;
  - as letras do título, tocadas pelo touchpad;
  - um toque no Editor de Cursos;
  - a opção do touchpad desligada.

## O que fica para quem implementar

- Onde o selo do overlay é gravado e como é lido.
- O tamanho e a cor do ponto do toque, desde que seja discreto.
- Se o modo só-cache do `smm1_data` vale para todas as plataformas (sem dump, com cache) ou só para o PS5. A regra é não
  mudar nada no PC quando o dump existe.
