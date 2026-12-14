# Menu de configurações do PS5 · 36 sprites

Use **uma** das três versões da mesma textura. Para um port C++ que já faz upload de texturas no Vulkan, a opção mais simples é `atlas/menu.rgba8`. O arquivo contém exatamente 4.194.304 bytes de pixels, sem cabeçalho, compressão ou dependências de decodificação.

| Arquivo | Uso |
| --- | --- |
| `atlas/menu.rgba8` | Copiar os bytes para o buffer de staging |
| `atlas/menu.ktx2` | Ler pelo carregador KTX2 da engine. Usar os pixels do nível zero, excluindo o cabeçalho e os metadados |
| `atlas/menu.png` | Inspecionar ou decodificar em quatro canais RGBA antes do upload |
| `atlas/menu.json` | Retângulos, UV normalizadas e margens de nove partes em pixels de origem |
| `sprites/*.png` | 36 peças individuais para inspeção e edição |
| `include/MenuAtlas.hpp` | IDs e regiões em C++17, sem leitura de JSON no console |
| `include/MenuDraw.hpp` | Desenho de sprites, escala em nove partes e cartão com ícone |
| `include/MenuUpload.hpp` | Descrição de VkImage e gravação dos comandos de upload inicial na fila gráfica |

## Parâmetros

- 1024 × 1024, 2D, uma camada, um nível de mipmap, 4096 bytes por linha. Os 4 MiB correspondem aos texels. A alocação efetiva depende da GPU.
- `VK_FORMAT_R8G8B8A8_UNORM`, alpha reto, origem superior esquerda, U para a direita, V para baixo. Sem inversão Y. O atlas mantém os valores numéricos da paleta do mockup. Confira a conversão de cor do seu passe se a saída for sRGB ou HDR.
- Filtro linear, clamp-to-edge, minLod e maxLod em zero. Cada sprite tem 4 px de borda extrudada fora das UV para evitar mistura com a peça vizinha. A aparência das margens no PNG inteiro é intencional. Não gere mipmaps automáticos sobre o atlas.
- As chaves de nove partes contêm esquerda, topo, direita e base. Os cantos estão em resolução dupla para um layout lógico de 1920 × 1080. Os ícones quadrados têm 160 × 160 e podem ser desenhados a 72 × 72 na saída de referência.

## Integração com Dear ImGui e Vulkan

1. Carregue os pixels uma única vez na inicialização da UI. Verifique se o tamanho corresponde a `menu_ps5::ByteSize`. Crie a imagem a partir de `menu_ps5::imageInfo()`, aloque e vincule memória com o allocator do projeto.
2. Copie os bytes para um buffer com `VK_BUFFER_USAGE_TRANSFER_SRC_BIT`. Se a memória não for coerente, faça flush do intervalo respeitando o alinhamento do dispositivo. Se houver subalocação, informe o deslocamento alinhado em bytes.
3. Com o command buffer da fila gráfica em gravação e fora do passe de renderização, chame `menu_ps5::recordUpload(cmd, staging, image)` apenas para a imagem nova. O helper registra as transições e a cópia. A engine submete os comandos e mantém o staging até a conclusão. Não use esse caminho sobre uma imagem já em uso.
4. Crie a image view 2D RGBA8 e registre-a uma vez no backend do projeto, com layout `VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL`. Verifique a assinatura local de `ImGui_ImplVulkan_AddTexture` ou use o registro de texturas da engine. O identificador passado a `draw` deve ser aceito por `ImDrawList::AddImage`. Não passe um VkImage bruto. O backend pode gerenciar o sampler.
5. Desenhe no passe da UI após a escala de saída. Ao encerrar, aguarde os frames que ainda usam a textura, remova o registro e libere os recursos que pertencem à aplicação.

### Exemplo de desenho

O exemplo considera um painel já desenhado. Recebe o identificador retornado pela integração da engine, a escala de saída e a origem da área lógica de 1920 × 1080. Os rótulos e valores continuam sob controle do sistema de localização.

```cpp
#include "MenuDraw.hpp"

template<class Texture>
void drawGraphicsIcons(ImDrawList& dl, Texture atlas, ImVec2 origin, float scale) {
    using namespace menu_ps5;
    auto at = [=](float x, float y) {
        return ImVec2(origin.x + x*scale, origin.y + y*scale);
    };
    graphicsCard(dl, atlas, Id::Display, at(232,449), scale);
    graphicsCard(dl, atlas, Id::Upscale, at(991,449), scale);
    graphicsCard(dl, atlas, Id::Frames,  at(232,673), scale);
    graphicsCard(dl, atlas, Id::Hdr,     at(991,673), scale);
    draw(dl, atlas, Id::L1, at(216,249), ImVec2(88*scale,56*scale));
    draw(dl, atlas, Id::R1, at(1616,249), ImVec2(88*scale,56*scale));
}
```

Use `nine` para Panel, Header, Tab, TabOn, Card, IconTile e Badge. Desenhe Caret centralizado abaixo de TabOn. Para o padrão do cabeçalho, repita Checker em blocos dentro da área recortada, sem repetir a textura inteira. Em caso de necessidade de localização dos botões, use KeyBlank com o rótulo da aplicação.

## Verificação e manutenção

- `node tools/verify.mjs` compara as três representações e os recortes, inclusive as bordas. Exige Node.js 18+ e o comando ImageMagick `convert` no PATH.
- `node tools/build.mjs` reexporta o KTX2 e o cabeçalho de regiões a partir de `menu.rgba8` e `menu.json`. Alterar um PNG individual exige reempacotar os pixels e as bordas antes dessa etapa.
- Os arquivos de textura foram conferidos byte a byte. O helper de desenho foi exercitado com uma interface simulada de ImDrawList em C++17. O helper Vulkan não foi compilado com o SDK do port. A integração do descriptor, a reprodução das cores e o resultado no console aguardam validação no projeto real.
- [Especificação KTX2](https://github.khronos.org/KTX-Specification/ktxspec.v2.html) · [VkBufferImageCopy](https://docs.vulkan.org/refpages/latest/refpages/source/VkBufferImageCopy.html)
