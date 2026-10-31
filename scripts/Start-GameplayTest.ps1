[CmdletBinding()]
param(
    [string]$BuildPreset = "win-amd64-debug",

    [string]$GameDataRoot,

    [string]$ExecutablePath
)

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

$RepoRoot = [System.IO.Path]::GetFullPath((Join-Path $PSScriptRoot ".."))
if ([string]::IsNullOrWhiteSpace($GameDataRoot)) {
    $GameDataRoot = Join-Path $RepoRoot "game"
}
if ([string]::IsNullOrWhiteSpace($ExecutablePath)) {
    $ExecutablePath = Join-Path $RepoRoot "out\build\$BuildPreset\bfbc2_recomp.exe"
}

$resolvedGameDataRoot = [System.IO.Path]::GetFullPath($GameDataRoot)
$resolvedExecutable = [System.IO.Path]::GetFullPath($ExecutablePath)

if (-not (Test-Path -LiteralPath $resolvedGameDataRoot -PathType Container)) {
    throw "Game data directory does not exist: $resolvedGameDataRoot"
}
foreach ($requiredFile in @("Default.xex", "Game.xex")) {
    $requiredPath = Join-Path $resolvedGameDataRoot $requiredFile
    if (-not (Test-Path -LiteralPath $requiredPath -PathType Leaf)) {
        throw "Required game file does not exist: $requiredPath"
    }
}
if (-not (Test-Path -LiteralPath $resolvedExecutable -PathType Leaf)) {
    throw "BFBC2 executable does not exist: $resolvedExecutable"
}

$overridePath = Join-Path $resolvedGameDataRoot "XenonGameSettings.cfg"
if (Test-Path -LiteralPath $overridePath) {
    throw "Refusing to overwrite an existing game settings override: $overridePath"
}

$overrideText = (
    "Client.LoadMenu false`r`n" +
    "Client.DisableMovies true`r`n" +
    "Server.DisableCutscenes true`r`n"
)
$encoding = [System.Text.ASCIIEncoding]::new()
$overrideBytes = $encoding.GetBytes($overrideText)
$createdOverride = $false

try {
    $stream = [System.IO.File]::Open(
        $overridePath,
        [System.IO.FileMode]::CreateNew,
        [System.IO.FileAccess]::Write,
        [System.IO.FileShare]::Read
    )
    try {
        $stream.Write($overrideBytes, 0, $overrideBytes.Length)
    } finally {
        $stream.Dispose()
    }
    $createdOverride = $true

    $arguments = @(
        "--game_data_root=`"$resolvedGameDataRoot`""
        "--skip_splash=true"
        "--auto_start_campaign=true"
        "--mnk_mode=true"
        "--resolution_scale=1"
        "--readback_resolve=fast"
        "--d3d12_present_frame_limiter=true"
        "--d3d12_present_frame_limiter_fps=30"
        "--vblank_no_vsync_use_present_limiter=true"
        "--vblank_host_clock_pacing=true"
        "--presenter_present_cadence_log=true"
    )

    Write-Host "Starting deterministic campaign test..."
    Write-Host "  Executable: $resolvedExecutable"
    Write-Host "  Game data:  $resolvedGameDataRoot"
    $process = Start-Process `
        -FilePath $resolvedExecutable `
        -WorkingDirectory $RepoRoot `
        -ArgumentList $arguments `
        -PassThru `
        -Wait
    if ($process.ExitCode -ne 0) {
        throw "BFBC2 exited with code $($process.ExitCode)."
    }
} finally {
    if ($createdOverride -and (Test-Path -LiteralPath $overridePath -PathType Leaf)) {
        $currentBytes = [System.IO.File]::ReadAllBytes($overridePath)
        $unchanged = $currentBytes.Length -eq $overrideBytes.Length
        for ($i = 0; $unchanged -and $i -lt $overrideBytes.Length; $i++) {
            $unchanged = $currentBytes[$i] -eq $overrideBytes[$i]
        }

        if ($unchanged) {
            Remove-Item -LiteralPath $overridePath -Force
        } else {
            Write-Warning (
                "The game settings override changed while the test was running; " +
                "leaving it in place: $overridePath"
            )
        }
    }
}
