# Online no PS5: a aba Online do PC, portada

**Data:** 2026-12-16 · **Branch:** `ps5/online` (smm2recomp) e `ps5/online` (template `SMM2-Template-smm2`)

## Intenção

O dono quer jogar online no PS5 como no PC: os mesmos serviços, as mesmas escolhas e o mesmo comportamento da aba
**Online** do menu do PC (`runtime/ui/mods_page.mm` `online_page`, `runtime/ui/online_rows.mm`,
`runtime/ui/online_setup.mm`, `games/smm2/mods/online_setup.c`, `ocw.c`, `course_pack.c`). Ordem confirmada pelo dono,
fase a fase; o teste no console é feito por ele depois da última fase.

## O que o PC faz (a referência)

- **Online service → "Choose a service"**: abre a página "Online service" (a mesma do primeiro início) com três
  escolhas, cada uma com o que precisa embaixo:
  - **OpenCourse World (recommended)**: Domain, Address (opcional), Token (22 caracteres, secreto) → `ocw-config.json`.
  - **Nextendo Network**: conta gratuita; login no navegador (OAuth com PKCE, retorno em `127.0.0.1`); Course World,
    Endless Challenge e **Network Play** (co-op e versus).
  - **My own course server**: Address (`http://...`) e Token (secreto) → `server=` / `token=` em `smm2mods.ini`;
    sem Network Play.
  - E **Keep what I have**, **Later**, **Don't ask again**; a nota "Saved. Restart the game for it to take effect."
- **Offline courses** (o pacote de fases do 100 Mario): Use it, Delete the course pack, About these courses.
- **Online backend** (ours, local-nex, nextendo, ocw) e **Restart the game now**.
- **Nextendo account**: Sign in / estado / Sign out.
- Aviso "You're offline..." quando o jogo pede a rede e o serviço não está pronto.

## O que o PS5 tem hoje

- `make ps5-runtime-objects` já compila **toda** a rede (`runtime/net/*`, `services/bsd.c`, `ssl.c`, `names.c`,
  `ldn.c`) e **todos** os mods (`games/smm2/mods/*`); o template liga uma lista fixa e põe stubs no resto
  (`ps5/src/smm2_game_hook_stubs.c`: `net_*` "offline", `nextendo_*` vazios, `vlan_*` desligada).
- Ligada a rede, o título linka sem nenhum símbolo faltando (verificado): os sockets e o DNS do SDK (FreeBSD)
  cobrem `hostsock.h`.
- Os mods do título são um subconjunto offline; `ps5_mods.c` fornece versões vazias de `mod_ini_set`,
  `mod_challenge`, `quick_retry_*`, `bridge_endless_course`, `endless_miss_demo`, `mod_hundred_offered`. Ligar os mods
  online colide com elas e com os stubs de hook do template (`smm2_mod_after`, `smm2_ocw_header`, `smm2_relax_ok`,
  `guest_call_orig`).
- O teclado do jogo (`menu_keyboard_run`) é um stub que cancela. O SDK tem `libSceImeDialog` (teclado do sistema) e
  `sceSystemServiceLaunchWebBrowser` (navegador do console).
- Um boot por abertura: não há `rt_request_reboot` no PS5.

## Objetivos

1. A rede do jogo funciona no PS5: sockets, DNS, TLS, HTTP, o armazenamento dos tokens.
2. Uma aba **Online** no menu do PS5 com as mesmas escolhas e textos do PC (pt-BR e en-US).
3. Os três serviços funcionam como no PC: OpenCourse World, Nextendo Network (com Network Play) e o próprio servidor.
4. O pacote de fases offline e a página "Serviço online" do primeiro início.

## Não-objetivos

- `local-nex` (servidor NEX de teste) e o arquivo da TGRCode (escondido no PC): ficam pelo `smm2mods.ini`, sem linha
  no menu, como no PC hoje.
- Atualizações do app e arquivos do jogo (`launcher_settings_rows`): coisas do PC.
- PSN: nada aqui fala com a rede da Sony.

## Anti-objetivos

- Um token aparecer na tela sem o jogador pedir, ou ir para um log.
- O jogo travar ou fechar quando a rede cai ou o servidor não responde: offline continua jogável.
- Uma escolha que parece salva mas não vale (a linha diz o que está escolhido, e o selo "Reinicia" quando só vale na
  próxima abertura).

## Abordagens consideradas

1. **Ligar o que o PC já tem e trocar só o que é de plataforma** (escolhida): a mesma `netcfg.c`, os mesmos mods, as
   mesmas regras (`online_rules.c`, `hybrid.c`, `supply_rules.c`); o PS5 contribui o teclado, o navegador e o desenho
   da aba no menu dele. Comportamento igual ao PC por construção; testes do PC continuam valendo.
2. Uma aba nova escrita para o PS5 com lógica própria: duplica regras sutis (o que "Keep what I have" grava, quando a
   Nextendo assume) e diverge com o tempo.
3. Configurar só por `smm2mods.ini` editado no PC e copiado por FTP: funciona, mas não é "como no PC".

## Design por fase

### Fase 1: a base de rede

- O título liga `services/bsd.o`, `bsd_host.o`, `ssl.o`, `names.o`, `ldn.o`, `runtime/net/*.o` (menos
  `embed_server.o` e o backend da Apple) e todo o Mbed TLS. Os stubs de rede do template saem.
- Os arquivos ficam na raiz de dados do título (o diretório de trabalho: `/data/homebrew/PPSA99015`):
  `net/nextendo.txt` (o armazenamento seguro, arquivo modo 0600 como no Linux), `smm2mods.ini`, `ocw-config.json`.
- Certificados: os que o runtime carrega (`net/roots.c`); o PS5 não tem pacote do sistema.
- Verificação: build cruzado sem avisos novos; os testes de host de rede existentes; um registro no log ao iniciar
  com o backend em uso.

### Fase 2: a camada de mods online, a aba Online e "Meu próprio servidor"

- O título liga a camada de mods completa (`hooks.c`, `settings.c`, `backend.c`, `server.c`, `endless.c`,
  `bridge.c`, `world.c`, `course*.c`, `supply*.c`, `online*.c`, `hybrid.c`, `relax.c`, `quick_retry.c` ...), menos o
  que é só do PC (`pc_editor.c`, `setup_card.c`, o servidor embutido). `ps5_mods.c` deixa de definir o que os mods
  reais definem e fica com o que é do PS5 (os binds do menu, o caminho do `smm2mods.ini`).
- **Teclado:** `menu_keyboard_run` passa a abrir o teclado do sistema (`sceImeDialog`), para o jogo (nomes, busca de
  fase por ID) e para os campos de texto do menu. Um campo secreto abre em modo senha.
- **Aba Online** no menu do PS5 (`docs/Menu-04/data/menu.json`, página nova `online`, ícone existente), com as linhas
  do PC na mesma ordem:
  - **Serviço online**: escolha entre OpenCourse World (recomendado), Nextendo Network e Meu próprio servidor, com a
    frase de cada um (os textos de `os_page_label` / `os_page_line`, traduzidos) e o selo **Reinicia**.
  - Sob "Meu próprio servidor": **Endereço** e **Token** (secreto: "definido" / "não definido"; só mostra ao editar).
  - **Estado**: o que está em uso e o que vale na próxima abertura (a nota do PC: "Salvo. Vale quando o jogo abrir de
    novo.").
  - As escolhas gravam pelo mesmo caminho do PC (`game_online_setup_choose`, `game_online_setup_rows_changed`).
- Novos tipos de campo no gerador do menu: `text` (abre o teclado; `secret`) e o tipo de escolha com estado.
- **Reinício:** sem reiniciar dentro do título; o selo "Reinicia" e a nota dizem que vale na próxima abertura.

### Fase 3: OpenCourse World

- Sob "OpenCourse World": **Domínio** (até 29 caracteres), **Endereço** (opcional) e **Token** (22, secreto), os
  campos de `ocw.c` (`ocw-config.json`), e o hook do cabeçalho do WebSocket (`smm2_ocw_header`) de verdade.

### Fase 4: Nextendo Network e o Network Play

- **Conta Nextendo**: "Entrar" abre o navegador do console (`sceSystemServiceLaunchWebBrowser`) na página de login;
  o retorno em `127.0.0.1:<porta>` chega ao ouvinte do próprio título (`nextendo.c`). A linha mostra "Aguardando o
  navegador...", o nome do usuário ou "Falha no login" (com a mensagem na ajuda). **Sair** esquece o login.
- Network Play: os sockets reais do jogo (UDP do PIA), como no PC com `backend=nextendo`.
- Risco a validar no console: se o navegador do PS5 abre por um título homebrew e se o retorno ao loopback funciona.
  Plano B registrado: entrar no PC e copiar `net/nextendo.txt` por FTP.

### Fase 5: fases offline e a página do primeiro início

- **Fases offline** (`course_pack.c`): Usar (Quando precisar / Nunca), Apagar o pacote (pressionar duas vezes), Sobre
  estas fases (CC BY-NC-SA 4.0), com o progresso do download.
- **Página "Serviço online" no primeiro início**: aparece uma vez, como no PC, com as três escolhas, "Manter o que
  tenho", "Depois" e "Não perguntar de novo" (`game_online_setup_later`).
- O aviso "Você está offline..." vira uma notificação do menu do PS5.

## Restrições

- Os NSPs, as chaves e os arquivos extraídos do jogo nunca vão para o Git, CI ou release.
- Fonte do menu só Latin-1.
- O menu do PS5 tem binds numerados (`settings.h`); os novos vêm depois dos atuais.
- Cada EBOOT novo é enviado ao console com o jogo fechado (PID 0); o teste de jogo é do dono, ao fim da fase 5.

## Deixado ao construtor

Nomes de binds e de chaves de texto, o layout exato das linhas, o desenho do teclado de texto no `ps5_menu.mm`, e a
divisão de cada fase em tarefas.

## Decisões minhas (para o dono conferir)

- Sem reinício dentro do título: o selo "Reinicia" e a nota no lugar de "Restart the game now".
- `local-nex` e TGRCode sem linha no menu (como o PC faz hoje com a TGRCode).
- O teclado do sistema também atende o teclado do próprio jogo (busca por ID, nomes), que hoje cancela.
