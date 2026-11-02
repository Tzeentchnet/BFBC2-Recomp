# Battlefield: Bad Company 2 Recomp

An experimental native recompilation of the Xbox 360 version of Battlefield:
Bad Company 2, built with the ReXGlue runtime and native-rendering interfaces
used by [Skate 3 Recomp](https://github.com/mchughalex/skate3recomp).

This repository contains no game code or assets. You must provide your own
legally obtained disc image. Extracted assets and generated recompilation output
are intentionally ignored by Git.

## Status

The project is in early runtime bring-up and is not yet a complete game.

- The title screen and controllable gameplay in SP_01 and the SP_02 opening
  have been reached.
- A squad-movement fix restored observed movement in the SP_02 opening;
  later mission sequences need further validation.
- Rendering normally uses ReXGlue's emulated Xenos pipeline with D3D12 and
  Vulkan backends. A default-off D3D12 diagnostic renderer now reconstructs
  an initial SP_02 rigid-static slice with depth and diffuse textures while
  preserving the full emulated draw stream.
- Higher draw resolutions and local PC texture replacements are experimental.
  Texture overrides currently require D3D12, and larger graphics workloads
  need further memory and stability testing.

Intermittent rendering defects and shutdown errors remain. See
[Known issues and investigations](docs/Implementation/KnownIssues.md).

## Setup

See the [setup guide](docs/Implementation/SdkSetup.md) for the supported disc,
prerequisites, extraction, code generation, and Windows build steps.

**Known setup limitation:** SDK initialization has patch conflicts, including
on clean checkouts. Read the
[setup limitation](docs/Implementation/SdkSetup.md#known-setup-limitation)
before running the initializer; do not reset an existing dirty SDK to work
around it.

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

To run the incomplete native static-rendering diagnostic:

```powershell
.\scripts\Start-NativeRenderingTest.ps1 -TimeoutSeconds 100
```

This mode is for renderer bring-up, not normal play or performance claims.

## Documentation

- [Setup and SDK initialization](docs/Implementation/SdkSetup.md)
- [Gameplay and regression testing](docs/Implementation/Testing.md)
- [Graphics settings and resolution scaling](docs/Implementation/GraphicsSettings.md)
- [Local PC texture overrides](docs/Implementation/TextureOverrides.md)
- [Known issues](docs/Implementation/KnownIssues.md)
- [Architecture](docs/Architecture.md) | [Rendering](docs/Rendering.md) |
  [File formats](docs/FileFormats.md) | [Networking](docs/Networking.md)
- [Upstream SDK notes](docs/UpstreamNotes.md) |
  [Recompilation project survey](docs/RecompProjects.md)
