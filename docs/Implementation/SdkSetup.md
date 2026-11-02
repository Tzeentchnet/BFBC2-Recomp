# Setup and SDK initialization

The project pins ReXGlue to Skate 3 Recomp's SDK fork. The commands below use
PowerShell from the repository root and the Windows AMD64 debug preset.

## Known setup limitation

As of 2026-11-02, the complete SDK patch sequence applies cleanly to the
pinned `7eb0faf` base. The full-path VFS patch was regenerated to apply after
the longest-match patch. The resulting tree matches the previously validated
SDK commit; see
[SDK reproducibility](./NativeRenderingPlan.md#sdk-reproducibility).

Rerunning the initializer on an already initialized SDK is still not
idempotent. It checks each patch in isolation. The texture-override patch
modifies lines that the graphics memory and readback patch introduced, so the
graphics patch fails both forward and reverse checks against the final tree,
and the rerun stops there. Every other SDK patch reverse-checks cleanly, so
none would be applied twice. Do not reset an existing initialized SDK to work
around this. See [handoff.md](../../handoff.md) for earlier checks.

## Supported disc

The initial analysis is pinned to this Xbox 360 revision:

| Property | Value |
| --- | --- |
| Title | Battlefield: Bad Company 2 (USA, Korea) (En,Fr) |
| Image size | `7,838,695,424` bytes |
| SHA-256 | `A35879C8EB1AAEB3AB30EA9EDDB2966287DB7BD264F93E33C667093346A99FA2` |

You must provide your own legally obtained disc image. Other revisions require
separate function maps and validation.

## Prerequisites

- Git
- CMake 3.25 or newer
- Ninja
- Clang 18 or newer
- Visual Studio 2022 C++ build tools on Windows
- [`extract-xiso`](https://github.com/XboxDev/extract-xiso)

## Initialization

The [initializer](../../scripts/Initialize-Sdk.ps1) applies the project's
reproducible SDK patches, including codegen, dynamic-module, guest-thread
callback, precise scalar floating-point, and graphics changes.
The experimental texture-override patch follows the graphics memory and
readback patch in that sequence.

The Skate SDK currently references an ImGui docking commit that was removed by
an upstream history rewrite. The script uses a surviving docking revision from
the same snapshot date and reapplies the SDK's small font-rasterizer gamma patch
until the SDK fork updates its pin.

Initialize the pinned SDK and its dependencies:

```powershell
.\scripts\Initialize-Sdk.ps1
```

## Extract the disc

Extract the supported image into the ignored `game` directory:

```powershell
.\scripts\Extract-Game.ps1 `
  -IsoPath '.\Battlefield - Bad Company 2 (USA, Korea) (En,Fr).iso' `
  -ExtractXisoPath 'C:\path\to\extract-xiso.exe'
```

## Generate and build

Configure the project and run code generation:

```powershell
cmake --preset win-amd64-debug
cmake --build --preset win-amd64-debug --target bfbc2_recomp_codegen
```

Reconfigure after generation so CMake discovers the emitted source lists, then
build:

```powershell
cmake --preset win-amd64-debug
cmake --build --preset win-amd64-debug
```

Generated C++ remains local because it is derived from the user-supplied game
binary. See the [README](../../README.md#running) for launch instructions.

See [Upstream notes](../UpstreamNotes.md) for the graphics patch's proposed
submission boundaries and upstream coordination.
