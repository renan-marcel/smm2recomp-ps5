# Ficha de inventário para migração Switch→PS5

Preencha esta ficha antes de estimar o port e atualize-a durante a implementação. Use caminhos relativos ao projeto e referências de versão; não inclua dados privados do jogo.

## Identificação e estratégia

- Projeto / versão do jogo: SMM2 Recomp; alvo de jogo SMM2 v3.0.3 (versão do aplicativo a fixar).
- Data e responsável pelo inventário: 2026-12-08; inventário inicial assistido por Codex, responsável técnico a confirmar.
- Estratégia: [ ] portar código-fonte [x] recompilação estática/HLE [ ] outra: a recompilação AArch64→C e o runtime Switch/HLE já existem neste repositório.
- Estado de direitos e autorização para desenvolvimento: o proprietário definiu o projeto como homebrew; dados do jogo devem ser gerados localmente a partir dos arquivos do usuário.
- Hardware e ambiente de teste disponíveis: ambiente de build WSL Debian; fork PS5_PayloadSDK instalado localmente na revisão `27d76d74f3c83b65092b4d2ed3b2374a95af5c3b`. O proprietário forneceu o catálogo de stack homebrew e os pins; disponibilidade do PS5/loader de teste a registrar.
- Critério de sucesso do port: build reproduzível do kit, boot homebrew, cena representativa, controles e serviços essenciais validados, com kit redistribuível separado do jogo recompilado localmente.

## Dependências fixadas

| Componente | Obrigatório/opcional | Origem | Tag/commit/hash | Licença | Consumidor | Estado/observações |
|---|---|---|---|---|---|---|
| SDK e toolchain | obrigatório | `renan-marcel/PS5_PayloadSDK` | `27d76d74f3c83b65092b4d2ed3b2374a95af5c3b` | GPLv3+ / notices por componente | build PS5 | Instalado localmente via `recomp/ps5/builder/setup_sdk.sh`; conferidos `prospero-lld`, `ps5platform/kernel.h`, `libps5platform.a` e `ps5_fp_ieee`. |
| Runtime/CRT e linker | obrigatório | `renan-marcel/PS5_Vulkan` | `05d9c173979cfb5711dca0ce236da4b6476fed9b` | GPL-3.0-or-later (verificar notices) | inicialização e ligação | Submodule adicionado em `recomp/ps5/deps/PS5_Vulkan`, pin confirmado. Setup local gerou `ps5-native-tool` e `runtime/libc.prx`; demo interna falha com o SDK auxiliar antigo e não substitui o teste com o SDK principal. |
| Driver gráfico | obrigatório | `renan-marcel/PS5_Mesa` via receita PS5_Vulkan | `0f86253f674c425052948eb3cb116c81e646a734` | Mesa / MIT e licenças contidas | renderer NVN | RADV release compilado em `recomp/work/ps5/radv-release/lib/libvulkan_radeon.ps5.a` (261 MiB), SHA-256 `017cb670496073c62e46aa150f80ecc1b9a10a02d43c10a7b27159ed75189489`; provenance usa o SDK `27d76d74`. |
| Tradutor de shaders | obrigatório | runtime atual + Vulkan headers/SPIR-V | Vulkan-Headers `v1.4.345`, SPIRV-Headers `vulkan-sdk-1.4.341.0` | checar notices | renderer NVN | Tradutor Maxwell/NVN existente; compatibilidade SMM2 a validar. VMA `v3.3.0` opcional/conforme necessidade. |
| Camada de compatibilidade | obrigatório | runtime existente | revisão do repositório | licença do projeto/dependências | serviços Switch | Kernel, IPC, serviços e HLE existem; cobertura e diferenças do alvo não auditadas. |
| Áudio/codecs | a determinar | runtime/dependências atuais | a inventariar | a inventariar | áudio e mídia | APIs e codecs disponíveis no alvo desconhecidos. |
| Dados e empacotador | obrigatório | builder local do title | `SMM2_EXEFS_DIR` | dados permanecem privados e locais | loader/runtime | `main` e `sdk` são empacotados em `extracted/exefs` e a sonda confere acesso via `/app0`; RomFS ainda não é consumido pelo title. |
| Upscaler/geração de quadros | opcional, fora da prova inicial | PS5_MihawkGen | `c57232a9f16bcb6df5fe07c9bb631518f2b1cc0e` | GPL-3.0-or-later | renderer | Excluir do kit mínimo até o jogo renderizar e pacing/memória estarem medidos. |
| Ferramentas de build e teste | obrigatório | `recomp/Makefile`, CI e toolchain alvo a confirmar | revisão do repositório | licenças a inventariar | build e validação | O Makefile tem alvos Apple, Windows, Linux e Android; nenhum alvo PS5. |

## Serviços e APIs usados pelo jogo

| Área | Chamadas/formato usado | Implementação disponível? | Diferenças ou lacunas | Teste mínimo |
|---|---|---|---|---|
| Arquivos e diretórios | arquivos host, RomFS em diretório e acesso a dados pelo runtime | parcial no runtime atual | camada de host do PS5 ausente; localização e permissões de dados desconhecidas | abrir/listar/ler arquivo, caminho inválido e falta de espaço |
| Memória e mapeamento | reserva do espaço guest, commit/reset/proteção e mapeamento de arquivos | implementado para host atual | precisa de reserva fixa, granularidade, proteção e limites compatíveis com o SDK alvo | reservar, mapear, proteger, reboot guest e falha de alocação |
| Threads e sincronização | kernel guest e threads host | implementado para host atual | prioridades/afinidade/sincronização do alvo desconhecidas | criar, esperar, sincronizar, terminar e reiniciar thread |
| Gráficos e shaders | NVN HLE; backend Metal/Vulkan; tradutor Maxwell | implementado para plataformas atuais | PS5_Vulkan/RADV + `VK_KHR_display`; mapear guest GPU-visible e validar NVN SMM2 (catálogo de referência é NVN2/Ampere) | apresentar frame, validar famílias de shader e comparar cena |
| Controles e usuários | serviço Switch/HID e entrada host via SDL | implementado para plataformas atuais | mapear SDL gamepad a scePad; preservar botão PS e validar jogador/conexões | botões, eixos, conexão e desconexão |
| Áudio e microfone | serviços Switch e backend de áudio host | implementado para plataformas atuais | saída via sceAudioOut; mic via `ps5platform` opcional | iniciar áudio, tocar amostra e encerrar corretamente |
| Relógio e temporizadores | serviços Switch e relógio da camada host | implementado para plataformas atuais | fonte monotônica e temporizadores do alvo precisam ser mapeados | monotonicidade, espera e pacing sob carga |
| Idioma e configuração regional | HLE do serviço Switch | parcial no runtime atual | origem da configuração regional do alvo desconhecida | ler idioma/região e validar fallback |
| Saves e estado persistente | arquivos/configuração do runtime | parcial no runtime atual | diretórios persistentes, quotas e política de save do alvo desconhecidos | gravar, reiniciar, ler e recuperar gravação incompleta |
| Rede ou serviços externos | runtime Rust `core/` e serviços do jogo | disponível em hosts atuais | target Rust, rede e termos de serviço no ambiente alvo por validar; fora da prova inicial | build/link do componente mínimo e teste local isolado |
| Vídeo e codecs | dependências opcionais conforme plataforma | por inventariar | codecs e APIs de mídia do alvo desconhecidos | abrir e decodificar amostra autorizada, se necessário ao jogo |

## Recursos e limites

- Resoluções e modos de saída necessários:
- Formatos de textura e shader relevantes:
- Extensões Vulkan obrigatórias: `VK_KHR_display` para apresentação e `VK_EXT_external_memory_host` para importar páginas guest no RADV aparecem no catálogo de referência (`host/ps5/hos_sdl_ps5.c`, `host/ps5/win32_ps5.c`); confirmar requisitos reais do backend SMM2 antes de fixar.
- Orçamento de memória estimado para jogo / driver / caches:
- Maiores arquivos e padrão de leitura:
- Espaço e tempo de build no PC:
- Tempo de transferência/instalação aceitável:
- Cache de shaders: local, versão e invalidação:
- Dados: [ ] pasta [ ] pacotes; motivo:
- Pré-carregamento: cenas candidatas, limite e condição de pausa:
- Recursos opcionais de imagem: dependências e caminho de fallback:

## Plano de validação

| Cenário | Métrica/resultado esperado | Como reproduzir | Executado no console? | Resultado/log |
|---|---|---|---|---|
| Inicialização e encerramento | | | | |
| Cena com maior carga de CPU | | | | |
| Cena com maior carga gráfica | | | | |
| Streaming de dados e troca de cena | | | | |
| Entrada, desconexão e reconexão | | | | |
| Áudio, voz e vídeo | | | | |
| Memória e cache frio/quente | | | | |
| Preferências e reinício | | | | |
| Suspensão/retorno ao sistema | | | | |
| Pacote incompleto ou incompatível | | | | |

## Decisões e riscos em aberto

| ID | Decisão/risco | Impacto | Opções avaliadas | Próxima ação | Responsável/estado |
|---|---|---|---|---|---|
| PS5-01 | Smoke `PPSA99014` corrigido; o relatório atual confirma 155 aprovações e 0 falhas | Driver, modo de vídeo e apresentação passaram; o app fecha normalmente ao concluir | `recomp/.local/ps5-current-radv-smoke.txt`, baixado do FTP | Manter resultado como baseline do driver | Concluído |
| PS5-02 | O builder PS5_Vulkan mantém um pin auxiliar próprio para suas ferramentas | Misturar esse SDK auxiliar com o SDK principal do title pode causar diferenças de símbolos | Separar SDK da compilação RADV do SDK `27d76d74` usado ao compilar o title | Registrar provenance por artefato; manter o build de title atual verificado com o SDK principal | Monitorar |
| PS5-03 | Build/CRT do workspace Rust ainda sem target PS5 identificado | Pode impedir o servidor embutido | Excluir embed server do smoke/primeiro boot; avaliar runtime C independente e serviço depois | Auditar dependências após smoke do runtime C | Aberto |
| PS5-04 | Renderer do catálogo é NVN2/Ampere; SMM2 usa NVN/Maxwell nesta base | Shader frontend e semântica podem não ser diretamente portáveis | Reusar Maxwell/NVN atual e RADV, adaptando só interfaces incompatíveis | Conferir parser/formato e realizar prova com shader SMM2 | Aberto |
| PS5-05 | PS5-Debug `744` conectado e FTP `2121` acessível; `ps5vkctl` `9111` indisponível | Klog iniciado após o encerramento do smoke e sem eventos em buffer | Relatório do title recuperado por FTP; Debug confirmou que não havia app em primeiro plano | Usar FTP para transferir builds e capturar klog durante o próximo teste | Monitorar |

## Marcos

- [ ] Prova de viabilidade: inicialização, log, controle, frame e cena representativa.
- [ ] Toolchain fixada e build mínimo reproduzível.
- [ ] Serviços essenciais e caminho de arquivos funcionando.
- [ ] Cena de referência renderizada e comparada.
- [ ] Controles e configurações persistentes utilizáveis.
- [ ] Dados empacotados ou instalados e verificados.
- [ ] Testes de memória, carregamento e pacing concluídos.
- [ ] Licenças, proveniência, limitações e instruções de build documentadas.
