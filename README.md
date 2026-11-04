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

Start the player-facing launcher:

```powershell
.\Start-Launcher.bat
```

The batch file starts
`.\out\build\win-amd64-debug\bfbc2_launcher.exe`. Choose the extracted game
folder containing `Default.xex`, configure the General, Graphics, and Input &
Audio tabs, and select **Launch Game**. Settings are saved in
`bfbc2_recomp.toml` beside the executable. The Graphics tab includes backend,
resolution, render scale, texture filtering, post-process AA, native guest 2x
MSAA, local texture overrides, fullscreen/display, vertical sync, and FPS
counter controls.

The Developer tab provides one-shot Normal frontend, Skip Splash, and direct
`SP_01` through `SP_04` launches. It can skip supported `SP_02`/`SP_04`
mission intros, force a window, or enable native-renderer diagnostic modes.
Developer choices are not saved. Direct-map settings are overlaid in memory
without changing `game\XenonGameSettings.cfg`.

The launcher uses a menu-enabled, in-memory copy of `XenonGameSettings.cfg`.
It removes any test-level overrides from that copy without changing the
original file. It also enables fast resolve readback, which is required for
SP_01's rendered scene rather than only its text and HUD overlays.

Press **Escape** while the game is running to open the in-game settings menu.
It exposes only settings verified safe to change live, applies them
immediately, and saves them automatically. Gameplay input is suppressed while
the menu owns keyboard or mouse input, but the game simulation does not pause.
See [Launcher and in-game settings](docs/Implementation/LauncherAndRuntimeSettings.md)
for the complete startup/runtime split.

Focus the game window and press Enter at the title screen. Mouse capture uses
native relative motion on Win32 and SDL and releases automatically when the
window loses focus or a host overlay takes input. Mouse-and-keyboard mode and
capture are enabled by default in the launcher and by both campaign test
scripts.

Default mouse-and-keyboard controls:

| Input | Xbox control | Typical BFBC2 action |
| --- | --- | --- |
| W / A / S / D | Left stick | Move |
| Mouse | Right stick | Look |
| Left mouse | Right trigger | Fire |
| Right mouse | Left trigger | Aim |
| Space | A | Jump / select |
| C | B | Crouch / back |
| E | X | Interact / reload |
| F | Y | Switch weapon |
| Q / R | Left / right shoulder | Class-specific shoulder actions |
| Shift | Left-stick click | Sprint |
| Middle mouse | Right-stick click | Melee |
| Arrow keys | D-pad | D-pad actions |
| Tab / Enter | Back / Start | Scoreboard / pause |

Use `--mnk_sensitivity=<value>` to tune look speed. Bindings are cvars such as
`--keybind_b=E,C` and accept comma-separated alternatives. Mouse button names
are `LMB`, `RMB`, `MMB`, `Mouse4`, and `Mouse5`.

For direct launches, automation, or troubleshooting, the equivalent normal
flow is:

```powershell
.\out\build\win-amd64-debug\bfbc2_recomp.exe `
  --game_data_root="$PWD\game" `
  --normal_frontend_settings `
  --readback_resolve=fast `
  --mnk_mode `
  --mnk_capture_mouse
```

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
- [Launcher and in-game settings](docs/Implementation/LauncherAndRuntimeSettings.md)
- [Local PC texture overrides](docs/Implementation/TextureOverrides.md)
- [ReGPU feasibility and integration plan](docs/Implementation/ReGPUPlan.md)
- [Known issues](docs/Implementation/KnownIssues.md)
- [Architecture](docs/Architecture.md) | [Rendering](docs/Rendering.md) |
  [File formats](docs/FileFormats.md) | [Networking](docs/Networking.md)
- [Upstream SDK notes](docs/UpstreamNotes.md) |
  [Recompilation project survey](docs/RecompProjects.md)
