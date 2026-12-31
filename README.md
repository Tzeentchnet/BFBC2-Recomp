# Battlefield: Bad Company 2 Recomp

<a href="https://recomplauncher.com/game/bfbc2-recomp"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a>

A native PC recompilation of the Xbox 360 version of Battlefield: Bad
Company 2, built with the ReXGlue runtime and native-rendering interfaces
used by [Skate 3 Recomp](https://github.com/mchughalex/skate3recomp).

This repository contains no game code or assets. You must provide your own
legally obtained disc image. Extracted assets and generated recompilation output
are intentionally ignored by Git.

> [!TIP]
> **Playing with a controller or on a handheld such as the ROG Ally?**
>
> - **Controller menu:** hold **RB** and press **Start** to change settings while
>   you play. **A** chooses, **B** goes back, and **LB** and **RB** change the tab.
>   [All buttons](docs/SETTINGS.md#with-a-controller)
> - **Handheld preset:** press **Use handheld preset** on the Graphics tab of
>   `bfbc2_launcher.exe`. It chooses 1x render scale, automatic AMD FSR upscaling,
>   and fullscreen. In RecompLauncher, set Render scale to 1x and Upscaling to
>   automatic instead. It has not been tested on a handheld yet, so
>   [reports](https://github.com/Tzeentchnet/BFBC2-Recomp/issues) are welcome.
>   [More about handhelds](docs/SETTINGS.md#handheld-pcs)

## Play

You need:

- **Your own copy of the game:** the Xbox 360 disc for USA and Korea
  (`7,838,695,424` bytes), extracted to a folder that contains `default.xex`.
  [`extract-xiso`](https://github.com/XboxDev/extract-xiso) extracts a disc
  image: `extract-xiso.exe -x "your image.iso"`. Other versions of the game do
  not work.
- **Windows 10 or 11** (64-bit) and a graphics card with Direct3D 12 or Vulkan.
- The [Microsoft Visual C++ 2015-2022 runtime](https://aka.ms/vs/17/release/vc_redist.x64.exe).
- About 5.5 GB of free space, most of it for the extracted game.

Then install it in one of two ways:

- **With [RecompLauncher](https://recomplauncher.com/game/bfbc2-recomp):**
  install it there, pick your extracted game folder, and press **Play**.
- **On its own:** download the zip of the
  [latest release](https://github.com/Tzeentchnet/BFBC2-Recomp/releases/latest),
  unzip it anywhere, run `bfbc2_launcher.exe`, choose your game folder, and
  press **Launch Game**.

After that you can also start `bfbc2_recomp.exe` directly, for example
[from Steam or Armoury Crate](docs/Implementation/LauncherAndRuntimeSettings.md#start-without-the-launcher).

The first start shows a "Preparing shaders" screen, so that the game stutters
less while you play. This is on by default and works on Direct3D 12 with NVIDIA
and AMD cards. It takes about 25 seconds on the development PC (Ryzen 7 9800X3D,
RTX 5070) and longer on slower ones. Later starts skip it, unless you change the
render scale or update your graphics driver.

### Settings

Press **Escape** in the game, or hold **RB** and press **Start** on a controller,
to change settings while you play: language, upscaling with AMD FSR, field of
view, shadow distance, texture filtering, mouse and keyboard, and sound.
[In-game settings](docs/SETTINGS.md) explains each one with pictures. Resolution,
render scale, and the graphics API are in the launcher and need a restart.

The game runs at 30 frames per second, as on the console.

### Controls

A controller works as it does on the console. Mouse and keyboard are on by
default too:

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

You can change the keys under **Escape > Controls**. At the title screen, press
Enter.

### Saves, logs, and problems

- **Saves** are in `Documents\bfbc2_recomp`. With RecompLauncher they are in the
  game's data folder; use **Saves and data** on the game's page.
- **Logs** are in the `logs` folder beside the game. RecompLauncher has a
  **Logs** button.
- **Problems:** look at the
  [known issues](docs/Implementation/KnownIssues.md) first. Then
  [open an issue](https://github.com/Tzeentchnet/BFBC2-Recomp/issues), say what
  was on screen, and attach the newest log. It can contain your Windows user
  name in folder paths, so remove that first if you like.

## Status

The campaign is playable: multiple single-player levels have been played
through without issues.

- Rendering uses ReXGlue's emulated Xenos pipeline with D3D12 and Vulkan
  backends.
- Optional and experimental: the ReGPU renderer, higher draw resolutions,
  and local PC texture replacements (D3D12 only). The native static
  renderer is a default-off diagnostic, not a play mode.
- Not every level and setting combination has been tested. Going straight from
  the end of one mission into the next still needs testing. Remaining
  rough edges, such as errors when the game shuts down, are tracked in
  [Known issues and investigations](docs/Implementation/KnownIssues.md).

## Build from source

See the [setup guide](docs/Implementation/SdkSetup.md) for the prerequisites,
extraction, code generation, and Windows build steps.

Start the launcher of your debug build:

```powershell
.\Start-Launcher.bat
```

It starts `.\out\build\win-amd64-debug\bfbc2_launcher.exe` and saves its
settings in `bfbc2_recomp.toml` beside the executable. For a release build, run
`.\out\build\win-amd64-release\bfbc2_launcher.exe`.

The Developer tab provides one-shot Normal frontend, Skip Splash, and direct
`SP_01` through `SP_04` launches. It can skip supported `SP_02`/`SP_04`
mission intros, force a window, or enable native-renderer diagnostic modes.
Developer choices are not saved. Direct-map settings are overlaid in memory
without changing `game\XenonGameSettings.cfg`.

The launcher uses a menu-enabled, in-memory copy of `XenonGameSettings.cfg`.
It removes any test-level overrides from that copy without changing the
original file. It also enables fast resolve readback, which is required for
SP_01's rendered scene rather than only its text and HUD overlays.

See [Launcher and in-game settings](docs/Implementation/LauncherAndRuntimeSettings.md)
for which settings can change at start and while the game runs.

Use `--mnk_sensitivity=<value>` to tune look speed. Bindings are cvars such as
`--keybind_b=E,C` and accept comma-separated alternatives. Mouse button names
are `LMB`, `RMB`, `MMB`, `Mouse4`, and `Mouse5`.

For automation or troubleshooting, start the game directly. Without a saved
configuration, it needs the game folder:

```powershell
.\out\build\win-amd64-debug\bfbc2_recomp.exe `
  --game_data_root="$PWD\game" `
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

## Why the Xbox 360 version?

Bad Company 2 already shipped on PC, so why recompile the console release
instead?

1. **Portability.** Static recompilation turns the game's PowerPC code into
   portable C++ that runs on a host runtime. The PC release is a Windows
   x86 binary tied to Windows and Direct3D, and there is no source code to
   port it from. Going through the console version gives a path to other
   operating systems and CPU architectures.
2. **Native controller support.** The Xbox 360 version was designed around a
   gamepad: its menus, HUD, aiming and control tuning all assume one. A
   controller works as it did on the console, and mouse and keyboard are
   mapped on top.
3. **Existing frameworks did much of the heavy lifting.** ReXGlue provides
   the PowerPC recompiler, the Xbox 360 kernel and the Xenos GPU emulation.
   [Skate 3 Recomp](https://github.com/mchughalex/skate3recomp) provided
   the native-rendering interfaces. Nothing comparable exists for turning
   an x86 PC binary into a portable, modifiable codebase.

Further reasons:

- **A fixed hardware target.** Every Xbox 360 has the same CPU, GPU, memory
  layout and kernel interface, so the runtime matches one well-documented
  machine rather than many PC configurations.
- **A codebase you can change.** The recompiled output is ordinary C++ with
  hooks. Fixes, higher resolutions, texture replacements and new renderers
  are added as source changes and runtime settings, not by patching a
  shipped executable.

## Documentation

- [Setup and SDK initialization](docs/Implementation/SdkSetup.md)
- [Build on the official SDK](docs/Implementation/OfficialSdk.md) (in progress)
- [Gameplay and regression testing](docs/Implementation/Testing.md)
- [Graphics settings and resolution scaling](docs/Implementation/GraphicsSettings.md)
- [Upscaling with AMD FSR](docs/Implementation/Upscaling.md)
- [In-game settings](docs/SETTINGS.md), explained with pictures
- [Launcher and in-game settings](docs/Implementation/LauncherAndRuntimeSettings.md)
- [Local PC texture overrides](docs/Implementation/TextureOverrides.md)
- [Open work on upscaling and the optional renderers](TODO.md)
- [Known issues](docs/Implementation/KnownIssues.md)
- [Reverse-engineering notes](docs/Implementation/ResearchNotes.md)
- [Architecture](docs/Architecture.md) | [Rendering](docs/Rendering.md) |
  [File formats](docs/FileFormats.md) | [Networking](docs/Networking.md)
- [Upstream SDK notes](docs/UpstreamNotes.md) |
  [Recompilation project survey](docs/RecompProjects.md)
