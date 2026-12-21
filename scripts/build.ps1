<#
.SYNOPSIS
    Compila o plugin SKSE STRTimeWeatherSync e empacota um .zip pronto para instalar no MO2.
.DESCRIPTION
    Requer Visual Studio (workload "Desenvolvimento para desktop com C++"), CMake, Ninja e VCPKG_ROOT configurado.
#>
param(
    [ValidateSet("release", "debug")]
    [string]$Preset = "release"
)

$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
Push-Location $root

try {
    if (-not $env:VCPKG_ROOT) {
        throw "Variavel de ambiente VCPKG_ROOT nao definida. Instale o vcpkg e defina VCPKG_ROOT antes de compilar."
    }

    $semver = (Get-Content -Raw (Join-Path $root "VERSION")).Trim()
    Write-Host "=== Building STRTimeWeatherSync v$semver ($Preset) ===" -ForegroundColor Cyan

    cmake --preset $Preset
    if ($LASTEXITCODE -ne 0) { throw "CMake configure falhou." }

    cmake --build --preset $Preset
    if ($LASTEXITCODE -ne 0) { throw "CMake build falhou." }

    $dllPath = Join-Path $root "build\$Preset\STRTimeWeatherSync.dll"
    if (-not (Test-Path $dllPath)) {
        throw "DLL nao encontrada em $dllPath"
    }

    $stage = Join-Path $root "dist-packages\stage"
    $outZip = Join-Path $root "dist-packages\STRTimeWeatherSync-v$semver-$Preset.zip"

    if (Test-Path $stage) { Remove-Item -Recurse -Force $stage }
    New-Item -ItemType Directory -Force -Path (Join-Path $stage "SKSE\Plugins") | Out-Null

    Copy-Item $dllPath (Join-Path $stage "SKSE\Plugins\")
    $pdbPath = Join-Path $root "build\$Preset\STRTimeWeatherSync.pdb"
    if (Test-Path $pdbPath) {
        Copy-Item $pdbPath (Join-Path $stage "SKSE\Plugins\")
    }
    Copy-Item (Join-Path $root "dist\SKSE\Plugins\STRTimeWeatherSync.ini") (Join-Path $stage "SKSE\Plugins\")
    Copy-Item (Join-Path $root "README.md") $stage
    Copy-Item (Join-Path $root "CHANGELOG.md") $stage

    if (Test-Path $outZip) { Remove-Item -Force $outZip }
    Compress-Archive -Path "$stage\*" -DestinationPath $outZip -Force

    Write-Host "Pacote MO2 criado com sucesso: $outZip" -ForegroundColor Green
} finally {
    Pop-Location
}
