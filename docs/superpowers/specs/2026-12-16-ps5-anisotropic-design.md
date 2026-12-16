# Filtragem anisotrópica no PS5 (Vulkan): design curto

**Intenção:** ligar o combo que já existe (Gráficos > Detalhes > "Filtragem anisotrópica": Desligado, 2×, 4×, 8×, 16×) ao renderer Vulkan, para que texturas vistas de lado (fundos, estilo 3D World) fiquem nítidas, sem mudar o visual do jogo.

**Objetivos**
- O combo vira a configuração `anisotropy` (bind 30), salva em `smm2.ini` como `anisotropy = off|2|4|8|16`.
- Vale no próximo início: os samplers ficam guardados depois de criados (`d->backend`), e recriá-los com a GPU ainda usando os antigos não é seguro.

**Não-objetivos**
- Trocar com o jogo rodando.
- O renderer Metal.
- Opção no menu do PC (o Vulkan do PC também lê o `.ini`, sem card).

**Anti-objetivos**
- Mudar pixel art (filtro "nearest").
- Mudar texturas sem mipmap.
- Mudar a comparação das sombras.
- Diminuir o que o jogo já pede.

**Regra** (`vk_aniso_level`, pura, em `runtime/nvn/vulkan/aniso.h`)
- Sem o recurso `samplerAnisotropy` no dispositivo: nenhuma filtragem. Hoje o código liga mesmo assim, o que é inválido no Vulkan.
- Nível = o do jogo.
- Se a opção não for "Desligado", o sampler usar filtro linear de redução com mipmap (NVN min filter 3 ou 5) e não for de comparação, o nível passa a ser o maior entre o do jogo e o da opção.
- O nível fica limitado a `maxSamplerAnisotropy` e a 16. Abaixo de 2, a filtragem fica desligada.

**Abordagens**
1. Regra no momento de criar o sampler (`vk_sampler`), aplicada no próximo início. **Escolhida:** simples e segura.
2. Geração por versão: recriar os samplers quando a opção muda (ao vivo). Descartada: os conjuntos de descritores guardados ainda apontam para os antigos, e seria preciso vazar ou adiar a destruição.
3. Forçar no shader (LOD/gradientes). Descartada: custo e complexidade sem ganho.

**Padrão:** "Desligado", como o combo já define. Comportamento idêntico ao de hoje até o jogador escolher um nível.

**Log:** `[vk] anisotropic filtering: Nx forced on mipmapped linear samplers (device max M)` uma vez, e a contagem de samplers que receberam a filtragem a cada potência de 2.

**Validação:**
- Host: regra (`test_vk_aniso`), bind/ini (`test_settings_bind`), gerador do menu.
- Build cruzado do título.
- Envio ao console.
- Captura antes e depois pelo dono.
