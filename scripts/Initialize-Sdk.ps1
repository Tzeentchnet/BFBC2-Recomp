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
$SdlPath = Join-Path $SdkPath "thirdparty\sdl3"
$ImGuiFallbackCommit = "93bd4f0adb7bb9c18c397cdc3e7abbf5c4744dc1"
$ImGuiPatch = Join-Path $RepoRoot "patches\rexglue-imgui-rasterizer-gamma.patch"
$SdlMinizPatch = Join-Path $RepoRoot "patches\rexglue-sdl-miniz-apis.patch"
$SdlAudioPatch = Join-Path $RepoRoot "patches\rexglue-sdl-audio-device-migration.patch"

# Applied in this order. Later patches change lines that earlier ones added.
$SdkPatches = [ordered]@{
    "rexglue-migration-scan-exclusions.patch" = "ReXGlue migration scanner"
    "rexglue-overlapping-module-codegen.patch" = "ReXGlue overlapping module codegen"
    "rexglue-conditional-ctr-and-code-sections.patch" = "ReXGlue conditional CTR and executable section handling"
    "rexglue-dynamic-module-unload.patch" = "ReXGlue dynamic module unload"
    "rexglue-guest-thread-callback.patch" = "ReXGlue guest-thread callback"
    "rexglue-gameplay-diagnostics.patch" = "ReXGlue gameplay diagnostics"
    "rexglue-user-profile-trace.patch" = "ReXGlue user-profile trace"
    "rexglue-owned-synthetic-input.patch" = "ReXGlue owned synthetic input"
    "rexglue-precise-scalar-fpu.patch" = "ReXGlue precise scalar floating point"
    "rexglue-graphics-memory-and-readback.patch" = "ReXGlue graphics memory and readback synchronization"
    "rexglue-physical-protect-range-validation.patch" = "ReXGlue physical protection range validation"
    "rexglue-primary-ringbuffer-handoff.patch" = "ReXGlue primary ring-buffer module handoff"
    "rexglue-texture-overrides.patch" = "ReXGlue local texture overrides"
    "rexglue-handle-table-and-io-diagnostics.patch" = "ReXGlue handle-table round-robin allocation and I/O diagnostics"
    "rexglue-vfs-status-codes.patch" = "ReXGlue VFS status codes"
    "rexglue-vfs-longest-symbolic-link.patch" = "ReXGlue longest symbolic-link matching"
    "rexglue-vfs-full-path-symbolic-link.patch" = "ReXGlue full-path symbolic-link fallback"
    "rexglue-native-render-observers.patch" = "ReXGlue native-render frame and draw observers"
    "rexglue-vulkan-measurement-counters.patch" = "ReXGlue Vulkan measurement counters"
    "rexglue-synthetic-stick-input.patch" = "ReXGlue synthetic stick input"
    "rexglue-immediate-drawer-texture-release.patch" = "ReXGlue immediate drawer texture release"
    "rexglue-relative-mouse-input.patch" = "ReXGlue relative mouse input"
    "rexglue-runtime-settings-lifecycle.patch" = "ReXGlue runtime settings lifecycle and persistence"
    "rexglue-xcontent-trace.patch" = "ReXGlue XContent and storage-device trace"
    "rexglue-silent-audio-pacing.patch" = "ReXGlue silent audio driver frame pacing"
    "rexglue-synthetic-input-packet-numbers.patch" = "ReXGlue synthetic input packet numbers"
    "rexglue-graphics-system-abstraction.patch" = "ReXGlue graphics-system abstraction"
    "rexglue-memexport-census.patch" = "ReXGlue memory-export census"
    "rexglue-swap-timing.patch" = "ReXGlue swap timing observer"
    "rexglue-shader-storage-progress.patch" = "ReXGlue shader storage progress"
    "rexglue-xam-content-root-name.patch" = "ReXGlue saved-content root name copy"
    "rexglue-scene-upscaler.patch" = "ReXGlue scene upscaler"
    "rexglue-presenter-fsr1.patch" = "ReXGlue presenter FSR 1 without the FidelityFX SDK"
    "rexglue-vulkan-stencil-transfer.patch" = "ReXGlue Vulkan stencil transfer without stencil export"
    "rexglue-nvidia-bindful-cube-maps.patch" = "ReXGlue NVIDIA cube maps without bindless resources"
    "rexglue-fixed16-blending.patch" = "ReXGlue blending of 16-bit fixed-point render targets"
    "rexglue-tfetch2d-layers.patch" = "ReXGlue tfetch2D from layers of stacked textures"
    "rexglue-newest-resolve-readback.patch" = "ReXGlue delivery of the newest resolve readback"
    "rexglue-scene-upscaler-vulkan.patch" = "ReXGlue scene upscaler on Vulkan"
    "rexglue-audio-device-recovery.patch" = "ReXGlue recovery of lost audio devices"
    "rexglue-prevent-tearing.patch" = "ReXGlue presentation without tearing"
}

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

# An applied patch can fail both checks in Apply-GitPatch once a later one has
# changed its lines. Rebuild the series in a temporary index and return how many
# patches the working tree holds, or -1 if it matches no step of the series.
function Get-AppliedPatchCount {
    param(
        [string]$Repository,
        [string[]]$PatchPaths
    )

    $index = Join-Path ([System.IO.Path]::GetTempPath()) "rexglue-patches-$([guid]::NewGuid())"
    $previousIndex = $env:GIT_INDEX_FILE
    $previousErrorActionPreference = $ErrorActionPreference
    try {
        $ErrorActionPreference = "SilentlyContinue"
        $env:GIT_INDEX_FILE = $index
        & git -C $Repository read-tree HEAD 2>$null
        $trees = @(& git -C $Repository write-tree 2>$null)
        $files = @()
        foreach ($patchPath in $PatchPaths) {
            & git -C $Repository apply --cached --ignore-space-change $patchPath 2>$null
            if ($LASTEXITCODE -ne 0) {
                return -1
            }
            $trees += & git -C $Repository write-tree 2>$null
            $files += & git -C $Repository diff-tree -r --name-only $trees[-2] $trees[-1] 2>$null
        }

        $files = @($files | Sort-Object -Unique)
        & git -C $Repository read-tree HEAD 2>$null
        & git -C $Repository update-index --add --remove -- $files 2>$null
        if ($LASTEXITCODE -ne 0) {
            return -1
        }
        return [Array]::LastIndexOf($trees, (& git -C $Repository write-tree 2>$null))
    } finally {
        $ErrorActionPreference = $previousErrorActionPreference
        $env:GIT_INDEX_FILE = $previousIndex
        Remove-Item -LiteralPath $index -Force -ErrorAction SilentlyContinue
    }
}

# An interrupted checkout leaves a submodule at its commit without any files,
# which "git submodule update" takes for up to date. Nothing can be overwritten
# here because only the .git link exists.
function Restore-EmptyCheckout {
    param([string]$Path)

    $entries = @(Get-ChildItem -LiteralPath $Path -Force)
    if ($entries.Count -eq 1 -and $entries[0].Name -eq ".git") {
        Invoke-Git @("-C", $Path, "checkout", "--force", "--detach", "HEAD")
    }
}

function Get-RelativePath {
    param(
        [string]$From,
        [string]$To
    )

    Push-Location -LiteralPath $From
    try {
        return (Resolve-Path -LiteralPath $To -Relative).Replace("\", "/")
    } finally {
        Pop-Location
    }
}

Invoke-Git @(
    "-C", $RepoRoot,
    "submodule", "update", "--init", "--",
    "third_party/rexglue-sdk"
)

$patchPaths = @($SdkPatches.Keys | ForEach-Object { Join-Path $RepoRoot "patches\$_" })
$appliedPatches = Get-AppliedPatchCount -Repository $SdkPath -PatchPaths $patchPaths
for ($i = [Math]::Max($appliedPatches, 0); $i -lt $patchPaths.Count; $i++) {
    Apply-GitPatch `
        -Repository $SdkPath `
        -PatchPath $patchPaths[$i] `
        -Description $SdkPatches[$i]
}

$moduleLines = & git -C $SdkPath config -f .gitmodules --get-regexp "^submodule\..*\.path$"
if ($LASTEXITCODE -ne 0) {
    throw "Unable to read ReXGlue submodule paths."
}

$otherModules = @(
    $moduleLines |
        ForEach-Object { ($_ -split "\s+", 2)[1] } |
        Where-Object { $_ -ne $ImGuiRelativePath }
)

$checkedOutModules = @(& git -C $SdkPath submodule foreach --recursive --quiet 'echo $displaypath')
if ($LASTEXITCODE -ne 0) {
    throw "Unable to list the ReXGlue submodules."
}
foreach ($module in $checkedOutModules) {
    Restore-EmptyCheckout -Path (Join-Path $SdkPath $module)
}

$updateArguments = @(
    "-C", $SdkPath,
    "submodule", "update", "--init", "--recursive",
    "--jobs", $Jobs.ToString(), "--"
) + $otherModules
Invoke-Git $updateArguments

Apply-GitPatch `
    -Repository $SdlPath `
    -PatchPath $SdlMinizPatch `
    -Description "ReXGlue SDL miniz API opt-in"

Apply-GitPatch `
    -Repository $SdlPath `
    -PatchPath $SdlAudioPatch `
    -Description "ReXGlue SDL audio device migration"

if (-not (Test-Path -LiteralPath (Join-Path $ImGuiPath ".git"))) {
    if (Test-Path -LiteralPath $ImGuiPath) {
        $entries = @(Get-ChildItem -LiteralPath $ImGuiPath -Force)
        if ($entries.Count -ne 0) {
            throw "Cannot initialize ImGui in non-empty directory: $ImGuiPath"
        }
    }

    $sdkGitDir = & git -C $SdkPath rev-parse --absolute-git-dir
    $imGuiGitDir = Join-Path $sdkGitDir "modules/$ImGuiRelativePath"
    if (Test-Path -LiteralPath (Join-Path $imGuiGitDir "HEAD")) {
        # An earlier setup already stored the repository, so attach that one.
        New-Item -ItemType Directory -Path $ImGuiPath -Force | Out-Null
        Invoke-Git @(
            "--git-dir=$imGuiGitDir",
            "config", "core.worktree",
            (Get-RelativePath -From $imGuiGitDir -To $ImGuiPath)
        )
        Set-Content `
            -LiteralPath (Join-Path $ImGuiPath ".git") `
            -Value "gitdir: $(Get-RelativePath -From $ImGuiPath -To $imGuiGitDir)" `
            -Encoding ascii
        Restore-EmptyCheckout -Path $ImGuiPath
    } else {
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
