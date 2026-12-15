# Menu do PS5: opções reais do Windows, etapa 1 (Áudio, FPS e memória, Jogo, Controles)

Data: 2026-12-15. Aprovado pelo dono na conversa. Roadmap: fase 5B (`docs/superpowers/plans/2026-12-08-ps5-port.md`).

## Intenção

Permitir jogar no PS5 ajustando pelo controle as mesmas configurações do menu do Windows, sem mudar o visual do menu
do PS5 (cartões, L1/R1, cursor do DualSense, popups). Esta etapa liga as opções de áudio, FPS e memória, jogo e
controles. As abas Mods e Online vêm depois, e Vídeo por último, porque depende de validar o renderer.

## Abordagens consideradas

- **Visual do PS5 com opções reais (escolhida).** Os cartões da prévia passam a ler e gravar o `Settings` do runtime
  (`runtime/settings.c`, `smm2.ini`), o mesmo do Windows. Pouco código novo no executável, que tem cerca de 360 KB de
  folga antes do CE-105773-3 (5A.4).
- **Portar o `menu.mm` do Windows.** Seria paridade imediata, mas com visual de PC e uns 500 KB a mais. Descartada.

Opções da prévia sem equivalente no Windows: **continuam simuladas**, marcadas "Prévia" (escolha do dono).

## O que muda para o jogador

| Aba | Cartão | Configuração | Detalhe |
|---|---|---|---|
| Áudio | Volume | `volume` | slider de 0 a 200%, passo 5, padrão 100% (como no Windows) |
| Áudio | Reverb (novo) | `reverb` | toggle |
| Áudio | Áudio dos vídeos (novo) | `movie_audio` | toggle |
| Áudio | Silenciar em segundo plano (novo) | `mute_in_background` | toggle |
| Jogo | Idioma do jogo | `language` | Auto mais as línguas do jogo (`g_language_codes`); selo "Reinicia" |
| Jogo | Pular intro (novo) | `skip_intro` | toggle; vale na próxima abertura |
| Jogo | Gráfico de memória | `show_memory` | o HUD mostra o valor real (`plat_memory_used`) |
| Depuração | Contador de FPS | `show_fps` | o HUD mostra o FPS real do presenter |
| Controles | Ícones dos botões (novo) | `prompts` | Auto, Nintendo, Xbox, PlayStation |
| Controles | A/B trocados nos menus (novo) | `menu_ab_swap` | toggle |

- Ao abrir o menu, os cartões reais mostram o valor atual do `g_settings`.
- Confirmar aplica na hora e chama `settings_save()`. Cancelar não toca em nada.
- O arquivo fica em `/app0/smm2.ini`, na raiz de dados do PS5. `/app0` aceita escrita no título homebrew (log, saves
  e cache já estão lá), e o `settings_load()` já roda ao iniciar.
- Os demais cartões (alto-falantes, microfone, HDR, limite de FPS, CRT, geração de quadros, Amiibo etc.) continuam
  simulados, com o selo "Prévia". Eles nunca leem nem gravam o `g_settings`.
- O rodapé deixa de dizer "Valores simulados", porque o menu agora mistura os dois tipos. A indicação passa a ser o
  selo de cada cartão.

## Como

- **Dados:** `docs/Menu-04/data/menu.json` ganha a chave opcional `"bind"` por campo, com o nome da configuração.
  Também ganha os campos novos e as strings pt-BR e en-US deles.
- **Gerador:** `tools/gen_ps5_menu_data.py` emite `Bind` (`B_none`, `B_volume`...) em `Field` e rejeita um bind
  desconhecido.
- **Ligação:** um arquivo novo (`runtime/ui/ps5menu/SettingsBind.hpp`, com a parte que toca `g_settings` em
  `ps5_menu.mm`) faz `read(Bind) -> valor do modelo` e `write(Bind, valor)`. O modelo (`MenuModel.hpp`) não conhece o
  `g_settings`: recebe uma interface `Store` com `load(f)` e `save(f, v)`, e o teste usa uma implementação de memória.
- **Valores:** um toggle vira 0 ou 1, uma escolha vira o índice da opção (as opções do JSON seguem a ordem dos enums),
  e o volume vira um slider em porcentagem (`volume * 100`).
- **HUD:** com `show_fps` ou `show_memory` ligados, desenha os valores reais. No PC (teste de host) entram valores
  injetados.

## Restrições

- O executável do PS5 não pode crescer além da folga. O tamanho final precisa ser medido (fim da imagem abaixo de
  `0xEC00000`).
- Nada de mudar a renderização nem o áudio fora do que a própria configuração já faz no Windows.
- Os testes de host não podem gravar no `smm2.ini` do jogador (`LARECOMP_SETTINGS` ou `Store` de teste).

## Fora desta etapa

Abas Mods e Online, aba Vídeo (resolução, FSR, SMAA, geração de quadros, frame pacing) e o mapeamento de botões.

## Fica com quem implementa

Nomes das strings novas, o desenho do selo "Prévia" e "Reinicia" (seguindo o selo atual do cartão), a ordem dos
cartões novos dentro de cada aba, e se o idioma do jogo mostra o nome nativo da língua.
