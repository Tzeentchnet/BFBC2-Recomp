# Battlefield: Bad Company 2 Recomp

An experimental native recompilation of the Xbox 360 version of Battlefield:
Bad Company 2, built with the ReXGlue runtime and native-rendering interfaces
used by [Skate 3 Recomp](https://github.com/mchughalex/skate3recomp).

This repository contains no game code or assets. You must provide your own
legally obtained disc image. Extracted assets and generated recompilation output
are intentionally ignored by Git.

## Status

The project is in early runtime bring-up:

- ReXGlue is pinned to Skate 3 Recomp's SDK fork and revision.
- The native host runs the original `Default.xex` launcher. It loads
  `Splash.xex` and then replaces it with `Game.xex`, matching the game's
  original three-XEX flow.
- The BFBC2 title screen renders and accepts Start input. The runtime can
  unload Splash, register Game at the same preferred image base, and enter
  Game's current initialization path.
- The `--skip_splash --auto_start_campaign` test path passes Game's early
  Lua/CRT bootstrap and invokes the stock single-player startup routine on the
  main guest thread. Frostbite creates its server-load and read-ahead workers,
  proving that campaign loading begins.
- Campaign missions now reach rendered, controllable gameplay. The primary
  gameplay blocker is that friendly squad members do not execute expected
  mission movement.
- The initial renderer path uses ReXGlue's Xenos emulation as a correctness
  reference.
- A Frostbite-specific native renderer will target ReXGlue's
  `NativeGuestOutputRenderer` and `nrhi` interfaces. The project directly
  adopts Skate's shared ReXGlue infrastructure and validation patterns while
  implementing Frostbite scene extraction and materials for BFBC2.

The build is suitable for focused campaign diagnostics, but gameplay and
rendering are not yet complete.

## Known gameplay issues

### Friendly squad members do not advance

Friendly AI can acquire and shoot enemies, and enemy AI moves normally.
Friendly movement also works when a mission supplies a scripted waypoint, but
the squad otherwise stands still. Mission 2 reproduces the problem at its
opening `Follow squad` objective: the squad should lead the player along its
route but does not advance. The bug is therefore not specific to mission 1 or
its cliff sequence.

Targeted tracing has established:

- All three observed mission-2 friendly members resolve to follow mode 1.
- Mode 1 omits `FollowPlayerOrder`; modes 2 and 3 install it.
- The `OrderFollowPlayer` executor is never called.
- The local user reports signed-in state 1 and a successful nonzero XUID.
- The failure still reproduces with effective `mnk_mode=false`.

Because mission 2 instructs the player to follow the squad, the absence of
`FollowPlayerOrder` may be correct for that sequence and is not by itself the
root cause. The current trace target is the squad-led movement path, including
`SquadBehaviourMoveInFormation`, `OrderMoveTo`, and the scripted route order
that should start the advance.

The latest trace reached the following boundary:

- Two `SquadBehaviourMoveInFormation` objects are constructed during mission
  loading.
- No `OrderRandomWalk`, `OrderPatrol`, or `OrderMoveTo` executor call occurs
  during the opening objective.
- No formation member-update call was observed before the latest run ended in
  an unrelated D3D12 device-loss abort.
- The `OrderMoveTo` constructor at `0x83205A80` has a single direct caller at
  `0x8321C190`; this type-gated order factory is the next investigation point.

No AI behavior is currently forced or overridden; the added code is
diagnostic only.

Changing local pathfinding, disabling server jobs, and experimenting with bad
goal rejection, trace-line fallback, and nearest-point search radii did not
restore movement.

### First-person weapon rendering observation

In one controller-only mission-2 diagnostic run, the weapon disappeared while
its scope remained visible. This has not yet been reproduced independently and
is tracked separately from the friendly-order failure.

## Documentation

- [Architecture](docs/Architecture.md)
- [File formats and Blender importer roadmap](docs/FileFormats.md)
- [Networking](docs/Networking.md)
- [Rendering](docs/Rendering.md)
- [Xbox 360 recompilation project survey](docs/RecompProjects.md)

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

Initialize the pinned SDK and all of its dependencies:

```powershell
.\scripts\Initialize-Sdk.ps1
```

The Skate SDK currently references an ImGui docking commit that was removed by
an upstream history rewrite. The script uses a surviving docking revision from
the same snapshot date and reapplies the SDK's small font-rasterizer gamma patch
until the SDK fork updates its pin. It also applies BFBC2's reproducible
codegen, dynamic-module, and guest-thread callback patches.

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

For Game bring-up testing, bypass the title screen and make `Default.xex` load
`Game.xex` immediately:

```powershell
.\out\build\win-amd64-debug\bfbc2_recomp.exe `
  --game_data_root="$PWD\game" `
  --skip_splash
```

`--skip_splash` is a test option for the supported XEX revision. It retains the
original launcher and changes only its initial module path from Splash to Game.

For the repeatable campaign-loading test, use:

```powershell
.\scripts\Start-GameplayTest.ps1
```

The launcher:

- Refuses to overwrite an existing `game\XenonGameSettings.cfg`.
- Creates a temporary override that disables menu loading, movies, and
  cutscenes.
- Enables `--skip_splash` and `--auto_start_campaign`.
- Runs the emulated renderer at native scale with 30 FPS pacing and presenter
  cadence logging.
- Waits for the game process and removes only an unchanged override that it
  created.

Close the game normally to let the launcher complete. A pre-existing local
override must be moved or removed by its owner before using the script.

For the mission-2 friendly-squad diagnostic run, omit the mouse-and-keyboard
driver and trace the local profile plus the squad's `FollowPlayerOrder` mode:

```powershell
.\scripts\Start-GameplayTest.ps1 `
  -Level SP_02 `
  -DisableMnkMode `
  -TraceUserProfile `
  -TraceFriendlyOrders
```

`-DisableMnkMode` explicitly passes CLI11's negated boolean form,
`--no-mnk_mode`, so configuration cannot silently re-enable it, and requires a
controller for gameplay input. The trace switches are opt-in and leave normal
runs unchanged.

## Bring-up order

1. Resolve the remaining Game indirect-call targets in the stock
   single-player loading path.
2. Reach a rendered, controllable campaign frame with the emulated Xenos
   renderer and verify real gameplay cadence at 30 FPS.
3. Capture Frostbite render submission and asset state against the emulated
   reference.
4. Implement native scene, material, texture, and post-processing paths through
   ReXGlue's D3D12/Vulkan native RHI.
5. Retain live fallback to the emulated renderer until native parity is
   demonstrated across gameplay, menus, cinematics, and multiplayer UI.
