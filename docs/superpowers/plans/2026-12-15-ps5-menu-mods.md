# Menu do PS5, aba Mods real: plano de implementação

> **Para agentes:** SUB-SKILL OBRIGATÓRIA: use superpowers:subagent-driven-development ou superpowers:executing-plans
> para executar este plano tarefa por tarefa. Os passos usam caixas (`- [ ]`) para acompanhar o progresso.

**Objetivo:** a aba Mods do menu do PS5 passa a ter os nove mods offline do jogo com o valor real, gravado em
`/app0/smm2mods.ini`, e a lista dos mods instalados em `/app0/mods`, com liga/desliga e ordem.

**Arquitetura:**

- **Campos novos no `menu.json`:** nove toggles e uma escolha, que entram nos `Bind` do gerador.
- **Repasse dos binds:** `settings_bind_get` e `settings_bind_set` repassam os binds de mod para `game_mod_bind_get` e
  `game_mod_bind_set`. A versão weak delas fica em `runtime/game_hooks.c` e a real em
  `games/smm2/mods/ps5_mods.c`, que só o título do PS5 linka.
- **Mods instalados:** viram um campo de tipo novo, `modlist`. O modelo fala com uma interface `ModList`. No título,
  ela é implementada sobre `runtime/usermods.h`; nos testes, por uma lista falsa.

**Tecnologias:** C++17 (modelo header-only), C (runtime, mods), Python 3 (gerador), Dear ImGui 1.91.9, prospero-clang
no WSL.

**Especificação:** `docs/superpowers/specs/2026-12-15-ps5-menu-mods-design.md`

## Restrições globais

- **Tamanho do executável:** a imagem do PS5 tem de terminar abaixo de `0xEC00000`; hoje termina em `0xE534F88`. Se
  uma build passar de `0xEB00000`, pare e avise o dono.
- **Nada de Endless ou online:** o título não linka `games/smm2/mods/settings.c`, `endless.o`, `online*.o`,
  `bridge.o`, `world.o` nem `superworld.o`.
- **Caminhos no PS5:** o ini dos mods é `/app0/smm2mods.ini` e os mods instalados ficam em `/app0/mods`.
- **Outras plataformas:** Windows, Linux e macOS não mudam de comportamento. O que é só do PS5 fica atrás de
  `__PROSPERO__` ou no `ps5_mods.c`.
- **Gravação:** confirmar aplica e grava; cancelar e fechar não gravam nada. A exceção é a lista de instalados, que
  aplica cada ação na hora (ligar, desligar, mover), como no Windows.
- **Testes de host:** nunca gravam no `smm2.ini`, no `smm2mods.ini` nem em `mods/` do jogador.
- **Console:** depois de cada build nova, confirmar PID 0 e enviar ao console (regra do dono).
- **Binds:** a numeração segue a ordem de `BINDS` no gerador. Os novos entram depois de `menu_ab_swap` (10), nesta
  ordem: `mods_order` (11), `mod_shell_jumps` (12), `mod_pound_hop` (13), `mod_spin_catch` (14),
  `mod_oneway_ledge` (15), `mod_fire_climb` (16), `mod_muncher` (17), `mod_overlap_pipes` (18), `mod_long_down` (19),
  `mod_smw_goal` (20). `B_count` passa a 21.
- **Botões do PS5** (bits do scePad): Triângulo = `0x1000`, Quadrado = `0x8000`.

## Foco da revisão

1. **`smm2mods.ini` ausente:** a Cortina do SMW aparece ligada (o padrão do mod) e os outros mods desligados. Teste na
   Tarefa 4 (o toggles falso devolve o padrão).
2. **Pasta de mod removida por FTP com o jogo aberto:** ao reabrir o menu, a lista é lida de novo, e um índice fora
   do intervalo não faz nada. Teste na Tarefa 3 (a lista falsa encolhe entre `close` e `open`).
3. **Mover no topo ou no fim da lista:** nada acontece, e o cursor não sai da lista. Teste na Tarefa 3.
4. **Fechar o menu com a lista aberta:** a lista fecha, e as ações já feitas ficam. Teste na Tarefa 3.
5. **Ordem "Alfabética" com nomes iguais ou acentuados:** a ordenação é estável, e ligar a linha N liga a pasta
   certa (índice real, não o exibido). Teste na Tarefa 3.

---

### Task 1: Data: the mod cards, the order bind and the modlist type

**Arquivos:**
- Modificar: `docs/Menu-04/data/menu.json`, `pt-BR.json`, `en-US.json`, `recomp/tools/gen_ps5_menu_data.py`,
  `recomp/runtime/ui/ps5menu/MenuData.inc` (gerado).
- Teste: `recomp/tools/test_gen_ps5_menu_data.py`.

**Interfaces:**
- Produz:
  - `data::B_mods_order` … `data::B_mod_smw_goal` (11..20) e `B_count == 21`;
  - `data::Type::ModList`;
  - os campos `F_modShellJumps`, `F_modPoundHop`, `F_modSpinCatch`, `F_modOnewayLedge`, `F_modFireClimb`,
    `F_modMuncher`, `F_modOverlapPipes`, `F_modLongDown`, `F_modSmwGoal` e `F_installed`, além dos existentes
    `F_modsCount` e `F_order`;
  - as strings `S_modsNone` ("Nenhum mod em /app0/mods" / "No mods in /app0/mods") e `S_modsSummary`
    ("%d de %d ligados" / "%d of %d on").

- [ ] **Step 1: Write the failing test.** Em `test_gen_ps5_menu_data.py`, verificar que:
  - cada um dos nove ids `modShellJumps` … `modSmwGoal` está na página `mods` com o `B_mod_*` correspondente;
  - todos começam em 0, menos `modSmwGoal`, que começa em 1;
  - os grupos são `g.modsMoves` (os seis primeiros), `g.modsEditor` (`modOverlapPipes`) e `g.modsLook`
    (`modLongDown` e `modSmwGoal`);
  - `installed` tem `Type::ModList`, `restart` igual a `true` e `B_none`;
  - `order` tem `B_mods_order`, opções `priority` e `alpha`, e 0 no início;
  - `BINDS` termina em `mod_smw_goal` e a linha do enum tem `B_count` depois de `B_mod_smw_goal`;
  - existe `help` para os nove mods nas duas línguas.
- [ ] **Step 2:** rodar `python -I tools/test_gen_ps5_menu_data.py`. Esperado: FAIL nas linhas novas.
- [ ] **Step 3: Implement.**
  - Gerador: em `BINDS`, acrescentar os dez binds na ordem das restrições globais; em `TYPES`, acrescentar
    `"modlist": "ModList"`.
  - `menu.json`:
    - acrescentar os nove toggles (ícone `Mods`) e o campo `installed` (ícone `List`, tipo `modlist`) antes de
      `modsCount`;
    - em `order`, trocar as opções para `priority`/`alpha` com bind `mods_order`.
  - `pt-BR.json` e `en-US.json`: rótulos, ajudas, grupos e as strings novas. Os rótulos pt-BR são os da tabela da
    especificação, com "(SMM1)" nos movimentos. As ajudas são a descrição do Windows traduzida (de
    `games/smm2/mods/smm1_extras.c`, `smw_goal.c` e `muncher_hitbox.c`), sem a frase "Takes effect...".
  - Regenerar com `python -I tools/gen_ps5_menu_data.py ../docs/Menu-04 runtime/ui/ps5menu/MenuData.inc build/ps5_menu_figures.rgba`.
- [ ] **Step 4:** rodar o teste do gerador e `bash ../.superpowers/sdd/2026-12-15-ps5-menu-mods/t.sh`. Esperado:
  PASS. O `t.sh` é uma cópia do `t3.sh` do plano anterior que também roda o teste do gerador. Os testes de host
  podem precisar só de `B_count` no `static_assert` do `ps5_menu.mm` (11 → 21).
- [ ] **Step 5: Commit.**

### Task 2: Bridge: settings forwards the mod binds; mods_order kept in smm2.ini

**Arquivos:**
- Modificar: `recomp/runtime/settings.h`, `settings.c`, `game_hooks.c`.
- Teste: `recomp/tools/test_settings_bind.c` (novo).

**Interfaces:**
- Consome: a numeração da Tarefa 1.
- Produz:
  - `int game_mod_bind_get(int bind)` e `void game_mod_bind_set(int bind, int v)`. A versão weak (em
    `game_hooks.c`) devolve 0 e não faz nada.
  - O campo `int mods_order` em `Settings` (0 = prioridade, 1 = alfabética), gravado como `mods_order = 0|1`.

- [ ] **Step 1: Write the failing test.** O `test_settings_bind.c` compila `runtime/settings.c` com stubs mínimos
  para as dependências e `LARECOMP_SETTINGS` apontando para um arquivo temporário. Ele verifica:
  - `settings_bind_set(11, 1)` deixa `settings_bind_get(11) == 1`, e o arquivo contém `mods_order = 1`;
  - `settings_bind_set(11, 7)` limita a 1;
  - os binds 12..20 chegam a uma `game_mod_bind_get/set` falsa definida no teste, com o mesmo número e valor, sem
    gravar o `smm2.ini` (o arquivo não muda);
  - `settings_bind_get(1)` depois de `settings_bind_set(1, 105)` devolve 105, que é o ida e volta do `lroundf`
    (pendência menor da revisão anterior);
  - um bind desconhecido (99) devolve 0 e não grava.
- [ ] **Step 2:** compilar e rodar com o clang do host, por exemplo
  `clang -std=c11 -Iruntime tools/test_settings_bind.c runtime/settings.c <stubs> -o build/test_settings_bind.exe`.
  Esperado: FAIL.
- [ ] **Step 3: Implement.** Em `settings.c`:
  - get/set do 11 sobre `mods_order`;
  - 12..20 repassados à `game_mod_bind_*`;
  - carregar e gravar `mods_order`.

  Em `game_hooks.c`, as versões weak. Se o `settings.c` puxar dependências demais para o host, o teste fornece stubs
  delas. Não mude o `settings.c` para isso.
- [ ] **Step 4:** acrescentar o teste ao `t.sh` e rodar tudo. Esperado: PASS.
- [ ] **Step 5: Commit.**

### Task 3: Model: ModList, the installed-mods list editor and the alphabetical order

**Arquivos:**
- Modificar: `recomp/runtime/ui/ps5menu/MenuModel.hpp`.
- Teste: `recomp/tools/test_ps5_cursor.cpp`.

**Interfaces:**
- Consome: `Type::ModList`, `F_installed`, `F_order` e `B_mods_order`.
- Produz:
  - a interface abaixo, com `ModList *mods` no `Model` (nenhum: o cartão mostra o aviso e não abre);
  - `Edit::Mods`, com `mods_cursor`, `mods_first` e `mods_rows[64]`, que guarda os índices reais na ordem exibida;
  - `int mods_shown(int *rows, int cap)`, que preenche os índices reais na ordem exibida (estável, por nome
    ignorando maiúsculas quando `val[F_order] == 1`).

```cpp
struct ModList {
    virtual int count() = 0;
    virtual bool get(int i, char *name, size_t cap, bool *on) = 0;  // (in priority order: the last one wins)
    virtual void set_enabled(int i, bool on) = 0;                   // (applied and written at once)
    virtual void move(int i, int delta) = 0;
    virtual void rescan() = 0;                                      // (at each open: folders change over FTP)
    virtual ~ModList() = default;
};
```

- [ ] **Step 1: Write the failing test.** Uma `FakeModList` (3 pastas: "Zeta", "alpha", "Beta"; a segunda ligada)
  registra as chamadas. Verificar que:
  - `act(F_installed)` abre `Edit::Mods` com o cursor em 0, e `open()` chamou `rescan()`;
  - Baixo e Cross ligam o índice real 1 → `set_enabled(1, false)`;
  - Quadrado (`0x8000`) move para cima e Triângulo (`0x1000`) move para baixo: `move(i, -1)` e `move(i, +1)`, e o
    cursor acompanha a pasta;
  - mover no topo ou no fim não chama `move`;
  - com `val[F_order] = 1`, a exibição fica `alpha, Beta, Zeta`; Cross na linha 0 chama `set_enabled(1, …)`; Quadrado
    e Triângulo não chamam `move`;
  - com a lista encolhida para 1 entre `close` e `open`, o cursor fica em 0 e nada fora do intervalo é chamado;
  - Círculo fecha a lista; `close()` com a lista aberta fecha sem outra chamada;
  - sem `ModList`, ou com `count() == 0`, `act(F_installed)` não abre nada.
- [ ] **Step 2:** rodar `t.sh`. Esperado: FAIL ao compilar ou nas verificações novas.
- [ ] **Step 3: Implement** em `MenuModel.hpp`:
  - `activate` do tipo `ModList`;
  - em `Edit::Mods`, o D-pad move o cursor, e Cross, Quadrado, Triângulo e Círculo fazem o que o teste diz;
  - `cancel_edit` e `close` fecham a lista;
  - `open()` chama `mods->rescan()`.

  Com o ponteiro, clicar numa linha põe o cursor nela e alterna o estado. A geometria das linhas é a do popup de
  escolha (`PopupGeo`), com até 6 visíveis e rolagem.
- [ ] **Step 4:** rodar `t.sh`. Esperado: PASS.
- [ ] **Step 5: Commit.**

### Task 4: Glue: games/smm2/mods/ps5_mods.c

**Arquivos:**
- Criar: `recomp/games/smm2/mods/ps5_mods.c`.
- Modificar: `recomp/runtime/usermods.h` (`USERMODS_DIR` = `"/app0/mods"` em `__PROSPERO__`).
- Teste: `recomp/tools/test_ps5_mods.c` (novo).

**Interfaces:**
- Consome:
  - `smm1_extras_toggles` e `smm1_extras_toggles_changed`;
  - `smw_goal_toggles` e `smw_goal_toggles_changed`;
  - `muncher_hitbox_toggles` e `muncher_hitbox_toggles_changed`.

  Todas com a assinatura de `GameModToggle` de `games/smm2/mods/settings.c`.
- Produz:
  - `game_mod_bind_get` e `game_mod_bind_set` (reais);
  - `mod_ini_set(const char *key, const char *val)`, com a mesma semântica da versão de `settings.c`, sobre
    `getenv("RECOMP_MOD_INI")` ou `"/app0/smm2mods.ini"`;
  - `bool quick_retry_on(void)`, que devolve falso;
  - `uint8_t *smm1_sound_file(const char*, size_t*)`, que devolve NULL;
  - `rov_read_game` e `rov_free`: primeiro o arquivo do mod instalado (`usermods_find`), depois
    `/app0/extracted/romfs/<rel>`;
  - `game_romfs_overlay()`, que devolve `usermods_overlay` num buffer estático;
  - um construtor que faz `setenv("RECOMP_MOD_INI", "/app0/smm2mods.ini", 0)`.

  Tabela de rótulos, por começo do rótulo em inglês:

  | Bind | Mod | Começo do rótulo |
  |---|---|---|
  | 12 | smm1_extras | "Mid-air shell jumps" |
  | 13 | smm1_extras | "Ground pound hop" |
  | 14 | smm1_extras | "Catch while spin jumping" |
  | 15 | smm1_extras | "One-way wall ledge" |
  | 16 | smm1_extras | "Fire Flower wall climb" |
  | 17 | muncher_hitbox | "Muncher hit box" |
  | 18 | smm1_extras | "Overlapping pipes" |
  | 19 | smm1_extras | "Full death fanfare" |
  | 20 | smw_goal | "SMW goal wipe" |

- [ ] **Step 1: Write the failing test.** O `test_ps5_mods.c` compila o `ps5_mods.c` com `*_toggles` e
  `*_toggles_changed` falsos, cujas listas imitam as reais, incluindo entradas que o PS5 não mostra, como
  "SMM1 title letters". Também traz `usermods_*` falsos e `RECOMP_MOD_INI` num arquivo temporário. Verificar que:
  - `game_mod_bind_get(20)` devolve o padrão falso (1);
  - `game_mod_bind_set(12, 1)` põe a entrada "Mid-air shell jumps" em 1 e chama `smm1_extras_toggles_changed` uma
    vez;
  - um rótulo que falta (as listas falsas sem "Muncher hit box") faz `get(17)` devolver 0 e `set(17, 1)` não chamar
    nada;
  - `mod_ini_set("a", "1")` seguido de `mod_ini_set("a", "0")` deixa uma linha `a=0`;
  - `quick_retry_on()` é falso.
- [ ] **Step 2:** compilar e rodar. Esperado: FAIL, porque o arquivo ainda não existe.
- [ ] **Step 3: Implement** o `ps5_mods.c`. A cada get e set, a busca chama `*_toggles` (que relê o estado do mod) e
  procura a entrada por `strncmp` com o começo do rótulo.
- [ ] **Step 4:** acrescentar o teste ao `t.sh` e rodar. Esperado: PASS.
- [ ] **Step 5: Commit.**

### Task 5: Menu drawing: the mod cards, the installed list and the real count

**Arquivos:**
- Modificar: `recomp/runtime/ui/ps5_menu.mm`.
- Teste: `recomp/tools/test_ps5_menu.cpp`.

**Interfaces:**
- Consome: as Tarefas 1 a 3.
- Produz: `UsermodsList : ModList`, sobre `usermods_scan`, `_count`, `_get`, `_set_enabled` e `_move`, declaradas
  `extern "C"` no `ps5_menu.mm`. O `model()` a liga ao `Model::mods`.

- [ ] **Step 1: Write the failing test.** No `test_ps5_menu.cpp`, as `usermods_*` falsas têm 2 pastas, uma ligada, e
  o bridge falso tem `g_fake[20] = 1` e `g_fake[12] = 1`. Verificar, com `ps5_menu_drew`, que:
  - o cartão "Mods instalados" mostra "1 de 2 ligados";
  - "Mods ativos" mostra "3 de 11 ligados" (nove do jogo mais duas pastas);
  - não há "Prévia" na aba Mods;
  - "Mods instalados" tem o selo "Reinicia";
  - com zero pastas, o cartão mostra "Nenhum mod em /app0/mods";
  - com a lista aberta, os nomes das pastas aparecem, e a ajuda do rodapé cita Quadrado e Triângulo.

  Tirar capturas das telas `ps5_mods_1080p` e `ps5_mods_list_1080p`.
- [ ] **Step 2:** rodar `t.sh`. Esperado: FAIL.
- [ ] **Step 3: Implement:**
  - o desenho do cartão `ModList` (resumo à direita);
  - o painel da lista, no estilo do `ChoicePopup`: nome, interruptor por linha, rolagem e rodapé com os botões;
  - o texto real do `F_modsCount`;
  - o `UsermodsList`;
  - `static_assert(data::B_count == 21)`.
- [ ] **Step 4:** rodar `t.sh` e olhar as capturas. Esperado: PASS, e o painel legível em 720p e 1080p.
- [ ] **Step 5: Commit.**

### Task 6: Title: link the mods, drop their stubs, build, deploy, console test

**Arquivos:**
- Modificar (template local, fora do repositório): `~/SMM2-Template-smm2/ps5/CMakeLists.txt` e
  `ps5/src/smm2_game_hook_stubs.c`.
- Modificar: `recomp/Makefile`, só se `ps5_mods.o` não for compilado pelo alvo `ps5-runtime-objects`.

**Interfaces:**
- Consome: todas as tarefas anteriores.

- [ ] **Step 1:** acrescentar à lista do título:
  - `rt/games/smm2/mods/smm1_extras.o`, `smw_goal.o`, `muncher_hitbox.o` e `ps5_mods.o`;
  - `rt/games/smm2/mods/smm1/smm1_audio.o` e `lyt_formats.o`;
  - `rt/usermods.o` e `rt/mods.o`.

  Remover dos stubs: `smm1_extras_after`, `game_audio_mix`, `mods_dir`, `mods_overlay`, `mods_romfs_override` e
  `usermods_note_crash`.
- [ ] **Step 2:** rodar `bash recomp/build/ps5_build_title.sh`. Esperado: `rc=0`.
  - Se faltar algum símbolo, implemente-o no `ps5_mods.c` com o comportamento "mod desligado" e registre no ledger.
    Nunca linke um `.o` de Endless ou online.
- [ ] **Step 3:** medir o fim da imagem com `llvm-readelf -lW build/ps5/eboot.elf`. Esperado: abaixo de `0xEB00000`;
  se passar, pare.
- [ ] **Step 4:** confirmar PID 0 e enviar com `deploy_eboot.py --label before-mods`.
- [ ] **Step 5:** pedir ao dono o teste da especificação:
  1. ligar Canos sobrepostos e sobrepor dois canos no editor;
  2. desligar a Cortina do SMW e conferir a transição do SMM2;
  3. reiniciar o jogo e conferir se os valores ficaram (baixar `/app0/smm2mods.ini` por FTP);
  4. criar uma pasta de mod de teste em `/app0/mods/teste/romfs/` e conferir se ela aparece, se liga e se, depois de
     reiniciar, o log mostra a sobreposição.
- [ ] **Step 6:** registrar no roadmap (5B, etapa 2) e fazer o commit.
