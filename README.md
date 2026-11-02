# Battlefield: Bad Company 2 Recomp

An experimental native recompilation of the Xbox 360 version of Battlefield:
Bad Company 2, built with the ReXGlue runtime and native-rendering interfaces
used by [Skate 3 Recomp](https://github.com/mchughalex/skate3recomp).

This repository contains no game code or assets. You must provide your own
legally obtained disc image. Extracted assets and generated recompilation output
are intentionally ignored by Git.

## Status

The project is in early runtime bring-up. The title screen renders, and campaign
missions reach rendered, controllable gameplay. Rendering currently uses
ReXGlue's emulated Xenos pipeline; a Frostbite-specific native renderer is
planned. Gameplay and rendering are not yet complete.

## Known gameplay issues

A mission-2 squad-movement fix needs broader validation. Intermittent rendering
defects and test-window shutdown errors remain; see
[Known issues and investigations](docs/Implementation/KnownIssues.md).

## Supported disc

The initial analysis is pinned to this Xbox 360 revision:

| Property | Value |
| --- | --- |
| Title | Battlefield: Bad Company 2 (USA, Korea) (En,Fr) |
| Image size | `7,838,695,424` bytes |
| SHA-256 | `A35879C8EB1AAEB3AB30EA9EDDB2966287DB7BD264F93E33C667093346A99FA2` |

Other revisions require separate function maps and validation.

## Prerequisites

- Git
- CMake 3.25 or newer
- Ninja
- Clang 18 or newer
- Visual Studio 2022 C++ build tools on Windows
- [`extract-xiso`](https://github.com/XboxDev/extract-xiso)

## Setup

**Known setup limitation:** SDK initialization currently has patch conflicts.
See [SDK setup limitations](docs/Implementation/SdkSetup.md#known-setup-limitation);
do not reset an existing dirty SDK to work around them.

Initialize the pinned SDK and all of its dependencies:

```powershell
.\scripts\Initialize-Sdk.ps1
```

Extract the supported image into the ignored `game` directory:

```powershell
.\scripts\Extract-Game.ps1 `
  -IsoPath '.\Battlefield - Bad Company 2 (USA, Korea) (En,Fr).iso' `
  -ExtractXisoPath 'C:\path\to\extract-xiso.exe'
```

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
binary.

## Running

Launch the normal Default -> Splash -> Game flow:

```powershell
.\out\build\win-amd64-debug\bfbc2_recomp.exe `
  --game_data_root="$PWD\game" `
  --mnk_mode
```

Focus the game window and press Enter at the title screen. Keyboard controller
mapping is disabled unless `--mnk_mode` is present.

For the repeatable mission-2 campaign test, use:

```powershell
.\scripts\Start-GameplayTest.ps1 -Level SP_02
```

This starts windowed, uses an isolated settings snapshot, and automatically
skips the recognized mission-2 intro. See [Gameplay testing](docs/Implementation/Testing.md)
for other launch and diagnostic options.

For a higher-resolution comparison:

```powershell
.\scripts\Start-GameplayTest.ps1 -Level SP_02 -GpuBackend d3d12 `
  -ResolutionScale 3 -HighDpiAware -DisableTextureOverrides -TimeoutSeconds 1800
```

Three-times scaling is nominally 4K for a 1280x720 guest target; actual target
sizes and backend limits vary. `-HighDpiAware` is an optional Windows
presentation experiment. See [Graphics settings](docs/Implementation/GraphicsSettings.md)
for comparisons, filtering, and display-mode caveats.

## Optional PC texture overrides

An experimental D3D12 pilot can replace selected Xbox textures with
higher-resolution textures from your own PC installation. Locally generated
packs are discovered in `mods\textures` under the runtime user-data directory;
Vulkan uses the original textures. Pass `--no-texture_overrides`, or
`-DisableTextureOverrides` to the test launcher, to disable the feature.
See [Local PC texture overrides](docs/Implementation/TextureOverrides.md)
for preparation, supported assets, and limitations.

## Focused regression tests

See [Focused regression tests](docs/Implementation/Testing.md#focused-regression-tests)
for build and test commands.

## Bring-up order

See the [bring-up order](docs/Implementation/Testing.md#bring-up-order).

## Documentation

- [Known issues and investigations](docs/Implementation/KnownIssues.md)
- [SDK initialization and setup limitations](docs/Implementation/SdkSetup.md)
- [Gameplay and regression testing](docs/Implementation/Testing.md)
- [Graphics settings and resolution scaling](docs/Implementation/GraphicsSettings.md)
- [Local PC texture overrides](docs/Implementation/TextureOverrides.md)
- [Architecture](docs/Architecture.md)
- [File formats and Blender importer roadmap](docs/FileFormats.md)
- [Networking](docs/Networking.md)
- [Rendering](docs/Rendering.md)
- [Upstream SDK graphics notes](docs/UpstreamNotes.md)
- [Xbox 360 recompilation project survey](docs/RecompProjects.md)
