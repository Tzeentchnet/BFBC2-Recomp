[CmdletBinding()]
param(
    [string]$BuildPreset = "win-amd64-debug",

    [string]$GameDataRoot,

    [string]$ExecutablePath,

    [ValidateRange(1, 3600)]
    [int]$TimeoutSeconds = 300,

    [ValidateRange(0, 60000)]
    [int]$CampaignHoldMilliseconds = 0,

    [switch]$UseExistingMatchingOverride,

    [switch]$DisableMnkMode,

    [switch]$TraceUserProfile,

    [switch]$TraceFriendlyOrders,

    # Start another single-player level, e.g. SP_02. Adds the Server.Level and
    # Client.Level settings and selects the matching package overlay.
    [ValidatePattern("^SP_[0-9]{2}$")]
    [string]$Level = "SP_01"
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
$overrideText = (
    "Client.LoadMenu false`r`n" +
    "Client.DisableMovies true`r`n" +
    "Server.DisableCutscenes true`r`n"
)
if ($Level -ne "SP_01") {
    $overrideText += "Server.Level Levels/$Level`r`nClient.Level Levels/$Level`r`n"
}
$encoding = [System.Text.ASCIIEncoding]::new()
$overrideBytes = $encoding.GetBytes($overrideText)
$createdOverride = $false

if (Test-Path -LiteralPath $overridePath) {
    if (-not $UseExistingMatchingOverride) {
        throw "Refusing to overwrite an existing game settings override: $overridePath"
    }

    $existingBytes = [System.IO.File]::ReadAllBytes($overridePath)
    if ($existingBytes.Length -ne $overrideBytes.Length) {
        throw "Existing game settings override does not match the required test settings: $overridePath"
    }
    for ($i = 0; $i -lt $overrideBytes.Length; $i++) {
        if ($existingBytes[$i] -ne $overrideBytes[$i]) {
            throw "Existing game settings override does not match the required test settings: $overridePath"
        }
    }
    Write-Host "Using the existing matching game settings override without taking ownership."
}

try {
    if (-not (Test-Path -LiteralPath $overridePath)) {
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
    }

    $arguments = @(
        "--game_data_root=`"$resolvedGameDataRoot`""
        "--skip_splash=true"
        "--auto_start_campaign=true"
        "--campaign_level=$Level"
        "--auto_start_campaign_hold_ms=$CampaignHoldMilliseconds"
        "--resolution_scale=1"
        "--readback_resolve=fast"
        "--d3d12_present_frame_limiter=true"
        "--d3d12_present_frame_limiter_fps=30"
        "--vblank_no_vsync_use_present_limiter=true"
        "--vblank_host_clock_pacing=true"
        "--presenter_present_cadence_log=true"
    )
    if ($DisableMnkMode) {
        $arguments += "--no-mnk_mode"
    } else {
        $arguments += "--mnk_mode=true"
    }
    if ($TraceUserProfile) {
        $arguments += "--xam_user_profile_trace=true"
    }
    if ($TraceFriendlyOrders) {
        $arguments += "--friendly_order_trace=true"
    }

    Write-Host "Starting deterministic campaign test..."
    Write-Host "  Executable: $resolvedExecutable"
    Write-Host "  Game data:  $resolvedGameDataRoot"
    Write-Host "  Timeout:    $TimeoutSeconds seconds"
    Write-Host "  Input:      $(if ($DisableMnkMode) { 'controller only' } else { 'mouse and keyboard' })"
    if ($TraceUserProfile) {
        Write-Host "  Trace:      Xam user/profile calls"
    }
    if ($TraceFriendlyOrders) {
        Write-Host "  Trace:      friendly squad order selection and movement"
    }
    if ($CampaignHoldMilliseconds -gt 0) {
        Write-Host "  Campaign debug hold: $CampaignHoldMilliseconds milliseconds"
    }
    $runId = Get-Date -Format "yyyyMMdd-HHmmss"
    $logDir = Join-Path $RepoRoot "out\runs"
    New-Item -ItemType Directory -Force -Path $logDir | Out-Null
    $logFile = Join-Path $logDir "run-$runId.log"
    $stdoutFile = Join-Path $logDir "run-$runId.stdout.txt"
    $stderrFile = Join-Path $logDir "run-$runId.stderr.txt"
    $abortReport = Join-Path $RepoRoot "bfbc2_abort_report.txt"
    Remove-Item -LiteralPath $abortReport -Force -ErrorAction SilentlyContinue
    $arguments += "--log_file=`"$logFile`""
    Write-Host "  Log:        $logFile"

    $process = Start-Process `
        -FilePath $resolvedExecutable `
        -WorkingDirectory $RepoRoot `
        -ArgumentList $arguments `
        -RedirectStandardOutput $stdoutFile `
        -RedirectStandardError $stderrFile `
        -PassThru
    $timedOut = $false
    try {
        Wait-Process -Id $process.Id -Timeout $TimeoutSeconds -ErrorAction Stop
    } catch {
        $process.Refresh()
        if (-not $process.HasExited) {
            $timedOut = $true
            Stop-Process -Id $process.Id
            Wait-Process -Id $process.Id -ErrorAction SilentlyContinue
        }
    }

    $rotated = @(Get-ChildItem -Path $logDir -Filter "run-$runId*.log*" |
        Where-Object { $_.FullName -ne $logFile })
    if ($rotated.Count -gt 0) {
        Write-Warning "Log rotated; earlier content is in: $($rotated.Name -join ', ')"
    }
    foreach ($f in @($stdoutFile, $stderrFile)) {
        if ((Test-Path -LiteralPath $f) -and (Get-Item -LiteralPath $f).Length -gt 0) {
            Write-Host "  Non-empty: $f"
        }
    }
    if (Test-Path -LiteralPath $abortReport) {
        Write-Host "Abort report:"
        Get-Content -LiteralPath $abortReport | Write-Host
    }

    if ($timedOut) {
        throw "BFBC2 gameplay test timed out after $TimeoutSeconds seconds (log: $logFile)."
    }

    $process.Refresh()
    $code = $process.ExitCode
    if ($code -ne 0) {
        $kind = switch ($code) {
            3 { "abort (std::abort/assert/terminate)" }
            1 { "guest/runtime failure exit" }
            { $_ -eq -1073741819 } { "access violation" }
            default { "unclassified" }
        }
        throw "BFBC2 exited with code $code [$kind] (log: $logFile)."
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
