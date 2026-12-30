<#
.SYNOPSIS
Installs the official ReXGlue SDK that the project in official/ is built with.

.DESCRIPTION
Downloads the prebuilt SDK release, checks it against the known checksum and
extracts it to third_party/rexglue-official. The SDK in third_party/rexglue-sdk
is another one and is not touched.

.PARAMETER Platform
win-amd64 or linux-amd64. The default is the system this runs on.

.PARAMETER Archive
Uses this copy of the release instead of downloading it.
#>
[CmdletBinding()]
param(
    [ValidateSet("win-amd64", "linux-amd64")]
    [string]$Platform = $(if ($env:OS -eq "Windows_NT") { "win-amd64" } else { "linux-amd64" }),

    [string]$Archive
)

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"
$ProgressPreference = "SilentlyContinue"

$Version = "0.16.1"
$Checksums = @{
    "win-amd64" = "f836f889e7d566bf5930a5902f7a863b820a2bba1e056a3199c490fda673cd38"
    "linux-amd64" = "6fd1ba0218ddcf4e086451ec32d7d0d17603aa5baea34a7e578865ee88e0db14"
}

$RepoRoot = [System.IO.Path]::GetFullPath((Join-Path $PSScriptRoot ".."))
$InstallRoot = Join-Path (Join-Path $RepoRoot "third_party") "rexglue-official"
$SdkPath = Join-Path $InstallRoot $Platform
$Marker = Join-Path $SdkPath ".installed-version"

if ((Test-Path -LiteralPath $Marker) -and
    ((Get-Content -LiteralPath $Marker -Raw).Trim() -eq $Version)) {
    Write-Host "ReXGlue SDK $Version is already in $SdkPath."
    return
}
if (Test-Path -LiteralPath $SdkPath) {
    throw "$SdkPath is another version or incomplete. Delete it and run this script again."
}

New-Item -ItemType Directory -Force -Path $InstallRoot | Out-Null
$Temporary = Join-Path $InstallRoot "$Platform.partial"
if (Test-Path -LiteralPath $Temporary) {
    Remove-Item -LiteralPath $Temporary -Recurse -Force
}
New-Item -ItemType Directory -Path $Temporary | Out-Null

try {
    if (-not $Archive) {
        $Name = "rexglue-sdk-$Version-$Platform.zip"
        $Archive = Join-Path $Temporary $Name
        Write-Host "Downloading $Name..."
        Invoke-WebRequest -UseBasicParsing -OutFile $Archive `
            -Uri "https://github.com/rexglue/rexglue-sdk/releases/download/v$Version/$Name"
    }
    $Archive = (Resolve-Path -LiteralPath $Archive).ProviderPath
    $Checksum = (Get-FileHash -LiteralPath $Archive -Algorithm SHA256).Hash
    if ($Checksum -ne $Checksums[$Platform]) {
        throw "$Archive is not the release of ReXGlue SDK $Version for $Platform. Its SHA-256 is $Checksum."
    }

    $Extracted = Join-Path $Temporary "sdk"
    # Unlike Expand-Archive, this keeps programs executable on Linux.
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    [System.IO.Compression.ZipFile]::ExtractToDirectory($Archive, $Extracted)
    # The release has everything in one folder.
    $Content = @(Get-ChildItem -LiteralPath $Extracted -Force)
    if ($Content.Count -eq 1 -and $Content[0].PSIsContainer) {
        $Extracted = $Content[0].FullName
    }
    if (-not (Test-Path -LiteralPath (Join-Path $Extracted "include"))) {
        throw "The release does not have the expected folders."
    }
    Set-Content -LiteralPath (Join-Path $Extracted ".installed-version") -Value $Version
    Move-Item -LiteralPath $Extracted -Destination $SdkPath
} finally {
    Remove-Item -LiteralPath $Temporary -Recurse -Force -ErrorAction SilentlyContinue
}
Write-Host "Installed ReXGlue SDK $Version in $SdkPath."
