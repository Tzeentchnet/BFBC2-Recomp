# Known issues and investigations

Last updated: 2026-12-31

This page records current issues and fixes that still need broader validation.
See [Testing](./Testing.md) for reproduction and regression-test options.

## Shared packages loaded twice (fixed)

Found and fixed 2026-12-30. After a normal start of v0.2.2 or older, the game had
only 6 to 15 MiB of its 512 MiB left in SP_01. In
[issue #3](https://github.com/Tzeentchnet/BFBC2-Recomp/issues/3), a player's log
shows 1,343 allocations that failed in that mission.

The packages of a level are combined with the ones that levels share, such as
`sp_common` (see [File formats](../FileFormats.md#package-manifest-and-loose-files)).
`Splash.xex` reads `package.mft`, and the game then does this itself. The port also
gave it packages that were already merged. Those no longer have the list of shared
resources that the level does not use, so the game loaded these as well.

The port now merges packages only when Splash is skipped, because the game does not
know `package.mft` then. Free memory 45 to 70 seconds after a start through Splash:

| Mission | Before the fix | After the fix |
| --- | --- | --- |
| SP_01, New Campaign in the menu | 11 MiB | 163 MiB |
| SP_02 | 61 MiB | 155 MiB |
| SP_03 | 97 MiB | 167 MiB |
| SP_04 | 85 MiB | 154 MiB |

New Campaign up to the first saved checkpoint, Resume Campaign, French speech, and
the menu without Splash were tested with the fix. In 30 minutes of SP_01, played from
the jungle into the daylight part, no allocation failed.

When memory runs out, the game's main allocator tries smaller sizes and then virtual
memory, so a failed allocation in the log is often harmless. The small-block allocator
`sub_82B7DD18` does not check its result. Issue #1 is a crash in SP_01 with v0.1.0,
which had this defect too, but a connection has not been shown.

Tests that start a mission directly skip Splash and never had the defect. Use the
menu, or a start through Splash, to test memory use.

## Crash when the next mission loads (only without Splash, fixed)

Found and fixed 2026-12-29, corrected 2026-12-30. Without Splash, a level other than
the prepared one crashes with `0xC0000005`, because its packages lack the shared data.
The releases up to v0.2.0 prepared one level at each start. All levels are now
prepared when Splash is skipped.

| SP_02 | Result |
| --- | --- |
| Without Splash, prepared for SP_01, before the fix | Crash after 12 seconds |
| Without Splash, prepared for SP_01, after the fix | Runs |
| Through Splash, v0.2.0, prepared for SP_01 | Runs |

This page and the notes of v0.2.1 and v0.2.2 said that a campaign played from the menu
crashes there too. That was wrong: it had been tested only without Splash. In v0.2.1
and v0.2.2 the change made the [memory problem](#shared-packages-loaded-twice-fixed)
affect every mission instead of only SP_01.

[`bfbc2_package_plan_test`](./Testing.md#focused-regression-tests) compares the merged
packages in memory with the ones on disk byte by byte.

Still to check: a transition in play from the end of one mission into the next.

## Functions missing from the player build (fixed)

Found and fixed 2026-12-30. The releases up to v0.2.0 lack 24 small functions of
`Game.xex` and 39 of `Splash.xex`. The game calls them only through tables or as
callbacks, so code generation with the current SDK did not see them. If the game
calls one, those releases stop with `Missing function 0x...` in the log and exit
code 3.

None of the run logs kept on the development PC shows that, and it is not known
which situations use these functions. Missions 1 to 4 did not call any of the 24
in the first 100 seconds. The build on the official SDK always had them.

See [Functions that code generation missed](./ResearchNotes.md#functions-that-code-generation-missed)
for the search.

## Friendly squad movement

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
The goal rejection, trace-line, and search radius lines had nothing to change:
`RejectBadGoals`, `UseTraceLineFallback`, `FindNearestSearchRadius`, and
`FindNearestDistMax` are not settings in `Game.xex`. They belong to
`NavigationConstantData`, which the game loads from `AI/Settings.dbx`. A test in
SP_02 on 2026-12-29 confirmed it: with these `Order.` lines, with other values,
and without the lines, the game kept the same four values (bad goal rejection and
trace-line fallback on, search radius 50, maximum distance 5).

## Intermittent mission 2 rendering defects

Mission 2 sometimes showed black viewport regions, a missing first-person weapon
body, and a corrupted XM8 collectible image. The project owner also reported
transparency and overall image-quality problems. A corrupted collectible and an
intact weapon, or an intact collectible and a missing weapon, were observed
separately. The causes and any connection to the AI issue are not established.

**Status on 2026-12-30:** the project owner has not seen the corrupted collectible
or the missing weapon since the fixes of version 0.3.0 and later. Which fix removed
them is not known, and both came and went before, so report them if they return.
There is no such report about the black viewport regions, which stay open.

Weapons and characters that are always missing on Vulkan were a separate defect:
see [Missing models on Vulkan](#missing-models-on-vulkan-fixed).

The current SDK patch fixes several independently verified shared-memory,
physical-alias watch, texture invalidation, vertex-buffer residency, resolve
readback, and fence defects. The corrupted collectible reproduced with an
earlier texture-watch fix, and an untraced run with the revised implementation
still had a missing weapon body. Two later untraced opening runs after the
physical-alias fix showed an intact collectible and visible weapon, but this
limited sampling does not establish a visual fix.

In a separate mission-2 comparison, disabling bindless D3D12 resources showed
magenta and green first-person weapon artifacts even with texture overrides
disabled. The corresponding default-bindless baseline did not show those
colors in the sampled frames. See
[Pink textures without bindless resources](#pink-textures-without-bindless-resources-fixed).

See [Rendering](../Rendering.md#mission-2-rendering-investigation) for the
investigation and test limitations, and [Upstream notes](../UpstreamNotes.md)
for possible SDK submissions.

## Missing models on Vulkan (fixed)

Until 2026-12-30, characters, helicopters, first-person weapons and the backgrounds
of the HUD were missing on Vulkan with graphics cards whose driver lacks
`VK_EXT_shader_stencil_export`, NVIDIA's among them. AMD's driver has it and
was not affected.

Without the extension, ReXGlue copies the stencil between render targets one bit at
a time. The shader for it read the stencil but tested a value that was never set, so
every bit was written and the stencil was 255 everywhere. All draws that test the
stencil then failed.
[rexglue-vulkan-stencil-transfer.patch](../../patches/rexglue-vulkan-stencil-transfer.patch)
tests the value. On an RTX 5070, the openings of SP_01 to SP_04 are now complete, and
SP_02 and SP_04 look the same as on D3D12.

## Blue and black patches in snow and smoke (fixed)

Until 2026-12-30, on D3D12 and Vulkan, bright mountains and clouds in SP_02 turned
blue or black for up to a second when a gust of snow passed in front of them. It
came at random. In 45 seconds at the start of SP_02 it was usually there at 2x and
3x render scale, and rarely and weaker at 1x.

The game draws smoke, snow and mist to a 16-bit fixed-point target with half the
resolution, with the blend `source + (1 - alpha) * target`. ReXGlue divides the
values in such targets by 32 to fit their range, and the blend used the divided
alpha as well. The target hardly faded, and the alpha of effects that overlap added
up to more than 1. The scene behind them, multiplied by `1 - alpha`, became negative.
[rexglue-fixed16-blending.patch](../../patches/rexglue-fixed16-blending.patch) gives
the blend the true alpha as a second output of the pixel shader. All smoke, snow and
mist now cover what is behind them as the game intends.

## Shadows that slide with the camera (fixed)

Until 2026-12-30, on D3D12 and Vulkan, shadows of trees and other objects moved over
the ground and changed their shape when the camera turned. It is easy to see in the
opening scene of SP_02. A player reported it for the trees of SP_01 in
[issue #3](https://github.com/Tzeentchnet/BFBC2-Recomp/issues/3).

The game draws the sun's shadows into three maps: a small, fine one near the camera and
two larger ones behind it. They are the three layers of
[one texture](../FileFormats.md#shadow-maps), and the shader selects the layer with the
third coordinate of `tfetch2D`. ReXGlue ignored that coordinate and always read the
first layer. The shadows at all distances came from the near map, stretched to the size
of the others, and that map moves with the camera.
[rexglue-tfetch2d-layers.patch](../../patches/rexglue-tfetch2d-layers.patch) reads the
selected layer. Xenia and the official ReXGlue SDK have the
[same defect](../UpstreamNotes.md#shadow-map-layers-in-tfetch2d).

In the opening scene of SP_02, the shadows now stay in place on both backends. Those
near the camera look the same at every
[shadow distance](GraphicsSettings.md) from 50 to 600 m. The jungle and the daylight
part of SP_01 were played on D3D12 without shadow faults.

## Grass missing or in the wrong places (fixed)

Until 2026-12-30, on D3D12 and Vulkan, grass was missing, or grew where it should
not. In SP_01, the place next to the road where the squad hides from the convoy was
bare or had only short grass and flowers, which also grew on the road.

The GPU draws a mask of the plants for each piece of ground, 16 by 16 m, and the CPU
then places the plants (see
[Grass](./ResearchNotes.md#grass)). Two things went wrong with the masks:

- **The mask of another piece.** With `--readback_resolve=fast`, which the port
  needs for its speed, the CPU gets the copy before the newest one. The game draws
  all masks to the same four textures, so each piece of ground got the mask of an
  earlier one.
- **An empty mask.** The renderer leaves out draws while their pipeline is still being
  created. Each kind of ground has its own shader, and the game draws a mask only once,
  so at the first visit the ground could stay bare.

[rexglue-newest-resolve-readback.patch](../../patches/rexglue-newest-resolve-readback.patch)
keeps track of the newest copy and of draws that were left out, and
[bfbc2_undergrowth.cpp](../../src/bfbc2_undergrowth.cpp) makes the game wait one to
three frames for the right mask, or draw it again.

| Test | v0.2.3 | After the fix |
| --- | --- | --- |
| Beach of SP_01, masks as with `--readback_resolve=full`, D3D12 | 24 of 144 | 192 of 192 |
| The same on Vulkan | not tested | 192 of 192 |
| Hiding place, first visit with an empty shader cache, 2x, D3D12 and Vulkan | not tested | Tall grass all around |

With only the first of the two fixes, the hiding place stayed bare in the last test.

## Slow while the window is hidden (fixed)

Until 2026-12-30, the game could drop below 30 FPS while its window was minimized or
covered, for example to 21.8 FPS, and once probably to 8 FPS at 3x render scale. It
recovered when the window was visible again. It did not happen every time.

Windows 11 may ignore the timer resolution that a program asks for while its window is
hidden. Waits then take up to 15.6 ms. [main.cpp](../../src/main.cpp) now tells Windows
to keep the resolution (`PROCESS_POWER_THROTTLING_IGNORE_TIMER_RESOLUTION`). The same
call from outside brought a minimized v0.2.3 from 21.8 back to 30 FPS. Older versions
of Windows do not have this behavior.

All tests were muted. Whether it also happened with sound is not known.

## No sound after the audio device was gone (fixed)

Found and fixed 2026-12-31. If the only audio output disappeared during play, the
sound stayed off until the game was restarted, and one CPU core was busy from then on.
In [issue #3](https://github.com/Tzeentchnet/BFBC2-Recomp/issues/3), a ROG Ally lost
all sound after hibernation, which is probably the same defect.

SDL lets go of a lost device only when the program pumps SDL's events. With XInput,
the default, nothing does that. With a second output, SDL moved the sound over by
itself, but then the game crashed when it was closed (`0xC0000374`). That is a defect
in SDL, whose fix is now included.

The game now watches whether the audio device still asks for sound. If not, it closes
the device, plays on in silence, and tries every 2 seconds to open one again
([rexglue-audio-device-recovery.patch](../../patches/rexglue-audio-device-recovery.patch)).
A game that was started without any audio output gets sound in the same way.

Tested by turning audio outputs off and on in Windows, with one and two outputs, with
XInput and SDL controllers. Real sleep and hibernation have not been tested with the
fix.

## Screen tearing, and a slow game behind the menu (fixed)

Reported for v0.3.0 on a ROG Ally in
[issue #3](https://github.com/Tzeentchnet/BFBC2-Recomp/issues/3): the picture tore, and
the game became very slow while the settings menu was open.

**Tearing.** The game shows each frame at once, for the least delay. The setting
**Vertical sync** only changed the 60 Hz signal inside the emulated console. Since
2026-12-31, **Prevent screen tearing** (`prevent_tearing`) replaces it in the menu and
in both launchers. It works on Direct3D 12 and Vulkan, and can be switched during play.

**Slow menu.** The player had stopped the tearing with `d3d12_strict_vsync_present`.
Each frame then stays queued until the screen has shown it. While the menu is open, it
is drawn as often as the screen refreshes, so the queue fills up. The graphics queue
then waits for the screen before each drawing of the menu, and the game's own commands
wait behind it. In the slowest tests below, each frame of the game took five refreshes
of the screen.

The new setting avoids this
([rexglue-prevent-tearing.patch](../../patches/rexglue-prevent-tearing.patch)). While
the menu or the FPS counter is drawn, a newer frame replaces the queued one. Where
Vulkan cannot do that, as with AMD's Windows driver, the menu is drawn at half the
refresh rate. The fix also covers `d3d12_strict_vsync_present`.

FPS of the game in SP_01 with the menu open (30 is full speed; 143 Hz screen, in a
window):

| Test | Before | After |
| --- | --- | --- |
| Direct3D 12, RTX 5070 | 27.7 | 30.0 |
| Direct3D 12, integrated Radeon | 20.8 | 30.0 |
| Direct3D 12, RTX 5070, each frame shown for 2 refreshes, as on a 72 Hz screen | 14.4 | not tested |
| The same with 3 refreshes, as on a 48 Hz screen | 9.6 | not tested |
| Vulkan with FIFO, RTX 5070 | 23.0 | 30.0 |
| Vulkan with FIFO, integrated Radeon | not tested | 30.0 |
| Vulkan with mailbox, RTX 5070 | 30.0 | 30.0 |

Switching the setting in the menu, minimizing the window, and the FPS counter were
tested too. A script cannot see tearing. The player reported that it was gone with
`d3d12_strict_vsync_present`, and during play the new setting shows frames in the same
way. While the menu or the FPS counter is drawn, it relies on Windows not tearing a
picture unless the program allows it. Not tested: fullscreen, a real
60 Hz screen, a handheld, and variable refresh rate.

## Title screen without a frame limit

With `vsync` off, which is the default, Splash.xex draws the title screen as fast as
the PC can. Found 2026-12-30: 378 FPS on average with the build of v0.3.0 and 307 with
v0.2.3 (RTX 5070, Direct3D 12, muted, both running at the same time). With `vsync` on
it runs at 30 FPS. Game.xex keeps to 30 FPS by itself either way.

Splash seems to wait only for the vertical-blank signal, which comes about 1,000 times
per second with `vsync` off. This costs power on a handheld.

Since 2026-12-31, `prevent_tearing` limits the title screen to the refresh rate of the
screen on Direct3D 12: 142 instead of 499 FPS on a 143 Hz screen. The handheld preset
turns it on. By default it is off, and then the title screen still has no limit.

## ReGPU SP_02 terrain geometry and exposure (local fixes, broader validation pending)

The user observed that SP_02 heightmap terrain is not rendered under ReGPU
even though its collision remains active. Other world geometry, the
first-person weapon, and the HUD remain visible. This is a ReGPU correctness
blocker, not one of the ReXGlue defects above.

The result reproduced in a three-way visual A/B on the same final
RelWithDebInfo executable:

- notified command-processor wait with `REGPU_DIRECT_DYNAMIC=1`;
- notified wait with direct dynamic disabled; and
- `REGPU_NO_CP_WAIT=1` with direct dynamic disabled, restoring the original
  command-processor polling behavior.

The sampled renderer summaries reported zero skipped draws, and the logs
contained no device removal, watchdog, or hang. Because the defect survives
both rollback switches, neither CPU optimization caused it. No game-derived
capture is committed; the user's screenshot remains test evidence only.

The baseline frame trace then isolated the terrain draw. Draw 1601 used vertex
shader `12cfdda38d68132d`, 1,536 triangle indices, and a 2048x2048 vertex
texture in slot 22 at physical address `0x0ED75000`. The fetch requested Xenos
format 24 (`k_16`), unsigned normalized data, but ReGPU did not support that
format and bound its white fallback. ReXGlue's texture mapping identifies the
native host format as `R16_UNORM`.

Upstream ReGPU PR #1 (formerly `patches/regpu-r16-texture.patch`) adds two-byte Xenos `k_16` sizing and decode
support, preserves the data natively as `DXGI_FORMAT_R16_UNORM`, and copies it
with the existing tiling and endian handling. `REGPU_NO_NATIVE_R16=1`
restores the old unsupported-format fallback for comparison.

In `regpu-20261104-102704-57bcc408`, the captured terrain fetch was bound as a
native 2048x2048 `16` texture instead of white and the heightfield was visible.
Flipping the rollback switch live removed the terrain; flipping it off restored
the terrain. Renderer summaries at frames 1200, 1800, and 2400 reported zero
skipped draws. This clears the identified format-24 geometry blocker.

The restored heightfield initially had a second defect: its HDR surface was
severely overexposed. Matched captures localized the difference to the terrain
pixel shader itself. ReXGlue produced approximately
`(5.485, 6.025, 7.537, 1)`, while ReGPU produced
`(21.350, 23.453, 29.336, 1)` before blending or tone mapping.

The active material's standalone Xenos `k_5_6_5` texture exposed the cause.
Xenos stores red in the low five bits, but ReGPU decoded it through a helper
whose high-bit-red interpretation is correct for BC color endpoints. The
standalone texture therefore had red and blue exchanged. The terrain shader's
sparse fetch swizzle routed that near-one blue value into a path multiplied by
four. A bounded replay with only those channels exchanged reduced the ReGPU
output to approximately `(5.337, 5.863, 7.334, 1)`, matching the ReXGlue
magnitude; the remaining difference was consistent with sub-texel UV
differences between separately captured frames.

`patches/regpu-texture-565-channel-order.patch` exchanges red and blue only
after standalone `k_5_6_5` decoding, without changing the BC endpoint helper.
`REGPU_565_R_HIGH=1` restores the former order for A/B testing. A fresh
RelWithDebInfo F12 capture from a patch-versioned shader cache shows the SP_02
heightfield and snow detail, a dark first-person weapon, and a correctly
exposed HUD at the established viewpoint. Raw array-element-44 payloads from
the default and rollback captures are exact red/blue inverses; green and alpha
are byte-identical. The rollback frame remained legible and changed scene
contrast rather than reproducing the earlier complete whiteout, so full
whiteout reproduction is capture-state dependent and is not the rollback
contract.

The investigation also found that ReGPU returned zero for Xenos
`getWeights1D` and `getWeights2D`. The generic
`patches/regpu-texture-weights.patch` implementation uses the source
coordinates, texture dimensions, instruction offsets, and Xenos rounding
offset; `REGPU_NO_TEXTURE_WEIGHTS=1` restores the old zero result. This fixes
an independent filtering semantic and was not the approximately fourfold
exposure cause. `patches/regpu-rgba32f-texture.patch` is retained as a generic
native-format improvement with `REGPU_NO_RGBA32F_TEXTURES=1`; it removed valid
fallbacks but did not change terrain exposure.

Because local translator patches can change cached shader bytecode without
changing the pinned upstream commit, the runtime cache namespace now includes
a short hash of the translation-affecting `patches/regpu-*.patch` stack. This
prevents a new translator patch set from silently reusing stale shaders. The
backward-compatible storage-format patch is excluded so it can migrate that
namespace in place. Broader levels, mips, collision, free play, and shutdown
still need validation. No game-derived capture is committed.

## ReGPU SP_02 snow-atmosphere lighting (SP_02 validated, broader routes pending)

The SP_02 snow atmosphere remained substantially bluer under ReGPU after the
terrain fixes. Matched ReGPU and ReXGlue captures localized the first
meaningful difference to the final particle emitter. The guest vertex and
pixel shaders, constants, and ReGPU translation were not the cause: replaying
ReXGlue's four vertex-fetch streams through ReGPU's translated vertex shader
produced the neutral ReXGlue-like result.

The decisive `vf93` lighting lookup was instead 131,072 zero bytes in two
ReGPU captures. Disabling direct vertex fetch still copied the same zero
guest range, ruling out stale zero-copy aliasing. ReGPU's trace then showed a
same-frame, full 256x32 RGBA32F resolve to that exact guest address:
`256 * 32 * 16` is 131,072 bytes. ReGPU kept the resolve as a host texture for
later texture fetches, but vertex fetches read guest memory, so they saw the
unchanged zero table. ReXGlue writes its equivalent resolve to guest memory.

The BFBC2 ReGPU host now requests immediate guest writeback only for full,
one-sample colour resolves with that exact size and format. The three
rotating lookup addresses remain dynamic; the policy does not hard-code
them. `REGPU_NO_GPU_VERTEX_RESOLVE_WRITEBACK=1` restores the former behavior.
An explicit upstream `REGPU_RESOLVE_WRITEBACK=WxH,...` diagnostic list takes
precedence when set.

A forward-facing F12 capture from the optimized build confirmed the static
colour correction, but not temporal stability.
The fetched table contained 6,100 nonzero finite values in `[0,1]`; all 8,192
texels replicated the scalar across RGBA and retained a zero tail, matching
the ReXGlue table's structure. The final emitter's median RGB changed from
approximately `(0.186, 0.398, 1.025)` to `(0.390, 0.516, 0.870)`, moving its
blue/red ratio from 5.51 to 2.23; matched ReXGlue samples were approximately
2.0-2.4. Terrain, weapon, HUD, and forward camera remained intact.

Longer observation exposed a separate temporal regression: localized snow
clouds flashed several times per second. A writeback-disabled A/B was stable
but blue, while `REGPU_NO_DIRECT_FETCH=1` retained both the corrected colour
and the flashing. Both runs had zero skipped draws, excluding shader
compilation and zero-copy vertex coherence.

The corrected capture then exposed the layout error before the particle draw.
The lookup update samples its previous value through a texture fetch declared
linear, although Xenos resolve destinations are tiled. ReGPU returned the
logical host resolve directly, with active scalar texels spread through rows
0-29 and columns 0-31. ReXGlue instead decoded the tiled guest bytes through
the linear fetch, spreading the corresponding input through rows 0-4 and
columns 0-255. This is an intentional memory reinterpretation that the host
resolve shortcut cannot preserve.

`patches/regpu-zzzz-resolve-fetch-layout.patch` records which resolve serial
was actually written to guest memory. When a current written resolve is later
fetched as linear data, ReGPU now rejects the logical host shortcut and uses
the normal guest-memory texture path, which honors the declared layout.
`REGPU_NO_RESOLVE_LAYOUT_FALLBACK=1` restores the former shortcut for A/B.
The focused layout test, clean patch reapplication, `regpu_linkcheck`, and
optimized game build pass.

The optimized acceptance run `run-20261104-214721-b5082ea0` used the
forward-facing SP_02 route with no rollback switches and closed normally after
1,717 presented frames. The user observed neutral snow with no localized
flashing. The local F12 capture
`snow-regpu-layout-fixed-20261104-214721-41cf2155_frame1251.rdc` confirms the
new path independently: the replicated scalar feedback has 1,546 nonzero
texels spanning columns 0-255 and rows 0-6, rather than the old logical host
image's columns 0-31 and rows 0-29. Its final emitter had 98 particles and a
median blue/red ratio of 1.74 in that unmatched moment. ReGPU reported 0
skipped draws at frames 600, 1,200, and the captured frame 1,252, held 30.0
FPS over the last 20-second interval, joined both guest threads, and stopped
cleanly.

The synchronous path performs three small writebacks per active frame. After
loading, both capture runs remained at the 30 FPS cap. This does not measure
uncapped GPU/CPU overlap or formal R6 CPU cost. Broader routes and that
performance assessment remain open. No game-derived capture is committed.

## ReGPU rifle-scope brightness (SP_02 validated, broader routes pending)

The accepted SP_02 snow capture showed the first-person rifle scope much
brighter and bluer than ReXGlue. Pixel history localized the difference to
the opaque scope material: before the glass overlay, ReGPU produced
approximately `(0.112, 0.153, 0.288, 1)` at the lens while the matching
ReXGlue draw produced `(0.020, 0.030, 0.058, 1)`. Glass blending and the
final tone map therefore only preserved an existing material-input error.

ReGPU's translated texture fetches can honor the Xenos per-component gamma
metadata, but upstream leaves that behavior opt-in. The existing
`REGPU_TEXTURE_GAMMA=1` F12 capture is the direct A/B: its post-glass scope
value is approximately `(0.051, 0.022, 0.042)`, close to ReXGlue's
`(0.045, 0.027, 0.056)` and far below the no-gamma ReGPU value
`(0.194, 0.136, 0.263)`.

The BFBC2 adapter now supplies `REGPU_TEXTURE_GAMMA=1` before ReGPU starts
unless the process explicitly sets the variable. This enables conversion only
for texture components marked gamma by the guest fetch metadata; it is not a
shader-specific colour clamp. Set `REGPU_TEXTURE_GAMMA=0` for the old path.
The adapter uses `_putenv_s` because ReGPU reads through the C runtime's
`getenv`; the first attempted validation used only the Win32 environment API,
which made the log show `1` while the captured shader masks remained zero.
The focused settings test now exercises the actual process default and
explicit override.

The corrected bounded run `run-20261104-224648-49a28607` captured gamma mask
`0x7` on scope texture slots 3, 5, and 6. The opaque lens ended at
approximately `(0.024, 0.032, 0.062, 1)` and the glass overlay left
`(0.0513, 0.0296, 0.0588)`, close to the ReXGlue oracle. The user accepted
the dark scope and confirmed that snow stayed neutral and stable. ReGPU
reported 0 skipped draws at frames 600, 1,200, and captured frame 1,128, then
joined both guest threads and every worker after 1,477 presented frames.
Broader routes remain part of R5.

## ReGPU first-boot shader cache cost and broader-route coverage

ReGPU now scans BFBC2's active-level and shared startup UI shader databases
behind its first-swap progress hold. On the current SP_02 test machine, a
fresh level cache took 171.7 seconds to compile 2,726 shaders; the shared
database contributed one additional unique shader. Before cache optimization,
the final warmed cache used 497,630,476 bytes. The default balanced profile
atomically migrated it to 196,138,702 bytes (187.05 MiB), a 60.6% reduction,
without changing the cache namespace. Later launches still read and parse the
two databases, but the verified warm prewarm completed in 5.4 seconds,
compiled no shader, and did not change the cache file count or byte total.

Run `scripts/Start-ReGPUPrewarm.ps1 -Level SP_02` to pay this cost before
gameplay. The launcher selects the requested package overlay, does not start a
campaign, validates the scanner result, and stops after ReGPU reports the
terminal static-shader result. `-AllLevels` discovers 33 playable package
levels, but its full cold duration and disk use have not been measured; expect
hours and potentially several GiB. The launcher deliberately excludes
`mp_common` and `sp_common`, which are shared package deltas rather than
independent shader databases.

Balanced optimization remains a local working cache, not redistributable
content. It retains a 146.70 MiB driver-specific pipeline library because
removing it would trade disk space for pipeline rebuilds on every launch.
`-ShaderCacheOptimization Maximum` makes that trade explicitly and also
recompiles DXBC with the slow optimizer; a full maximum-profile SP_02 or
all-level duration has not been measured and may take hours.

The static databases cannot enumerate every vertex-fetch patch or every
blend, depth, render-target, and other pipeline-state combination that the
game may construct. ReGPU rebuilds the 815 pipeline states already in the
local manifest before gameplay, but an untested route can still discover a
new runtime variant or pipeline and warm it only for the next launch. No
reviewed BFBC2 pipeline seed is committed. Use
`REGPU_NO_STATIC_SHADERS=1` only for a rollback A/B against runtime discovery.

Shader-cache DXBC and pipeline files are checksum-protected, written under
unique temporary names, and atomically replaced. A load rejects and removes a
truncated file, checksum mismatch, wrong cache kind, unsupported version, or
DXBC whose declared size differs from its actual size, so terminating a first
boot cannot leave a partial entry that is accepted as warm. Per-level
inventories protect shared entries during pruning; invalid inventories abort
the prune rather than deleting uncertain data.

## High-resolution and texture memory pressure

Increasing host draw scale and using PC texture replacements can substantially
increase GPU and host-memory pressure even though the emulated Xbox physical
heap remains 512 MiB. A short 3x mission-2 run with seven replacements and
experimental terrain, vegetation, and shadow settings reached gameplay, but
logged an existing shutdown error. It does not establish safety for longer
sessions, larger packs, other levels, or fragmented guest allocations.
See [memory measurements and safety limits](./GraphicsSettings.md#memory-and-safety)
before increasing these settings.

The SDK has a separate, untested failure-path risk: if a physical parent
allocation succeeds but pinning its guest alias fails, the allocation paths
return without rolling back the parent operation. The source has TODOs for
this case; it has not been reproduced under the graphics workload. A safe
rollback must distinguish new reservations from pre-existing committed
allocations.

## Windows high-DPI presentation (fixed)

Until 2026-12-30 the game's window was DPI-unaware. On a 3440x1440 display at 150%
scaling it got 2293x960 pixels in fullscreen, and Windows enlarged the picture.

[bfbc2_dpi.manifest](../../src/bfbc2_dpi.manifest) makes the window
per-monitor-aware. Fullscreen now has 3440x1440 pixels, and the default window
1920x1080 instead of 1280x720 at the same size on the screen. The Escape menu,
clicks in it, and the switch between the settings were tested at 150%. The mouse
speed does not change, because the game reads the mouse as raw input. Moving the
window between monitors with different scaling has not been tested.

## Pink textures without bindless resources (fixed)

Until 2026-12-30, reflecting surfaces such as the helicopter in SP_04 were red, pink
and green on NVIDIA graphics cards with `--no-d3d12_bindless`. The normal setting did
not have this defect, but a card without Direct3D 12 resource binding tier 2 uses the
same code.

NVIDIA's driver returns values from unrelated registers in some pixels when a shader
samples a cube map with gradients (`sample_d`) and the texture is not bindless. The
game builds its reflection cube map that way.
[rexglue-nvidia-bindful-cube-maps.patch](../../patches/rexglue-nvidia-bindful-cube-maps.patch)
calculates the mip level from the gradients and samples with that. The reflection map
is now identical to the one with bindless resources at 1x and 3x. Cube maps have no
anisotropic filtering in this case.

## Test-window shutdown

Some normal test-window closes log a D3D12 indirect-ringbuffer error, report
a `BaseHeap::Release` error, or trigger the shutdown watchdog. Closing short
configuration probes during startup also produced access violations. The
launcher can report exit code 0 despite shutdown errors, so a zero exit alone
does not establish a clean shutdown. A connection to the gameplay or rendering
defects has not been established.

ReGPU now has a local stop-and-join implementation whose deterministic
headless tests pass, including its host-created command-processor and interrupt
threads plus optional debug and asynchronous-log workers. The bounded
optimized SP_02 close (`run-20261104-210154-006b17ad`) also passed: both guest
threads and every ReGPU worker joined, caches saved, and no post-gate callback,
parked thread, or shutdown watchdog appeared. The later
`BaseHeap::Release failed because address is not a region start` line follows
module unload and also occurs in earlier ReXGlue-only runs; it remains a
separate baseline shutdown issue rather than a lingering ReGPU-thread failure.
