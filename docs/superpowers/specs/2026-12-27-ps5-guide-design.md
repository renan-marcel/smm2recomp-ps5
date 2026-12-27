# Guia próprio no PS5: design curto

**Intenção:** o Play Guide do jogo (applet `0x17`) abre um guia nosso, desenhado pelo menu do PS5. As páginas da Nintendo, vistas como imagens ou no navegador, não agradaram ao dono; um guia nosso também fala português e pode ir para o repositório.

**Objetivos**
- Abre no mesmo botão do Play Guide, por cima do jogo, com a cara e o tamanho do menu (touchpad + Options).
- Cinco seções: Criar, Course World, Controles, Mods, Ajuda. Lista de assuntos à esquerda, texto à direita.
- Português e inglês, pelo "Idioma do menu".
- L1/R1 trocam a seção; direcional ou analógico esquerdo escolhe o assunto; ✕ entra no texto; analógico direito rola sempre; ○ volta.
- ○ na lista pede um segundo toque (2 s) para sair: no jogo quem confirma é o ○, e apertá-lo por hábito fechava o guia.

**Não-objetivos:** imagens, busca, outros idiomas, ponteiro de toque, o guia fora do PS5.

**Anti-objetivos:** texto ou imagem da Nintendo; ensinar algo que não foi conferido no código, na documentação ou no próprio jogo; voltar a queda do applet.

**Abordagens**
1. Texto no código, desenhado com as peças do menu. **Escolhida:** nítido em qualquer resolução, sem arquivos a instalar.
2. Páginas prontas em imagem (o que existia). Descartada: pesada e parada no idioma e no tamanho em que foi gerada.
3. HTML nosso no navegador do PS5. Descartada: sai do jogo.

**Sai:** `tools/gen_ps5_guide.py`, o servidor HTTP, `vk_imgui_texture_slot`, a pasta `guide` do console.

**Validação:** regras do guia e quadros reais do ImGui no host (`test_ps5_guide`, `test_ps5_menu`), applet (`test_web_applet`), build do título, console.
