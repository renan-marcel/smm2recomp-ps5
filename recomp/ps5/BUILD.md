# Build do SMM2 para PS5

Há dois caminhos, com o mesmo resultado em `dist\SMMP20001\`:

- **Windows, sem Docker nem WSL2:** `Build-PS5.cmd`, com a pasta `builder`. É o mais simples.
- **WSL2 ou Linux:** `recomp\Build-PS5.ps1`, para quem já compila as dependências do PS5 no Linux.

## Windows, sem Docker nem WSL2

1. Deixe a pasta `builder` na raiz do checkout (ela não vai para o git) e o template do título em
   `..\SMM2-Template-smm2` (outro lugar: `--template` ou `SMM2_TEMPLATE`). Os caminhos não podem ter espaços.
2. Coloque os NSPs do jogo base e da atualização 3.0.3 em `Rom\`, o `prod.keys` em `Keys\` e a firmware (`.nca`) em
   `Firmeware\`. Para outros lugares: `--rom`, `--keys` e `--firmware`.
3. Execute na raiz do checkout:

```bat
Build-PS5.cmd --check
Build-PS5.cmd
```

`--check` só confere as ferramentas, o pacote e os arquivos de entrada. O build refaz apenas o que mudou e pode ser
interrompido: rode de novo e ele continua. `--jobs N` muda o número de compilações em paralelo, `--out` a pasta de
saída. Os logs de cada etapa ficam em `recomp\work\ps5\windows\logs`.

### Pela janela, sem linha de comando

`SMM2-PS5-Builder.exe` faz o mesmo preparo: você escolhe os dumps, as chaves, a firmware e o destino, e ele confere tudo
antes de liberar o botão **Preparar SMMP20001**. Ele fica em `builder\`, junto das ferramentas que usa.
Fora do checkout, sem o builder por perto, o programa funciona só como simulação e avisa isso na tela. Para compilar o
programa (Rust com MSVC):

```bat
cd recomp\ps5\windows\app
cargo build --release
copy target\release\smm2-ps5-builder.exe ..\..\..\..\builder\SMM2-PS5-Builder.exe
```

- As opções iniciais (Desafio 100 Mario, todas as dificuldades) valem na primeira vez que o jogo abre no console. Se já
  existe um `smm2mods.ini` em `/data/smm2/config`, ele não é alterado. Na linha de comando: `--hundred 0|1` e
  `--unlock-all 0|1`.
- **Refazer tudo do zero** (`--clean`) apaga só os arquivos de trabalho do build em `recomp\work`.
- Só um preparo por vez em cada checkout. Cancelar encerra tudo que foi iniciado e o próximo preparo aproveita o que
  ficou pronto.
- As escolhas ficam em `%APPDATA%\smm2-ps5-builder\config.json` (caminhos, opções e endereços do online, sem os tokens) e o registro do último
  preparo em `ultimo-preparo.log`, na mesma pasta.

#### A aba Online (opcional)

Escolhe o serviço (OpenCourse World, Nextendo Network ou servidor próprio), testa e envia as configurações ao PS5:

- **Testar conexão** roda no PC e só fala com o serviço escolhido. No OpenCourse World confere o endereço, o certificado e
  o token. Na Nextendo, só se o site e o servidor respondem: a conta é ligada no menu do jogo.
- **Enviar ao PS5** usa o FTP do console (porta 2121, só endereços da rede local). Recusa se o jogo estiver aberto ou se
  nunca foi aberto. Em `/data/smm2/config`, muda só as linhas do online em `smm2mods.ini` e grava o `ocw-config.json`. Os
  arquivos anteriores ficam ao lado, com o final `.antes-do-builder`.
- Os tokens não são salvos no PC, não aparecem em mensagens nem vão para a `SMMP20001`. O FTP não é criptografado: use só na
  rede de casa.

#### Os mods do SMM1 (opcional)

Os trajes do Cogumelo Misterioso, o Mario Esquisito e as letras do título usam arquivos feitos do seu Super Mario Maker de
Wii U. No item 04, escolha uma destas origens:

- **o disco `.wux`**, com o `keys.txt` do Wii U. As chaves são testadas no próprio disco, nunca aparecem na tela nem no
  registro, e cada bloco lido é conferido com os hashes do disco;
- **a pasta extraída** (`meta` e `content`), ou uma pasta que tenha o jogo e a atualização v208 em subpastas.

Na linha de comando:

```bat
Build-PS5.cmd --smm1 "Rom\Super Mario Maker (USA) (En,Fr,Es).wux" --wiiu-keys Keys\keys.txt --costumes 1 --lanky 1 --title-letters 1
```

Os arquivos vão para `mods-generated` no pacote. As três opções são só o estado inicial: os cartões ficam no menu do jogo.
Uma atualização v208 que venha dentro do disco não é lida: para usá-la, escolha a pasta com os dois extraídos.

### O que há em `builder`

| Pasta | Conteúdo |
|---|---|
| `SMM2-PS5-Builder.exe` | a janela, compilada de `recomp\ps5\windows\app` |
| `python` | Python 3.13 com `capstone`, `unicorn` e `lz4` (versões em `tools/requirements-gen.txt`) |
| `tools\bin` | `clang.exe`, `ld.lld.exe`, `llvm-nm.exe`, `ps5-native-tool.exe` e suas DLLs |
| `ps5` | o pacote de dependências: SDK, RADV, SDL3, shaderc, `hactool.exe`, `make.exe`, `gen_smm1_mods.exe` e as versões em `PACK.json` |

O pacote `ps5` é feito uma vez no Linux (Docker ou WSL2), depois de um build completo lá, e só precisa ser refeito
quando muda a versão do PS5_PayloadSDK, do PS5_Vulkan, do PS5_Mesa, da SDL ou do shaderc, ou os assets do template:

```bash
SMM2_TEMPLATE=~/SMM2-Template-smm2 bash recomp/ps5/windows/make_pack.sh /mnt/c/Dev/smm2recomp-ps5/builder/ps5
```

O `gen_smm1_mods.exe`, que faz os arquivos do SMM1, também pode ser refeito sozinho, no Git Bash e sem Docker. É preciso
quando mudam os fontes dele; `build.py` avisa:

```bash
bash recomp/ps5/windows/make_smm1_tool.sh
```

Ele não contém arquivos do jogo, chaves nem código gerado. `build.py` recusa um pacote alterado ou de outra versão do SDK.

## Windows + WSL2

O wrapper `Build-PS5.ps1` recebe os NSPs e `prod.keys` que estão no Windows, converte os caminhos para o WSL2 e
executa `ps5/build_smm2.sh`. O script Linux extrai e valida a versão 3.0.3, gera o código com a base de endereço
PS5, compila o jogo, liga/assina o título e copia o pacote inteiro para `C:\Dev\smm2recomp\dist\SMMP20001\`.

## Uma vez por máquina

No WSL2 Debian, o ambiente precisa ter `make`, `python3`, `python3-venv`, `git`, `cmake`, `ninja`, `clang` e as
ferramentas de build usadas pelo PS5_Vulkan. O checkout deve conter o submodule PS5_Vulkan no pin registrado, o
SDK instalado em `.local/ps5-deps/ps5-payload-sdk`, `ps5-native-tool`, e os arquivos de dependências já compilados:

- `work/ps5/radv-release/lib/libvulkan_radeon.ps5.a`
- `work/ps5/shaderc-build/libshaderc/libshaderc_combined.a`
- `work/ps5/sdl/lib/libSDL3.a` e a instalação SDL em `work/ps5/sdl`
- `build/hactool-linux-x86_64/hactool`
- o template do título, em `~/SMM2-Template-smm2` ou ao lado deste repositório (outro caminho: `SMM2_TEMPLATE`).
  `ps5/link_title.sh` monta o título por ele: ponto de entrada, stubs e lista de objetos do runtime
- as fontes e os dados de sistema da firmware em `work/private/smm2/sysroot` (`games/smm2/sysdata.py`); sem eles o
  pacote é gerado com um aviso, e o jogo não passa do início

O wrapper verifica esses artefatos e informa qual falta. O `prod.keys` é lido no caminho original do Windows via
`/mnt/c`; o script não o copia para o repositório.

## Onde o título guarda os arquivos do jogador

Em `/data/smm2`: `save/`, `config/` (`smm2.ini`, `smm2mods.ini`, `ocw-config.json`), `net/` e `mods/`. Se o título não
conseguir gravar em `/data`, usa a própria pasta (`/app0`, ou `/data/homebrew/SMMP20001` por FTP) e avisa no
`smm2-runtime.log`. Cache, fontes e dados do jogo ficam sempre na pasta do título.

A splash de abertura vem de `docs/Splashscreen/` e vai para `assets/splash/` no pacote. Trocar, desligar e validar:
`docs/superpowers/specs/2026-12-27-startup-splash-design.md`.

## Gerar o EBOOT do SMM2

Abra PowerShell na raiz do checkout e execute:

```powershell
.\recomp\Build-PS5.ps1
```

Por padrão, o script encontra os dois NSPs SMM2 em `Rom/` e lê `Keys/prod.keys`. Para indicar outros caminhos ou
usar mais workers:

```powershell
.\recomp\Build-PS5.ps1 `
  -RomDirectory 'D:\Jogos\SMM2' `
  -KeysFile 'D:\Nintendo\prod.keys' `
  -Distro Debian `
  -Jobs 8
```

Pacote final no Windows (fora do filesystem interno do WSL2):

```text
C:\Dev\smm2recomp\dist\SMMP20001\eboot.bin
C:\Dev\smm2recomp\dist\SMMP20001\extracted\
C:\Dev\smm2recomp\dist\SMMP20001\sce_sys\
C:\Dev\smm2recomp\dist\SMMP20001\sce_module\
```

Uma cópia de trabalho do pacote também fica no WSL2 em `recomp/work/ps5/dist/SMMP20001/`. Espaço livre amplo é
necessário: os arquivos do jogo são extraídos e o código lifted gera muitos objetos intermediários. O diretório
`dist/` da solução já está no `.gitignore` da raiz.
