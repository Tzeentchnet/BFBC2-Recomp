[CmdletBinding()]
param(
    # Release version without the leading "v", for example 0.1.0.
    [Parameter(Mandatory)]
    [ValidatePattern('^\d+\.\d+\.\d+([-.][0-9A-Za-z.-]+)?$')]
    [string]$Version,

    [string]$BuildDir = (Join-Path $PSScriptRoot "..\out\build\win-amd64-release"),

    [string]$OutputDir = (Join-Path $PSScriptRoot "..\out\release"),

    # Built by bfbc2_pipeline_list_tool; see docs/Implementation/SdkSetup.md.
    [string]$PipelineList = (Join-Path $PSScriptRoot "..\out\pipeline-list\bfbc2_pipeline_list.bin"),

    # Package without the list. Players then build pipelines while they play.
    [switch]$NoPipelineList
)

# Packages a Windows build as BFBC2Recomp-v<Version>-Windows-x64.zip, with
# recomplauncher.json beside bfbc2_recomp.exe at the top of the zip. Player
# settings, logs, debug symbols and game data are never included. The pipeline
# list has shader hashes and render state only, and is not in the repository.

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

$RepoRoot = (Resolve-Path (Join-Path $PSScriptRoot "..")).Path
$build = (Resolve-Path -LiteralPath $BuildDir).Path
# Without AMD's DLLs the game has FSR 1 only. A build has none if it was
# configured with BFBC2_ENABLE_FSR=OFF or could not fetch them.
$RequiredFiles = @("bfbc2_recomp.exe", "bfbc2_recomp_Game.dll", "bfbc2_recomp_Splash.dll",
    "amd_fidelityfx_loader_dx12.dll", "amd_fidelityfx_upscaler_dx12.dll",
    "amd_fidelityfx_loader_vk.dll", "amd_fidelityfx_upscaler_vk.dll")
$OptionalFiles = @("bfbc2_launcher.exe")

foreach ($name in $RequiredFiles) {
    if (-not (Test-Path -LiteralPath (Join-Path $build $name) -PathType Leaf)) {
        throw "Missing $name in $build. Build the win-amd64-release preset first."
    }
}

if (-not $NoPipelineList) {
    if (-not (Test-Path -LiteralPath $PipelineList -PathType Leaf)) {
        throw "Missing the pipeline list $PipelineList. Build it with bfbc2_pipeline_list_tool, or pass -NoPipelineList."
    }
    $header = [System.Text.Encoding]::ASCII.GetString(
        [System.IO.File]::ReadAllBytes((Resolve-Path -LiteralPath $PipelineList).Path), 0, 8)
    if ($header -ne "BFBC2PL1") {
        throw "$PipelineList is not a pipeline list."
    }
}

$manifest = Join-Path $RepoRoot "recomplauncher.json"
$null = Get-Content -LiteralPath $manifest -Raw | ConvertFrom-Json

$name = "BFBC2Recomp-v$Version-Windows-x64"
$staging = Join-Path ([System.IO.Path]::GetTempPath()) "$name-$([guid]::NewGuid().ToString('N'))"
New-Item -ItemType Directory -Path $staging | Out-Null
try {
    $files = @($RequiredFiles + $OptionalFiles | ForEach-Object { Join-Path $build $_ } |
        Where-Object { Test-Path -LiteralPath $_ -PathType Leaf })
    # Runtime DLLs the build placed beside the executable (ReXGlue, Tracy,
    # and d3dcompiler_47.dll for ReGPU builds).
    $files += @(Get-ChildItem -LiteralPath $build -Filter "*.dll" -File |
        Where-Object { $RequiredFiles -notcontains $_.Name } |
        ForEach-Object { $_.FullName })
    $files += $manifest
    $files += Join-Path $RepoRoot "THIRD_PARTY_NOTICES.txt"

    foreach ($file in $files) {
        Copy-Item -LiteralPath $file -Destination $staging
    }
    if (-not $NoPipelineList) {
        Copy-Item -LiteralPath $PipelineList `
            -Destination (Join-Path $staging "bfbc2_pipeline_list.bin")
    }

    New-Item -ItemType Directory -Force -Path $OutputDir | Out-Null
    $zip = Join-Path (Resolve-Path -LiteralPath $OutputDir).Path "$name.zip"
    if (Test-Path -LiteralPath $zip) {
        Remove-Item -LiteralPath $zip
    }
    Compress-Archive -Path (Join-Path $staging "*") -DestinationPath $zip
} finally {
    Remove-Item -LiteralPath $staging -Recurse -Force
}

Write-Host "Packaged $zip ($((Get-Item -LiteralPath $zip).Length) bytes)"
