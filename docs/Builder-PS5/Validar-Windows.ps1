[CmdletBinding()]
param([switch]$Executar)
$ErrorActionPreference = 'Stop'
Push-Location -LiteralPath $PSScriptRoot
try {
    if (-not (Get-Command cargo -ErrorAction SilentlyContinue)) {
        throw 'Instale o Rust com a toolchain MSVC e o Visual Studio Build Tools com C++ para desktop.'
    }
    & cargo test
    if ($LASTEXITCODE -ne 0) { throw 'Falha nos testes Rust.' }
    & cargo build --release
    if ($LASTEXITCODE -ne 0) { throw 'Falha no build do aplicativo.' }
    $AppPath = Join-Path $PSScriptRoot 'target\release\smm2-ps5-builder.exe'
    if (-not (Test-Path -LiteralPath $AppPath -PathType Leaf)) { throw 'Executavel nao localizado no diretorio padrao.' }
    Write-Output $AppPath
    if ($Executar) { Start-Process -FilePath $AppPath -WorkingDirectory $PSScriptRoot }
} finally { Pop-Location }
