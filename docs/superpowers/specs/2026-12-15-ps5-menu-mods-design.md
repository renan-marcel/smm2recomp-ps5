# Menu do PS5: aba Mods real

**Data:** 2026-12-15.

**Origem:** roadmap 5B, etapa 2. O dono pediu "Vamos implementar a aba Mods". O Online fica para um plano próprio.

## Intenção

Hoje, no PS5, a aba Mods do menu é simulada. A partir deste plano ela passa a ter:

- **Os mods do jogo que funcionam offline e sem arquivos extras.** Cada um é um cartão liga/desliga com o valor real, gravado em `/app0/smm2mods.ini`.
- **Os mods instalados pelo jogador** (pastas em `/app0/mods`), com cada pasta ligada ou desligada e a ordem entre elas.

Os textos aparecem em pt-BR e em en-US.

A abordagem é a 1, escolhida pelo dono: cada mod é um cartão fixo no `menu.json`, ligado ao valor real, como já funcionam Volume e FPS.

## O que entra e o que fica de fora

**Entram nove mods do jogo, em três grupos:**

| Grupo (pt-BR) | Mod (rótulo pt-BR) | Chave no ini | Padrão |
|---|---|---|---|
| Movimentos do SMM1 | Pulo com casco no ar | `smm1_shell_jumps` | desligado |
| | Salto antes do ground pound | `smm1_pound_hop` | desligado |
| | Pegar itens no spin jump | `smm1_spin_catch` | desligado |
| | Beirada na parede de mão única | `smm1_oneway_ledge` | desligado |
| | Escalada com a Fire Flower | `smm1_fire_climb` | desligado |
| | Hit box do Muncher | `muncher_smm1_hitbox` | desligado |
| Editor | Canos sobrepostos | `smm1_overlap_pipes` | desligado |
| Visual e som | Fanfarra completa ao cair | `smm1_long_down` | desligado |
| | Cortina de fim de fase do SMW | `smw_goal_wipe` | **ligado** |

- Os rótulos dos movimentos levam "(SMM1)", como no Windows.
- A ajuda de cada cartão é a descrição do Windows traduzida.
- Os padrões são os do Windows.

**Entram também os mods instalados:**

- **Cartão "Mods instalados".** Mostra o resumo "N de M ligados".
  - Com A, abre uma lista no estilo dos popups do menu, com as pastas na ordem de prioridade: a última vence.
  - Em cada linha, A liga ou desliga a pasta, e □/△ movem a pasta para cima ou para baixo.
  - O cartão leva o selo "Reinicia", porque a RomFS é montada na abertura do jogo.
  - Sem nenhuma pasta, o cartão mostra "Nenhum mod em /app0/mods" e não abre a lista.
- **Cartão "Ordem"** (o simulado de hoje, agora real). Tem duas opções:
  - "Prioridade": mostra a ordem real, e mover é permitido.
  - "Alfabética": só muda a exibição, e mover fica desligado.
  - A escolha fica no `smm2.ini`, numa chave nova: `mods_order`.
- **Cartão "Mods" (somente leitura).** É o cartão simulado de hoje. Mostra o total de mods ligados: os do jogo mais os instalados.

**Ficam de fora:**

- **Os que dependem do dump do SMM1:** Lanky Mario, fantasias e letras do título.
- **Os que dependem do Endless, do 100 Mario ou do online:**
  - 100 Mario;
  - cartão de curso do SMM1;
  - todas as dificuldades abertas;
  - pré-carregar cursos;
  - co-op;
  - retorno rápido;
  - sem filtro de palavras;
  - cursos "quebrados".
- **GameBanana**, porque precisa de rede.
- **Instalar e remover mods pelo menu.** No PS5 o jogador copia as pastas por FTP.

## Restrições

- **Limite de tamanho do executável.** A imagem do PS5 precisa terminar abaixo de `0xEC00000`. Hoje termina em `0xE534F88`, o que dá cerca de 6,8 MB de folga.
  - Estimativa deste plano: cerca de 0,7 MB, contando código e o BSS do `smm1_audio` (416 KB).
  - Cada build é medida. Se uma build passar de `0xEB00000`, a execução para e o dono é avisado.
- **Nada de Endless ou online no título.** O `games/smm2/mods/settings.c` do Windows não entra, porque o construtor dele registra os desvios de Endless, online e bridge.
- **Caminhos absolutos no PS5.** O diretório de trabalho do título não é `/app0`, então no PS5:
  - o ini dos mods é `/app0/smm2mods.ini`;
  - os mods instalados ficam em `/app0/mods`.
- **Windows, Linux e macOS sem mudança de comportamento.** O que é só do PS5 fica atrás de `__PROSPERO__` ou em arquivos que só o título linka.
- **Privacidade.** Nenhum arquivo do jogo nem dump entra no Git.

## Como funciona

1. **Ligação dos mods** (`games/smm2/mods/ps5_mods.c`, linkado só no título do PS5):
   - **Tabela de mods:** cada entrada tem o bind do menu, a função `*_toggles` e a `*_toggles_changed` do mod, e o começo do rótulo em inglês do Windows (por exemplo, "Mid-air shell jumps").
     - Na leitura, o arquivo busca na lista de opções do mod a entrada com esse rótulo e devolve o valor.
     - Na gravação, escreve o valor e chama `*_toggles_changed`, que aplica o valor e grava a chave no ini, como no Windows.
   - **Funções que o `settings.c` do Windows forneceria:**
     - `mod_ini_set`, que grava no ini do PS5;
     - `quick_retry_on`, que devolve falso;
     - `smm1_sound_file`, que devolve NULL porque não há dump.
   - **Leitura da RomFS do jogo** (`rov_read_game` e `rov_free`). A sobreposição dos mods instalados vale também aqui.
   - **Sobreposição dos mods instalados** (`game_romfs_overlay`).
   - **Variável de ambiente:** `RECOMP_MOD_INI=/app0/smm2mods.ini`, definida ao iniciar quando ainda não existe.
2. **O menu** passa a ter os binds novos `B_mod_*`, um por mod, e `B_mods_order`.
   - O `settings_bind_get` e o `settings_bind_set` (em `runtime/settings.c`) repassam esses binds para `game_mod_bind_get` e `game_mod_bind_set`.
   - No `game_hooks.c`, a versão padrão (weak) dessas funções devolve 0. A versão real fica no `ps5_mods.c`.
   - Os mods instalados usam a API de `runtime/usermods.h` (`usermods_count`, `_get`, `_set_enabled` e `_move`). Para os testes de host, ela passa por uma interface no `MenuModel.hpp`, do mesmo jeito que o `Store`.
3. **O título** (template local) passa a linkar:
   - `smm1_extras.o`, `smw_goal.o`, `muncher_hitbox.o`;
   - `smm1/smm1_audio.o`, `smm1/lyt_formats.o`;
   - `usermods.o`, `mods.o`, `ps5_mods.o`.

   E remove os stubs correspondentes: `smm1_extras_after`, `game_audio_mix`, `mods_dir`, `mods_overlay`, `mods_romfs_override` e `usermods_note_crash`.
4. **`USERMODS_DIR`** vale `/app0/mods` quando a build é do PS5 (`__PROSPERO__`).

## Testes

- **Gerador:**
  - os nove cartões têm bind e padrão corretos;
  - o "Mods instalados" é do tipo lista e tem o selo "Reinicia";
  - o "Ordem" tem bind;
  - há textos em pt-BR e en-US para todos.
- **Modelo e menu (host):**
  - o cartão mostra o valor que o Store lê;
  - confirmar uma mudança grava só uma vez;
  - na lista de instalados, ligar, desligar e mover passam pela interface;
  - no modo "Alfabética", mover não faz nada;
  - sem pastas, o cartão mostra o aviso;
  - o resumo "N de M" bate com o estado.
- **Ligação dos mods (host):** com `*_toggles` falsos, ler e gravar pelo rótulo funciona; um rótulo que não existe devolve 0 e não grava.
- **Console:**
  1. ligar "Canos sobrepostos" e sobrepor dois canos no editor;
  2. desligar a "Cortina do SMW" e ver a transição do SMM2;
  3. reabrir o jogo e conferir se o `smm2mods.ini` manteve os valores;
  4. colocar uma pasta de mod de teste em `/app0/mods`, ligar e reiniciar para conferir.

## Fica para o executor decidir

- O layout da lista de instalados, desde que siga o visual dos popups atuais.
- A redação final das ajudas em pt-BR.
