# SMM2 para PS5 · Builder de demonstração

Esta entrega cobre o **menu do aplicativo de Windows**. A versão Rust permite selecionar entradas reais e fazer verificações estruturais locais. O preparo é simulado. Não há extração de jogo, teste de chaves em disco, compilação de jogo, assinatura ou publicação de SMMP20001. Nenhum resultado simulado deve ser usado como pacote de PS5.

## Ver a interface agora

Abra `Previa-Builder-PS5.html` em um navegador. O HTML funciona offline e usa apenas dados fictícios. Experimente os cenários no canto superior direito. “Adicionar arquivos” abre uma lista de exemplos. O cenário de falha permite experimentar a tela de erro e uma nova tentativa. O HTML não acessa seu sistema de arquivos.

## Aplicativo Rust no Windows

Use a pasta como projeto Cargo independente ou coloque-a em `recomp/ps5/windows/app/`. Compile em um ambiente com Rust estável recente para Windows MSVC, compilador C++ e Windows SDK. A primeira compilação pode exigir download das dependências pelo Cargo. A interface compilada opera localmente.

No PowerShell, na pasta que contém Cargo.toml, execute os comandos abaixo para testar e gerar a versão de demonstração.

```powershell
cargo test
cargo build --release
.\target\release\smm2-ps5-builder.exe
```

Também pode executar `.\Validar-Windows.ps1 -Executar`. O script pressupõe a localização padrão de saída do Cargo. Se estiver em um workspace com outro diretório de saída, use `cargo run --release`. Após a compilação, a interface abre por duplo clique. A janela não exige linha de comando, WSL2 ou Docker durante o uso.

### O que fica onde

| Arquivo | Função |
| --- | --- |
| `src/main.rs` | Aplicativo eframe, seleção nativa, bloqueio de campos, carregamento, simulação de progresso, cancelamento e resultado |
| `src/check.rs` | Checagens locais e testes com dados sintéticos temporários |
| `assets/` | Ícone do menu anterior e fonte Nunito com licença OFL |
| `preview/Builder.html` | Fonte do protótipo web. Execute `node preview/build.cjs` para incorporar os recursos e atualizar a prévia |
| `preview/check.cjs` | Testes com DOM simulado. Execute `node preview/check.cjs` na raiz do projeto |
| `Prompt-Builder-PS5.md` | Especificação de implementação e integração posterior com o projeto Windows |

## Fluxo

1. Na inicialização, procure perto do executável ou do diretório de trabalho uma raiz com `builder/` ou `Rom/`. A detecção inicial procura `Rom`, `Keys/prod.keys`, `Firmeware` ou `Firmware` e `dist`, quando já existirem. A seleção manual fica disponível. Arrastar e soltar é exclusivo da lista do SMM2.
2. Em Arquivos, adicione origens NSP, XCI ou pasta extraída. Indique prod.keys e a pasta da firmware. Se optar por SMM1, escolha a pasta com meta e content ou um WUX e o arquivo keys.txt. Remover e Limpar só desfazem a seleção.
3. Em Opções do jogo, os dois primeiros controles começam ligados. As três opções extras exigem uma origem Wii U sem erro estrutural. Na versão de demonstração isso não comprova a compatibilidade do jogo ou das chaves.
4. Em Destino, escolha uma pasta existente que receberia SMMP20001. O ensaio do preparo do zero pede confirmação e não apaga nada. Selecione a falha de teste para experimentar a recuperação.
5. Use Verificar se alterar os arquivos fora da interface. O rodapé aponta a primeira pendência e permite voltar ao campo. Erros e checagens em andamento bloqueiam a simulação. Avisos não bloqueiam.
6. Ao simular, a interface mostra as etapas ilustrativas e permite consultar detalhes ou cancelar. O conteúdo de origem permanece intacto.

## Limites da verificação

O classificador do jogo usa nomes e estrutura de diretórios. Nomes ambíguos são avisos. Ele não valida a identidade, a versão ou hashes binários. A verificação de prod.keys procura somente os nomes previstos. Não testa valores nem exporta o conteúdo. O arquivo de chaves do Wii U é verificado quanto a presença, leitura e tamanho. Os relatórios têm mensagens fixas.

O contador de firmware soma arquivos .nca legíveis e não vazios. A varredura recursiva ignora links e para em 100 mil entradas. A checagem de destino consulta espaço livre e atributos da pasta sem escrita de teste. Não garante permissões efetivas ou espaço suficiente para o pico de um build. Não há estimativa real do tempo de preparo ou de espaço mínimo.

Esta versão mantém escolhas só durante a sessão. A integração com build.py, retomada de trabalho real, trava entre processos, persistência de preferências e entrega ao console ficam para o projeto que contém o builder, o template e o runtime. Não coloque material do jogo nem arquivos de chaves no repositório.

Os testes do protótipo web verificam transições de estado em Node.js. O código nativo necessita de compilação e validação no Windows. A prévia HTML e a interface nativa compartilham os fluxos e a identidade visual, com controles específicos de cada plataforma.
