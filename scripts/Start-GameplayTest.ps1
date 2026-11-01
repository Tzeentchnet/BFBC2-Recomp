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

    [switch]$FlushScalarDenormals,

    [switch]$TraceUserProfile,

    [switch]$TraceFriendlyOrders,

    [switch]$TraceFriendlyPositions,

    [switch]$TraceIntro,

    [switch]$KeepIntro,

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

$sourceOverridePath = Join-Path $resolvedGameDataRoot "XenonGameSettings.cfg"
$encoding = [System.Text.Encoding]::GetEncoding(28591)
$sourceText = ""
$byteOrderMark = ""
if (Test-Path -LiteralPath $sourceOverridePath) {
    if (-not (Test-Path -LiteralPath $sourceOverridePath -PathType Leaf)) {
        throw "The game settings override is not a file: $sourceOverridePath"
    }
    $sourceText = $encoding.GetString([System.IO.File]::ReadAllBytes($sourceOverridePath))
    if ($sourceText.Contains([char]0)) {
        throw "The game settings override contains null bytes and cannot be safely copied: $sourceOverridePath"
    }
    $utf8Bom = $encoding.GetString([byte[]](0xEF, 0xBB, 0xBF))
    if ($sourceText.StartsWith($utf8Bom)) {
        $byteOrderMark = $utf8Bom
        $sourceText = $sourceText.Substring($utf8Bom.Length)
    }
}
if ($UseExistingMatchingOverride) {
    Write-Warning "-UseExistingMatchingOverride is no longer needed; the original settings are always preserved."
}
if ($sourceText -match '(?im)^[ \t]*(Client\.DisableMovies|Server\.DisableCutscenes)[ \t]+true\b') {
    Write-Warning "The existing game settings disable movies or cutscenes; the test will preserve that setting."
}

$settingsText = [System.Text.RegularExpressions.Regex]::Replace(
    $sourceText,
    '(?im)^[ \t]*(?:Client\.(?:LoadMenu|Level)|Server\.Level)[ \t]+[^\r\n]*(?:\r?\n|$)',
    ''
)
if ($settingsText.Length -gt 0 -and -not $settingsText.EndsWith("`n")) {
    $settingsText += "`r`n"
}
$settingsText = $byteOrderMark + $settingsText +
    "Client.LoadMenu false`r`nServer.Level Levels/$Level`r`nClient.Level Levels/$Level`r`n"
$settingsBytes = $encoding.GetBytes($settingsText)

$runId = "$(Get-Date -Format 'yyyyMMdd-HHmmss')-$([guid]::NewGuid().ToString('N').Substring(0, 8))"
$logDir = Join-Path $RepoRoot "out\runs"
$settingsDirectory = Join-Path $logDir "settings-$runId"
$settingsPath = Join-Path $settingsDirectory "XenonGameSettings.cfg"
$createdSettingsDirectory = $false
$createdSettingsFile = $false

try {
    New-Item -ItemType Directory -Force -Path $logDir | Out-Null
    New-Item -ItemType Directory -Path $settingsDirectory | Out-Null
    $createdSettingsDirectory = $true
    $stream = [System.IO.File]::Open(
        $settingsPath,
        [System.IO.FileMode]::CreateNew,
        [System.IO.FileAccess]::Write,
        [System.IO.FileShare]::Read
    )
    $createdSettingsFile = $true
    try {
        $stream.Write($settingsBytes, 0, $settingsBytes.Length)
    } finally {
        $stream.Dispose()
    }

    $arguments = @(
        "--game_data_root=`"$resolvedGameDataRoot`""
        "--gameplay_test_settings_root=`"$settingsDirectory`""
        "--skip_splash=true"
        "--auto_start_campaign=true"
        "--campaign_level=$Level"
        "--auto_start_campaign_hold_ms=$CampaignHoldMilliseconds"
        "--no-fullscreen"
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
    if ($FlushScalarDenormals) {
        $arguments += "--ppc_scalar_flush_denormals=true"
        Write-Warning "Flushing scalar denormals is known to break mission-2 squad navigation."
    } else {
        $arguments += "--no-ppc_scalar_flush_denormals"
    }
    if ($TraceUserProfile) {
        $arguments += "--xam_user_profile_trace=true"
    }
    if ($TraceFriendlyOrders) {
        $arguments += "--friendly_order_trace=true"
    } elseif ($TraceFriendlyPositions) {
        $arguments += "--no-friendly_order_trace"
    }
    if ($TraceFriendlyPositions) {
        $arguments += "--friendly_position_trace=true"
    }
    if ($TraceIntro) {
        $arguments += "--gameplay_intro_trace=true"
    }
    $skipRecognizedIntro = -not $KeepIntro -and $Level -eq "SP_02"
    if ($skipRecognizedIntro) {
        $arguments += "--auto_skip_mission_intro=true"
    } else {
        $arguments += "--no-auto_skip_mission_intro"
        if (-not $KeepIntro) {
            Write-Warning (
                "Automatic intro skipping is only verified for SP_02; " +
                "the $Level opening will be preserved."
            )
        }
    }

    Write-Host "Starting deterministic campaign test..."
    Write-Host "  Executable: $resolvedExecutable"
    Write-Host "  Game data:  $resolvedGameDataRoot"
    Write-Host "  Settings:   isolated copy; original preserved"
    Write-Host "  Display:    windowed"
    Write-Host "  Intro:      $(if ($skipRecognizedIntro) { 'skip recognized opening once (Xbox Back)' } else { 'preserved' })"
    Write-Host "  Timeout:    $TimeoutSeconds seconds"
    Write-Host "  Input:      $(if ($DisableMnkMode) { 'controller only' } else { 'mouse and keyboard' })"
    Write-Host "  Scalar FP:  $(if ($FlushScalarDenormals) { 'flush denormals' } else { 'preserve denormals' })"
    if ($TraceUserProfile) {
        Write-Host "  Trace:      Xam user/profile calls"
    }
    if ($TraceFriendlyOrders) {
        Write-Host "  Trace:      friendly squad order selection and movement"
    }
    if ($TraceFriendlyPositions) {
        Write-Host "  Trace:      friendly squad positions"
    }
    if ($TraceIntro) {
        Write-Host "  Trace:      mission cutscene playback and input"
    }
    if ($CampaignHoldMilliseconds -gt 0) {
        Write-Host "  Campaign debug hold: $CampaignHoldMilliseconds milliseconds"
    }
    $logFile = Join-Path $logDir "run-$runId.log"
    $stdoutFile = Join-Path $logDir "run-$runId.stdout.txt"
    $stderrFile = Join-Path $logDir "run-$runId.stderr.txt"
    $abortReport = Join-Path $RepoRoot "bfbc2_abort_report.txt"
    $arguments += "--log_file=`"$logFile`""
    Write-Host "  Log:        $logFile"

    $processStartTime = [DateTime]::UtcNow
    $process = Start-Process `
        -FilePath $resolvedExecutable `
        -WorkingDirectory $RepoRoot `
        -ArgumentList $arguments `
        -RedirectStandardOutput $stdoutFile `
        -RedirectStandardError $stderrFile `
        -PassThru
    $timedOut = -not $process.WaitForExit($TimeoutSeconds * 1000)
    if ($timedOut) {
        $process.Refresh()
        if (-not $process.HasExited) {
            Stop-Process -Id $process.Id
            $process.WaitForExit()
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
    if ((Test-Path -LiteralPath $abortReport -PathType Leaf) -and
        (Get-Item -LiteralPath $abortReport).LastWriteTimeUtc -ge $processStartTime) {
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
    if ($createdSettingsFile -and (Test-Path -LiteralPath $settingsPath -PathType Leaf)) {
        $currentBytes = [System.IO.File]::ReadAllBytes($settingsPath)
        $unchanged = $currentBytes.Length -eq $settingsBytes.Length
        for ($i = 0; $unchanged -and $i -lt $settingsBytes.Length; $i++) {
            $unchanged = $currentBytes[$i] -eq $settingsBytes[$i]
        }

        if ($unchanged) {
            Remove-Item -LiteralPath $settingsPath -Force
        } else {
            Write-Warning (
                "The isolated test settings changed while the test was running; " +
                "leaving them in place: $settingsPath"
            )
        }
    }
    if ($createdSettingsDirectory) {
        try {
            [System.IO.Directory]::Delete($settingsDirectory)
        } catch {
            Write-Warning "Could not remove the test settings directory; leaving it in place: $settingsDirectory ($_)"
        }
    }
}
