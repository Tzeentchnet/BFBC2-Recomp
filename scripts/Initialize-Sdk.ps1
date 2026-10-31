[CmdletBinding()]
param(
    [ValidateRange(1, 64)]
    [int]$Jobs = 8
)

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

$RepoRoot = [System.IO.Path]::GetFullPath((Join-Path $PSScriptRoot ".."))
$SdkPath = Join-Path $RepoRoot "third_party\rexglue-sdk"
$ImGuiRelativePath = "thirdparty/imgui"
$ImGuiPath = Join-Path $SdkPath "thirdparty\imgui"
$ImGuiFallbackCommit = "93bd4f0adb7bb9c18c397cdc3e7abbf5c4744dc1"
$ImGuiPatch = Join-Path $RepoRoot "patches\rexglue-imgui-rasterizer-gamma.patch"
$SdkMigrationPatch = Join-Path $RepoRoot "patches\rexglue-migration-scan-exclusions.patch"
$SdkOverlappingModulesPatch = Join-Path $RepoRoot "patches\rexglue-overlapping-module-codegen.patch"
$SdkConditionalCtrPatch = Join-Path $RepoRoot "patches\rexglue-conditional-ctr-and-code-sections.patch"
$SdkDynamicModuleUnloadPatch = Join-Path $RepoRoot "patches\rexglue-dynamic-module-unload.patch"
$SdkGuestThreadCallbackPatch = Join-Path $RepoRoot "patches\rexglue-guest-thread-callback.patch"

function Invoke-Git {
    param([string[]]$Arguments)

    & git @Arguments
    if ($LASTEXITCODE -ne 0) {
        throw "git $($Arguments -join ' ') failed with exit code $LASTEXITCODE."
    }
}

function Test-GitPatch {
    param(
        [string]$Repository,
        [string]$PatchPath,
        [switch]$Reverse
    )

    $arguments = @(
        "-C", $Repository,
        "apply", "--ignore-space-change", "--check"
    )
    if ($Reverse) {
        $arguments += "--reverse"
    }
    $arguments += $PatchPath

    $previousErrorActionPreference = $ErrorActionPreference
    try {
        $ErrorActionPreference = "SilentlyContinue"
        & git @arguments 2>$null
        return $LASTEXITCODE -eq 0
    } finally {
        $ErrorActionPreference = $previousErrorActionPreference
    }
}

function Apply-GitPatch {
    param(
        [string]$Repository,
        [string]$PatchPath,
        [string]$Description
    )

    if (Test-GitPatch -Repository $Repository -PatchPath $PatchPath) {
        Invoke-Git @("-C", $Repository, "apply", "--ignore-space-change", $PatchPath)
        return
    }

    if (-not (Test-GitPatch -Repository $Repository -PatchPath $PatchPath -Reverse)) {
        throw "$Description patch does not apply cleanly."
    }
}

Invoke-Git @(
    "-C", $RepoRoot,
    "submodule", "update", "--init", "--",
    "third_party/rexglue-sdk"
)

Apply-GitPatch `
    -Repository $SdkPath `
    -PatchPath $SdkMigrationPatch `
    -Description "ReXGlue migration scanner"

Apply-GitPatch `
    -Repository $SdkPath `
    -PatchPath $SdkOverlappingModulesPatch `
    -Description "ReXGlue overlapping module codegen"

Apply-GitPatch `
    -Repository $SdkPath `
    -PatchPath $SdkConditionalCtrPatch `
    -Description "ReXGlue conditional CTR and executable section handling"

Apply-GitPatch `
    -Repository $SdkPath `
    -PatchPath $SdkDynamicModuleUnloadPatch `
    -Description "ReXGlue dynamic module unload"

Apply-GitPatch `
    -Repository $SdkPath `
    -PatchPath $SdkGuestThreadCallbackPatch `
    -Description "ReXGlue guest-thread callback"

$moduleLines = & git -C $SdkPath config -f .gitmodules --get-regexp "^submodule\..*\.path$"
if ($LASTEXITCODE -ne 0) {
    throw "Unable to read ReXGlue submodule paths."
}

$otherModules = @(
    $moduleLines |
        ForEach-Object { ($_ -split "\s+", 2)[1] } |
        Where-Object { $_ -ne $ImGuiRelativePath }
)

$updateArguments = @(
    "-C", $SdkPath,
    "submodule", "update", "--init", "--recursive",
    "--jobs", $Jobs.ToString(), "--"
) + $otherModules
Invoke-Git $updateArguments

if (-not (Test-Path -LiteralPath (Join-Path $ImGuiPath ".git"))) {
    if (Test-Path -LiteralPath $ImGuiPath) {
        $entries = @(Get-ChildItem -LiteralPath $ImGuiPath -Force)
        if ($entries.Count -ne 0) {
            throw "Cannot initialize ImGui in non-empty directory: $ImGuiPath"
        }
    }

    Invoke-Git @(
        "clone",
        "https://github.com/ocornut/imgui.git",
        $ImGuiPath
    )
    Invoke-Git @(
        "-C", $SdkPath,
        "submodule", "absorbgitdirs", "--",
        $ImGuiRelativePath
    )
}

Invoke-Git @(
    "-C", $ImGuiPath,
    "fetch", "origin", "docking"
)
Invoke-Git @(
    "-C", $ImGuiPath,
    "checkout", "--detach",
    $ImGuiFallbackCommit
)

Apply-GitPatch `
    -Repository $ImGuiPath `
    -PatchPath $ImGuiPatch `
    -Description "ReXGlue ImGui compatibility"

Write-Host "ReXGlue SDK dependencies are initialized."
