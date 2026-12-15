[CmdletBinding()]
param(
    [string]$RomDirectory = (Join-Path $PSScriptRoot '..\Rom'),
    [string]$KeysFile = (Join-Path $PSScriptRoot '..\Keys\prod.keys'),
    [string]$Distro = 'Debian',
    [int]$Jobs = 4
)

$ErrorActionPreference = 'Stop'

function ConvertTo-WslPath([string]$Path) {
    $resolved = (Resolve-Path -LiteralPath $Path).Path
    $converted = & wsl.exe --distribution $Distro --exec wslpath -a -- $resolved
    if ($LASTEXITCODE -ne 0 -or -not $converted) {
        throw "Não foi possível converter o caminho para WSL2: $resolved"
    }
    return ($converted | Select-Object -First 1).Trim()
}

if ($Jobs -lt 1) { throw 'Jobs deve ser pelo menos 1.' }
if (-not (Get-Command wsl.exe -ErrorAction SilentlyContinue)) {
    throw 'wsl.exe não foi encontrado. Instale/ative o WSL2 e uma distribuição Linux.'
}
$null = & wsl.exe --distribution $Distro --exec true 2>$null
if ($LASTEXITCODE -ne 0) {
    throw "A distribuição WSL '$Distro' não está instalada. Consulte: wsl.exe --list --verbose"
}

$rom = (Resolve-Path -LiteralPath $RomDirectory).Path
$base = Get-ChildItem -LiteralPath $rom -File | Where-Object Name -Match '01009B90006DC000.*\.nsp$' | Select-Object -First 1
$update = Get-ChildItem -LiteralPath $rom -File | Where-Object Name -Match '01009B90006DC800.*\.nsp$' | Select-Object -First 1
if (-not $base) { throw "NSP base do SMM2 (01009B90006DC000) não encontrado em $rom" }
if (-not $update) { throw "NSP do update do SMM2 (01009B90006DC800) não encontrado em $rom" }
if (-not (Test-Path -LiteralPath $KeysFile -PathType Leaf)) { throw "Arquivo prod.keys não encontrado: $KeysFile" }

$repoWsl = ConvertTo-WslPath $PSScriptRoot
$baseWsl = ConvertTo-WslPath $base.FullName
$updateWsl = ConvertTo-WslPath $update.FullName
$keysWsl = ConvertTo-WslPath $KeysFile

Write-Host "Build PS5 do SMM2 via WSL2 ($Distro)"
Write-Host "Base:   $($base.Name)"
Write-Host "Update: $($update.Name)"
Write-Host 'As keys serão lidas pelo hactool no WSL; não serão copiadas nem exibidas.'

$buildScriptWsl = $repoWsl.TrimEnd('/') + '/ps5/build_smm2.sh'
& wsl.exe --distribution $Distro --exec bash $buildScriptWsl `
    --base-nsp $baseWsl --update-nsp $updateWsl --keys $keysWsl --jobs $Jobs
if ($LASTEXITCODE -ne 0) {
    throw "Build PS5 falhou (código $LASTEXITCODE). Veja a mensagem de erro acima."
}

$solutionRoot = Split-Path -Parent $PSScriptRoot
$eboot = Join-Path $solutionRoot 'dist\PPSA99015\eboot.bin'
if (-not (Test-Path -LiteralPath $eboot -PathType Leaf)) {
    throw "O build terminou, mas o EBOOT esperado não foi encontrado: $eboot"
}
Write-Host "EBOOT pronto: $eboot"
