# Menu do PS5 com as opções reais do Windows, etapa 1: plano de implementação

> **Para agentes:** SUB-SKILL OBRIGATÓRIA: use superpowers:subagent-driven-development ou superpowers:executing-plans
> para executar este plano tarefa por tarefa. Os passos usam caixas (`- [ ]`) para acompanhar o progresso.

**Objetivo:** ligar os cartões de Áudio, Jogo, Depuração e Controles do menu do PS5 ao `g_settings` do runtime, o
mesmo do Windows. Aplicar na hora e gravar no `smm2.ini`. Os demais cartões continuam simulados, com o selo "Prévia".

**Arquitetura:** os campos do `menu.json` ganham `"bind"`. O gerador emite `Bind` em cada `Field`. O modelo
(`MenuModel.hpp`) fala com um `Store` abstrato, e a ponte real são duas funções C em `runtime/settings.c`
(`settings_bind_get` e `settings_bind_set`), linkadas em todas as plataformas. O teste de host fornece implementações
falsas delas e não linka o `settings.c`.

**Tecnologias:** C++17 (header-only do modelo), C (`settings.c`), Python 3 (gerador), Dear ImGui 1.91.9, prospero-clang
no WSL.

**Especificação:** `docs/superpowers/specs/2026-12-15-ps5-menu-real-settings-design.md`

## Restrições globais

- O executável do PS5 tem de terminar abaixo de `0xEC00000` (fim da imagem; última build boa: `0xEBA8130`).
- `runtime/ps5_menu_assets.c` continua sem figuras (`gen_ps5_menu_assets ... - out.c`).
- Os testes de host nunca gravam no `smm2.ini` do jogador.
- Volume: slider de 0 a 200, passo 5, padrão 100 (`volume = pct / 100.0f`).
- Ícones dos botões: as opções na ordem do enum, `PROMPTS_AUTO=0, NINTENDO=1, XBOX=2, PLAYSTATION=3`.
- Idioma do jogo: as 12 entradas de `g_language_codes` (índice 0 = Auto), na mesma ordem.
- Confirmar aplica e grava. Cancelar e fechar não tocam no `g_settings`.
- Um cartão sem bind nunca lê nem grava o `g_settings`.
- Depois de cada build nova: confirmar PID 0 e enviar ao console (regra do dono).

## Foco da revisão

1. **`smm2.ini` ausente ou com valores fora do intervalo** (volume 7.5, `language=99`): o cartão mostra o valor
   limitado ao intervalo do campo, e o menu não quebra. Teste em `test_ps5_cursor.cpp`, Tarefa 2.
2. **Popup de idioma aberto quando o menu fecha** (touchpad + OPTIONS): nada é gravado. Teste na Tarefa 2.
3. **Valor mudado por fora com o menu fechado** (outro código grava o `g_settings`): ao reabrir, o cartão mostra o
   valor novo. Teste na Tarefa 2 (`Store` falso alterado entre `close` e `open`).
4. **Slider com passo 5 vindo de um valor fora da grade** (volume 103 lido do ini): o passo leva a 105 ou 100, e não a
   108 ou 98. Teste na Tarefa 2.
5. **HUD com FPS real 0 ou memória 0** (primeiro quadro): não desenha "0 FPS" nem um gráfico vazio quebrado; mostra
   "--". Teste na Tarefa 3.

---

### Tarefa 1: dados e gerador (bind, passo, reinício, campos novos)

**Arquivos:**
- Alterar: `docs/Menu-04/data/menu.json`, `docs/Menu-04/data/pt-BR.json`, `docs/Menu-04/data/en-US.json`
- Alterar: `recomp/tools/gen_ps5_menu_data.py`
- Gerado: `recomp/runtime/ui/ps5menu/MenuData.inc`
- Teste: `recomp/tools/test_gen_ps5_menu_data.py` (novo)

**Interfaces:**
- Produz, em `MenuData.inc`:
  - `enum Bind : uint8_t { B_none, B_volume, B_reverb, B_movie_audio, B_mute_in_background, B_language, B_skip_intro, B_show_memory, B_show_fps, B_prompts, B_menu_ab_swap, B_count };`
  - `Field` ganha `Bind bind; uint8_t step; bool restart;`, depois de `segments`.
  - `Fid` ganha `F_reverb`, `F_movieAudio`, `F_muteBg`, `F_skipIntro`, `F_prompts`, `F_abSwap`.

- [ ] **Passo 1: escrever o teste do gerador que falha.** `test_gen_ps5_menu_data.py` roda o gerador numa cópia
  temporária de `docs/Menu-04` e confere:
  - (a) o `.inc` contém `B_volume` e a linha do campo `volume` com `B_volume, 5, false`;
  - (b) `gameLang` tem 12 opções, e a primeira tem o id `auto`;
  - (c) `gameLang` tem `restart` verdadeiro;
  - (d) um `"bind": "nope"` faz o gerador sair com erro citando `nope`.
- [ ] **Passo 2:** `python -I tools/test_gen_ps5_menu_data.py` falha em (a).
- [ ] **Passo 3: dados.** No `menu.json`:
  - `volume`: `bind volume`, `min 0`, `max 200`, `step 5`, `initial 100`.
  - `gameLang`: `bind language`, `restart true`, opções `auto, ja, en-US, es, fr, de, it, nl, ru, ko, zh-CN, zh-TW`
    (chaves `o.lang.*`, com nomes nativos em pt-BR e en-US).
  - `graph`: `bind show_memory`.
  - `fpsCounter`: `bind show_fps`.
  - Novos toggles com bind:
    - `reverb` (Áudio, inicial on);
    - `movieAudio` (Áudio, inicial on);
    - `muteBg` (Áudio, off);
    - `skipIntro` (Jogo, off, `restart true`);
    - `abSwap` (Controles, off).
  - Nova escolha `prompts` (Controles) com `auto, nintendo, xbox, playstation`.
  - Strings pt-BR e en-US para os rótulos e ajudas novos, além de `stampPreview` ("Prévia" / "Preview") e
    `stampRestart` ("Reinicia" / "Restart").
- [ ] **Passo 4: gerador.**
  - Emitir `Bind` a partir de uma lista fixa no script, na ordem da interface acima. Um bind desconhecido faz
    `sys.exit("unknown bind: %s")`.
  - Emitir `step` (padrão 1) e `restart`.
  - Regenerar com `python -I tools/gen_ps5_menu_data.py ../docs/Menu-04 runtime/ui/ps5menu/MenuData.inc build/ps5_menu_figures.rgba`.
- [ ] **Passo 5:** o teste do gerador passa, e regenerar duas vezes dá saída idêntica (`cmp`).
- [ ] **Passo 6:** commit dos dados, do gerador, do `.inc` e do teste.

### Tarefa 2: o modelo lê e grava pelo `Store`

**Arquivos:**
- Alterar: `recomp/runtime/ui/ps5menu/MenuModel.hpp`
- Teste: `recomp/tools/test_ps5_cursor.cpp`

**Interfaces:**
- Consome: `data::Bind`, e `Field::bind`, `Field::step` e `Field::restart`, da Tarefa 1.
- Produz:
  - `struct Store { virtual int load(data::Bind b) = 0; virtual void save(data::Bind b, int v) = 0; };`
    - Valores: um toggle é 0 ou 1; uma escolha é o índice; o volume é a porcentagem.
  - `Model::store` (`Store *`, padrão `nullptr`, quando nada lê nem grava).
  - `Model::sync()`: para cada campo com bind, `val[f] = clamp(store->load(bind))` no intervalo do campo (escolha:
    0..count-1; slider: min..max). É chamado em `open()`.
  - `commit(f, v)`: depois de atualizar `val[f]`, chama `store->save(bind, v)` se o campo tiver bind e `store`
    existir.

- [ ] **Passo 1: testes que falham** em `test_ps5_cursor.cpp`, com um `FakeStore` (um array por bind e um contador de
  `save`):
  - `open` com `FakeStore{volume=150, reverb=0}`: `val[F_volume]==150` e `val[F_reverb]==0`.
  - Confirmar o popup de `prompts` na linha 3: `save(B_prompts,3)` uma vez.
  - Fechar com o popup de idioma aberto: nenhum `save`.
  - Cancelar o slider: nenhum `save`.
  - `load(B_language)=99`: `val==11`. `load(B_volume)=-20`: `val==0`.
  - Store alterado entre `close` e `open`: o valor novo aparece.
  - Volume 103 e um passo +1: 105. Volume 103 e um passo -1: 100.
  - `F_speakers` (sem bind) mudado: nenhum `save`.
- [ ] **Passo 2:** compilar e rodar `test_ps5_cursor`. Os testes novos falham.
- [ ] **Passo 3: implementar.**
  - `Store`, `sync`, e o `save` no `commit`.
  - `slider_step(d)`: se o valor está fora da grade, vai até o próximo múltiplo de `step` no sentido de `d`. Senão,
    soma `d * step`. Depois limita ao intervalo.
  - `slider_at`: arredonda ao múltiplo de `step`.
- [ ] **Passo 4:** `test_ps5_cursor` passa inteiro (os 93 anteriores e os novos).
- [ ] **Passo 5:** commit.

### Tarefa 3: a ponte com o `g_settings`, os selos e o HUD real

**Arquivos:**
- Alterar: `recomp/runtime/settings.c`, `recomp/runtime/settings.h`
- Alterar: `recomp/runtime/ui/ps5_menu.mm`
- Teste: `recomp/tools/test_ps5_menu.cpp`

**Interfaces:**
- Consome: `Store` e `Model::store`, da Tarefa 2.
- Produz, em `settings.h`:
  - `int settings_bind_get(int bind);`
  - `void settings_bind_set(int bind, int value);`
    - Aplica no `g_settings` e chama `settings_save()`.
    - Os números seguem a ordem de `data::Bind` (1 = volume ... 10 = menu_ab_swap). `settings.h` documenta a lista,
      e um `static_assert` no `ps5_menu.mm` compara `B_count == 11`.
  - `uint64_t settings_bind_memory(void);`: `plat_memory_used(NULL)`.

- [ ] **Passo 1: testes que falham** em `test_ps5_menu.cpp`. O teste define `settings_bind_get`, `settings_bind_set`
  e `settings_bind_memory` falsos, gravando num array.
  - Abrir o menu com o falso `volume=120`: a captura do Áudio mostra 120%, e `F_volume` não tem o selo "Prévia".
  - O cartão de `speakers` tem o selo "Prévia".
  - O cartão de `gameLang` tem o selo "Reinicia".
  - O rodapé não contém o texto de `simNote`.
  - HUD com `fps=0`: desenha "-- FPS". Com `fps=59.6` e `memória=3.5 GiB`: "60 FPS" e "3,50 GiB" em pt-BR, sem
    `simNote`.
  - Verificar pelo texto que vai à lista de desenho, como o teste já faz com outros textos.
- [ ] **Passo 2:** compilar e rodar `test_ps5_menu`. Falha.
- [ ] **Passo 3: implementar.**
  - **Ponte** em `settings.c`: um `switch` por bind; o volume por `lroundf(volume*100)`; `language` e `prompts`
    limitados ao intervalo dos enums.
  - **`ps5_menu.mm`:**
    - uma `struct SettingsStore : menu_ps5::Store` que chama a ponte, instalada no `model()`;
    - o selo "Prévia" em todo cartão Choice, Toggle ou Slider sem bind, no lugar do selo de opção, usando o
      `L.stamp` atual;
    - o selo "Reinicia" quando `restart`;
    - o rodapé sem `simNote`;
    - o HUD com `io.Framerate` arredondado e a memória de `settings_bind_memory()`; o histórico do gráfico com amostras
      reais a cada 500 ms (o `hud_samples` passa a receber um anel de amostras reais);
    - o texto `sim` sai dos blocos do HUD.
- [ ] **Passo 4:**
  - `test_ps5_menu` passa nas duas variantes de assets (com e sem figuras).
  - Os testes `test_ps5_cursor` e `test_ps5_pad_shortcut` continuam passando.
  - Revisar as capturas do Áudio, do Jogo e do HUD em `build/ps5shots5`.
- [ ] **Passo 5:** commit.

### Tarefa 4: build do PS5, tamanho, console e documentação

**Arquivos:**
- Alterar: `docs/superpowers/plans/2026-12-08-ps5-port.md` (5B: etapa 1 feita, com os números da build)

- [ ] **Passo 1:**
  - Build do título: `bash recomp/build/ps5_build_title.sh` no WSL. Recriar o script se ele não existir: `make`
    `ps5-runtime-objects` mais `ps5/tools/build.sh` do template.
  - Resultado esperado: `rc=0`.
- [ ] **Passo 2:** `llvm-readelf -lW build/ps5/eboot.elf`. O fim do maior segmento (vaddr + memsz) tem de ficar abaixo
  de `0xEC00000`. Se passar, parar e avisar o dono.
- [ ] **Passo 3:** confirmar PID 0 com `ps5_foreground_app` e enviar com
  `python -I recomp/ps5/deploy_eboot.py <eboot.bin> <eboot.elf> --label before-settings1`.
- [ ] **Passo 4: verificação no console, com o dono.**
  - Abrir o jogo, mudar volume, reverb e Contador de FPS, e fechar o jogo.
  - Por FTP, `smm2.ini` tem os valores novos.
  - Reabrir: os cartões mostram os mesmos valores, e o HUD mostra o FPS real.
- [ ] **Passo 5:** atualizar o roadmap (5B, etapa 1 feita, com a sha da build e o fim da imagem) e commitar.
