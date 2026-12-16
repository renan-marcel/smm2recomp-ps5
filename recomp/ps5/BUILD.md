# Build do SMM2 para PS5 pelo Windows + WSL2

O wrapper `Build-PS5.ps1` recebe os NSPs e `prod.keys` que estão no Windows, converte os caminhos para o WSL2 e
executa `ps5/build_smm2.sh`. O script Linux extrai e valida a versão 3.0.3, gera o código com a base de endereço
PS5, compila o jogo, liga/assina o título e copia o pacote inteiro para `C:\Dev\smm2recomp\dist\PPSA99015\`.

## Uma vez por máquina

No WSL2 Debian, o ambiente precisa ter `make`, `python3`, `python3-venv`, `git`, `cmake`, `ninja`, `clang` e as
ferramentas de build usadas pelo PS5_Vulkan. O checkout deve conter o submodule PS5_Vulkan no pin registrado, o
SDK instalado em `.local/ps5-deps/ps5-payload-sdk`, `ps5-native-tool`, e os arquivos de dependências já compilados:

- `work/ps5/radv-release/lib/libvulkan_radeon.ps5.a`
- `work/ps5/shaderc-build/libshaderc/libshaderc_combined.a`
- `work/ps5/sdl/lib/libSDL3.a` e a instalação SDL em `work/ps5/sdl`
- `build/hactool-linux-x86_64/hactool`

O wrapper verifica esses artefatos e informa qual falta. O `prod.keys` é lido no caminho original do Windows via
`/mnt/c`; o script não o copia para o repositório.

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
C:\Dev\smm2recomp\dist\PPSA99015\eboot.bin
C:\Dev\smm2recomp\dist\PPSA99015\extracted\
C:\Dev\smm2recomp\dist\PPSA99015\sce_sys\
C:\Dev\smm2recomp\dist\PPSA99015\sce_module\
```

Uma cópia de trabalho do pacote também fica no WSL2 em `recomp/work/ps5/dist/PPSA99015/`. Espaço livre amplo é
necessário: os arquivos do jogo são extraídos e o código lifted gera muitos objetos intermediários. O diretório
`dist/` da solução já está no `.gitignore` da raiz.
