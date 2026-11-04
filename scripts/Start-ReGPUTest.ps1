[CmdletBinding()]
param(
    # A build directory configured with -DBFBC2_ENABLE_REGPU=ON.
    [string]$BuildDirectory = "out\build\regpu-debug",

    [ValidatePattern("^SP_[0-9]{2}$")]
    [string]$Level = "SP_02",

    [ValidateRange(1, 3600)]
    [int]$TimeoutSeconds = 300,

    [switch]$KeepIntro,

    # Use Start-GameplayTest.ps1's fixed R0 route and measurement profile.
    # Defaults to the ReGPU RelWithDebInfo build unless -BuildDirectory is set.
    [switch]$MeasurementProfile,

    # Run Default.xex -> Splash.xex -> Game.xex through
    # Start-NormalCampaign.ps1 -Flow new_game instead of loading Game.xex
    # directly. Start is tapped only while Splash.xex is active, and the
    # frontend is driven into a new SP_01 campaign (-Level is ignored). Saves
    # go to a throwaway profile in the run's regpu folder.
    [switch]$NormalSequence,

    # With -NormalSequence, stop once SP_01's first checkpoint is saved.
    [switch]$DriveToFirstCheckpoint,

    # Sets REGPU_DEBUG=1 (ReGPU's debug server, tools/regpuctl.py).
    [switch]$ReGPUDebug,

    # Other ReGPU environment switches, e.g. "REGPU_RING_MB=128". Every other
    # REGPU_* variable is cleared for the launch.
    [ValidatePattern("^REGPU_[A-Z0-9_]+=.*$")]
    [string[]]$ReGPUSwitch = @(),

    # Calls std::terminate after this many presented frames, to check that the
    # abort report is still written under ReGPU.
    [ValidateRange(0, 1000000)]
    [int]$ForceTerminateAfterFrames = 0,

    [ValidatePattern("^--[a-z0-9_]+(=.*)?$")]
    [string[]]$ExtraArguments = @()
)

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

$RepoRoot = [System.IO.Path]::GetFullPath((Join-Path $PSScriptRoot ".."))
if ($MeasurementProfile -and -not $PSBoundParameters.ContainsKey("BuildDirectory")) {
    $BuildDirectory = "out\build\regpu-relwithdebinfo"
}
$buildRoot = if ([System.IO.Path]::IsPathRooted($BuildDirectory)) {
    $BuildDirectory
} else {
    Join-Path $RepoRoot $BuildDirectory
}
$executable = [System.IO.Path]::GetFullPath((Join-Path $buildRoot "bfbc2_recomp.exe"))
$cache = Join-Path $buildRoot "CMakeCache.txt"
if (-not (Test-Path -LiteralPath $cache -PathType Leaf) -or
    -not (Select-String -LiteralPath $cache -Pattern '^BFBC2_ENABLE_REGPU:BOOL=ON$' -Quiet)) {
    throw "$buildRoot is not configured with -DBFBC2_ENABLE_REGPU=ON."
}

$switches = [ordered]@{}
foreach ($entry in $ReGPUSwitch) {
    $name, $value = $entry.Split("=", 2)
    if ($name -eq "REGPU_DEBUG") {
        throw "Use -ReGPUDebug to set REGPU_DEBUG."
    }
    if ($name -eq "REGPU_LOG_DIR") {
        throw "REGPU_LOG_DIR is set by this script (the run's regpu folder)."
    }
    $switches[$name] = $value
}
if ($ReGPUDebug) {
    $switches["REGPU_DEBUG"] = "1"
}
$stamp = "$(Get-Date -Format 'yyyyMMdd-HHmmss')-$([guid]::NewGuid().ToString('N').Substring(0, 8))"
$regpuLogDirectory = Join-Path $RepoRoot "out\runs\regpu-$stamp"
$switches["REGPU_LOG_DIR"] = $regpuLogDirectory

if ($DriveToFirstCheckpoint -and -not $NormalSequence) {
    throw "-DriveToFirstCheckpoint requires -NormalSequence."
}
if ($MeasurementProfile -and $NormalSequence) {
    throw "-MeasurementProfile uses the fixed direct SP_02 route, not -NormalSequence."
}
$arguments = @("--bfbc2_gpu_system=regpu")
if ($MeasurementProfile) {
    $arguments += "--bfbc2_regpu_guest_vblank_hz=1000"
}
if ($ForceTerminateAfterFrames -gt 0) {
    $arguments += "--bfbc2_regpu_force_terminate_after_swaps=$ForceTerminateAfterFrames"
}
$arguments += $ExtraArguments

# Ambient REGPU_* variables would change ReGPU's behavior without a record.
$ambient = @(Get-ChildItem Env: | Where-Object { $_.Name -like "REGPU_*" })
$saved = @{}
foreach ($variable in $ambient) {
    $saved[$variable.Name] = $variable.Value
}
try {
    foreach ($variable in $ambient) {
        Remove-Item -LiteralPath "Env:\$($variable.Name)"
    }
    if ($ambient.Count -gt 0) {
        Write-Host "Cleared ambient: $(($ambient | ForEach-Object Name) -join ', ')"
    }
    New-Item -ItemType Directory -Force -Path $regpuLogDirectory | Out-Null
    foreach ($name in $switches.Keys) {
        [Environment]::SetEnvironmentVariable($name, $switches[$name], "Process")
    }
    Write-Host "ReGPU test (experimental graphics system; saved player settings untouched)"
    Write-Host "  Build:      $buildRoot"
    Write-Host "  Sequence:   $(if ($NormalSequence) { 'Default -> Splash -> Game (new SP_01 campaign)' } else { 'Default -> Game' })"
    Write-Host "  Switches:   $(($switches.Keys | ForEach-Object { "$_=$($switches[$_])" }) -join ' ')"
    Write-Host "  ReGPU log:  $(Join-Path $regpuLogDirectory 'regpu.log')"
    if ($ForceTerminateAfterFrames -gt 0) {
        Write-Host "  Terminate:  std::terminate after $ForceTerminateAfterFrames frames"
    }

    if ($NormalSequence) {
        $normalArguments = @{
            ExecutablePath         = $executable
            Flow                   = "new_game"
            ProfileRoot            = Join-Path $regpuLogDirectory "profile"
            TimeoutSeconds         = $TimeoutSeconds
            DriveToFirstCheckpoint = $DriveToFirstCheckpoint
            ExtraArguments         = $arguments + @(
                "--bfbc2_native_render_mode=off"
                "--gpu_backend=d3d12"
            )
        }
        & (Join-Path $PSScriptRoot "Start-NormalCampaign.ps1") @normalArguments
        return
    }

    $gameplayArguments = @{
        ExecutablePath           = $executable
        Level                    = $Level
        TimeoutSeconds           = $TimeoutSeconds
        GpuBackend               = "d3d12"
        NativeRenderMode         = "off"
        DisableTextureOverrides  = $true
        KeepIntro                = $KeepIntro
        MeasurementProfile       = $MeasurementProfile
        ExtraArguments           = $arguments
    }
    & (Join-Path $PSScriptRoot "Start-GameplayTest.ps1") @gameplayArguments
} finally {
    foreach ($name in $switches.Keys) {
        Remove-Item -LiteralPath "Env:\$name" -ErrorAction SilentlyContinue
    }
    foreach ($name in $saved.Keys) {
        [Environment]::SetEnvironmentVariable($name, $saved[$name], "Process")
    }
}
