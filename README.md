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
- Campaign missions now reach rendered, controllable gameplay. A fix for
  stalled friendly squad movement has been validated at the opening of mission
  2; other mission sequences remain to be tested.
- The initial renderer path uses ReXGlue's Xenos emulation as a correctness
  reference.
- A Frostbite-specific native renderer will target ReXGlue's
  `NativeGuestOutputRenderer` and `nrhi` interfaces. The project directly
  adopts Skate's shared ReXGlue infrastructure and validation patterns while
  implementing Frostbite scene extraction and materials for BFBC2.

The build is suitable for focused campaign diagnostics, but gameplay and
rendering are not yet complete.

## Known gameplay issues

### Friendly squad movement

Previously, friendly AI could shoot and follow some scripted waypoints but
would otherwise stall. Mission 2 reproduced the problem at its opening
`Follow squad` objective. The squad received nonempty formation routes, but
navigation could not resolve the graph points needed to follow them.

The graph loader receives the radius as a byte-swapped float whose intermediate
representation is a subnormal. The SDK's scalar flush-to-zero mode erased
those bits before the byte swap, reducing all five relevant graph search radii
from 15.0 to zero. The SDK patch now preserves scalar subnormals by default.

In a traced windowed mission-2 run with the fix, the five original graphs and
one subsequently loaded graph all received radius 15.0, and valid navigation
indices were observed for all three squad members. Independent position
samples over 60-62 seconds showed net displacements of approximately 49-52
game units; the user also observed the squad move. A second run with only the
position sampler, without the navigation probes, reproduced approximately
49-52 units of advance over 30-32 seconds. Later mission sequences still need
validation. No AI behavior or navigation state is forced.

An A/B run with the legacy scalar-flush option restored all five initial
search radii to zero. No recorded search resolved both indices, and over
42-44 seconds two members remained stationary while the third moved about
4.3 units.

The earlier stall also reproduced with mouse-and-keyboard mode disabled and
with synchronous GPU memexport readback. A bounded GPU-write trace found no
overlap with monitored formation data across approximately 363,000
notifications, with one skipped event; it did not cover all memory ranges.
Changing local pathfinding, disabling server jobs, and experimenting with bad
goal rejection, trace-line fallback, and search radii did not restore movement.

### Intermittent mission 2 rendering defects

During mission 2 testing, the weapon has sometimes disappeared, including a run
where only its scope remained visible. The user also reports the left side of
the screen sometimes turning black while the HUD remains visible. The cause is
unknown; a connection to the AI movement problem is possible but unproven.
In a windowed run after the FPSCR thread-initialization fix, two captures 35
seconds apart reproduced the black viewport and missing weapon body while the
squad moved. A preceding comparison run showed the weapon and scenery. These
isolated runs do not establish whether the fix affected the intermittent
rendering defects; see [handoff.md](./handoff.md) for the comparison.

### Test-window shutdown

Some normal test-window closes log a D3D12 indirect-ringbuffer error or trigger
the shutdown watchdog. The launcher can report exit code 0 after the watchdog,
so a zero exit alone does not establish a clean shutdown. A connection to the
gameplay or rendering defects has not been established.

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
codegen, dynamic-module, guest-thread callback, and precise scalar
floating-point patches.

**Known setup limitation:** A clean SDK patch sequence currently fails on an
overlapping VFS patch after applying the scalar patch. In the existing dirty
SDK, the handle-table patch also fails both forward and reverse checks, so
rerunning the initializer can stop there. These issues are independent of the
FPSCR change; do not reset an existing dirty SDK to work around them. See
[handoff.md](./handoff.md) for the checks performed.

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

For the repeatable mission-2 campaign test, use:

```powershell
.\scripts\Start-GameplayTest.ps1 -Level SP_02
```

The launcher:

- Copies any existing `game\XenonGameSettings.cfg` into an isolated test
  snapshot, adjusts its level and menu settings, and leaves the original intact.
- Starts in a window and skips the recognized mission-2 opening once using
  Xbox Back/View. Later cutscenes and movies are not disabled by the test.
- Enables `--skip_splash` and `--auto_start_campaign`.
- Preserves scalar floating-point subnormals, independently of saved runtime
  configuration.
- Runs the emulated renderer at native scale with 30 FPS pacing and presenter
  cadence logging.
- Waits for the game process and removes only its own unchanged snapshot.

The automatic skip is verified only for `SP_02`. Other levels, including the
default `SP_01`, retain their intros and produce a warning. Use `-KeepIntro` to
preserve the mission-2 intro, or `-TraceIntro` to log cutscene/input events. The
launcher preserves any movie or cutscene disabling already present in the
original settings and warns about it. A busy synthetic-input queue or an
unconfirmed skip is reported in the run log rather than retried indefinitely.

Close the game normally to let the launcher complete; its default timeout is
300 seconds.

For a mission-2 friendly-squad diagnostic run, omit the mouse-and-keyboard
driver and trace the local profile and squad movement:

```powershell
.\scripts\Start-GameplayTest.ps1 `
  -Level SP_02 `
  -DisableMnkMode `
  -TraceUserProfile `
  -TraceFriendlyOrders
```

`-DisableMnkMode` explicitly passes CLI11's negated boolean form,
`--no-mnk_mode`, so configuration cannot silently re-enable it. A connected
controller is needed for manual gameplay input; the automatic opening skip was
also verified with mouse-and-keyboard mode disabled. The trace switches are
opt-in and leave normal runs unchanged. The formation position sampler reads
guest memory periodically from another thread, so individual samples may be
torn. Some additional navigation probes invoke guest functions on copied
contexts and may still write guest memory.

To sample squad movement without the additional navigation probes, use
`-TraceFriendlyPositions` instead of `-TraceFriendlyOrders`.

The default runtime mode preserves scalar PPC subnormals on initialized guest
threads; VMX flushing on those threads is unchanged. For comparative testing
only, `-FlushScalarDenormals` restores the SDK's faster scalar flush-to-zero
mode and warns because it reproduces the mission-2 navigation radius
corruption. A normal executable launch can select the same legacy mode with
`--ppc_scalar_flush_denormals=true`. Preserving subnormals may affect audio or
CPU performance; that tradeoff has not yet been measured for BFBC2.

The SDK patch also initializes FPSCR before startup APCs and prepares guest
contexts for callbacks on `XHostThread` workers, including audio and graphics
workers. It restores the native host control state before the host function
starts; it does not add save/restore around every guest callback. The graphics
defects still reproduced after this change, and their cause remains unknown.

## Focused regression tests

```powershell
cmake --build --preset win-amd64-debug --target bfbc2_ppc_fpscr_test bfbc2_thread_fpscr_test
.\out\build\win-amd64-debug\bfbc2_ppc_fpscr_test.exe
.\out\build\win-amd64-debug\bfbc2_thread_fpscr_test.exe --no-ppc_scalar_flush_denormals
.\out\build\win-amd64-debug\bfbc2_thread_fpscr_test.exe --ppc_scalar_flush_denormals=true
Invoke-Pester .\tests\Start-GameplayTest.Tests.ps1
```

The floating-point tests cover the graph-radius bit pattern, scalar and VMX
policies, startup APCs, guest-thread startup, ordinary and interrupt callbacks,
native host control-state preservation, and the restart-only scalar setting.
Run the thread test in both modes as separate processes.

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
