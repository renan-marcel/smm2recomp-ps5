# Menu PS5 · Etapa 04

Abra **Previa-Menu-PS5-04.html** em um navegador de desktop. O HTML contém todos os elementos para abrir offline. Os dados são sintéticos e voltam aos padrões ao recarregar a página. O prompt completo para implementar a versão C++/Dear ImGui/Vulkan está em **Prompt-04-Menu-PS5.md**.

## Como testar

- Q e E alternam abas. As setas percorrem os cartões. Enter abre ou confirma. Esc cancela o popup. Espaço alterna o menu. Use também o mouse e a roda de rolagem.
- Clique numa linha do popup para marcá-la, depois em Confirmar. O ✓ permanece no valor anterior até a confirmação. Nos sliders, use as setas para passos de 1 e Shift + seta para passos de 5.
- Em Gráficos, selecione Geração de quadros → Fixo. Escolha um multiplicador e troque para Completar até 60 FPS. Só o campo de multiplicador desaparece. Desligue a geração para esconder todas as opções dependentes.
- Em Áudio, ligue o microfone simulado e ajuste o ganho. Verifique os 12 quadrados e abaixe o ganho a zero. Nenhum acesso ao microfone do dispositivo é solicitado.
- Em **Jogo**, ligue **Gráfico de memória** e pressione **Espaço** para fechar o menu. O bloco aparece sobre o cenário, no canto superior esquerdo. Reabra o menu para ocultá-lo. Ative também **Depuração → Contador de FPS** para ver os dois blocos empilhados ao fechar. Os valores são simulados e as duas opções são independentes.
- Em Amiibo, selecione a série Órbita e a figura Lumi para ver a silhueta. Selecione Nico, use Simular busca, Tocar, escolha Pico em Expedição polar e confira que o leitor ainda contém Nico. Conclua a leitura e remova a figura. Para o automático, inicie outra busca, escolha uma figura e pressione Espaço duas vezes.
- Para abrir direto na aba Amiibo, acrescente `#amiibo` ao endereço do HTML e recarregue. Para testar o catálogo vazio use `#empty` e recarregue. Remova o sufixo para voltar ao padrão.

O teclado e o mouse representam a interação na prévia. A captura de um DualSense físico, o renderer e a integração com o host estão descritos no prompt. A interface não ativa serviços do console.

## Como editar

- `data/menu.json` define as sete abas e os descritores. `data/pt-BR.json` e `data/en-US.json` contêm os textos. Preserve as chaves e use apenas dados locais de confiança.
- `data/amiibo.json` identifica as figuras de exemplo. O PNG em `assets/figures.png` tem duas células. A entrada com arte nula usa silhueta.
- `src/base.html` contém o layout, o CSS e a fonte incorporada com licença. `src/preview.js` contém o controlador da prévia. O PNG de figuras é independente do atlas da etapa 03. Os ícones incluídos são os usados pela prévia de navegador.
- Para reconstruir depois de uma edição, execute os comandos abaixo a partir da pasta Menu-04. Use Node.js 18 ou superior. Não é necessário instalar pacotes via npm. Os testes verificam o modelo e os eventos em um DOM simulado e assumem os dados de exemplo fornecidos.

```bash
node tools/build.mjs
node tools/check.cjs
node tools/ui.cjs
```
