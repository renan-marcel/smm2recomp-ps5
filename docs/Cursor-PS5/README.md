# Cursor para o menu PS5

Abra **Prompt-03-Cursor-DualSense.md** para implementar a entrada. O pacote traz os sprites e o desenho do ponteiro, incluindo o cálculo do ponto de clique. A leitura do controle e a lógica de interação são tarefas descritas no prompt.

## Integração

1. No projeto que já usa os pacotes das etapas 01 e 02, atualize a textura e o cabeçalho de regiões em conjunto. Os 36 sprites anteriores mantêm IDs e UV. O novo total é 42. Não substitua arquivos locais personalizados sem comparar.
2. Escolha uma das representações de `atlas/menu`. Use `.rgba8` para staging direto, `.ktx2` com o carregador de KTX2 ou `.png` após decodificação RGBA. O atlas tem 4 MiB em pixels, 4096 bytes por linha, formato `VK_FORMAT_R8G8B8A8_UNORM`, alpha reto e origem no canto superior esquerdo. Use nível zero, filtro linear e clamp-to-edge.
3. Inclua `include/CursorSprites.hpp` com `MenuDraw.hpp` e `MenuAtlas.hpp`. A implementação usa C++17 e o ImGui do projeto. Passe o mesmo identificador de textura usado nas abas. O helper opcional `MenuUpload.hpp` faz parte do pacote anterior e não deve causar um segundo upload.
4. `sprites/` contém PNGs individuais transparentes. `atlas/menu.json` fornece pixels, UV e o campo `hotspot` em pixels locais dos quatro cursores. A prévia PNG mostra os seis novos sprites com uma linha de escolha ilustrativa.

## Ferramentas

Use Node.js 18 ou superior na pasta do pacote. Nenhuma instalação npm ou ImageMagick é necessária. Para verificar os arquivos entregues, execute apenas o primeiro comando.

```sh
node tools/verify.mjs
```

Se editar os PNGs, mantenha os nomes, dimensões e formato RGBA8 sem entrelaçamento. Ajuste os pontos de clique no JSON caso desloque o desenho. Recrie os arquivos derivados e verifique o resultado.

```sh
node tools/repack.mjs
node tools/verify.mjs
```

O reempacotamento gera PNG, RGBA8, KTX2 e dois cabeçalhos usando as posições do JSON. O comando `node tools/build.mjs` sozinho usa os pixels RGBA8 já empacotados e o JSON para atualizar somente KTX2 e os cabeçalhos. Preserve a ordem das entradas no JSON.

O teste de dimensões e IDs não precisa de ImGui.

```sh
g++ -std=c++17 -Iinclude tests/atlas.cpp -o atlas-test
./atlas-test
```
