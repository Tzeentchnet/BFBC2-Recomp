# Known issues and investigations

Last updated: 2026-11-01

This page records current issues and fixes that still need broader validation.
See [Testing](./Testing.md) for reproduction and regression-test options.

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
The `Order.` category for some of those settings was not verified, so those
commands may have been ignored.

## Intermittent mission 2 rendering defects

Mission 2 still has intermittent black viewport regions, a missing first-person
weapon body, and a corrupted XM8 collectible image. The user also reports
transparency and overall image-quality problems. A corrupted collectible and
an intact weapon, or an intact collectible and a missing weapon, have been
observed separately. The causes and any connection to the AI issue are not
established.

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
colors in the sampled frames. The cause is not established.

See [Rendering](../Rendering.md) and [handoff.md](../../handoff.md) for the
investigation and test limitations, and [Upstream notes](../UpstreamNotes.md)
for possible SDK submissions.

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

## Windows high-DPI presentation

The current executable's window is DPI-unaware. On a 3440x1440 display at
150% scaling, Windows reported 96 DPI for the game window versus 144 DPI for
the system. A maximized test used a 2293x889 presentation surface, which
Windows then scaled for display.

The opt-in launcher switch `-HighDpiAware` requests a process-only Windows
compatibility layer. One mission-2 run reported a per-monitor-aware 144-DPI
window and a 3440x1334 maximized presentation surface. This is an experimental
workaround, not a fix for missing textures or a change to internal draw
resolution; input, multi-monitor, and longer gameplay behavior remain
unvalidated. See [Graphics settings](./GraphicsSettings.md).

## Test-window shutdown

Some normal test-window closes log a D3D12 indirect-ringbuffer error, report
a `BaseHeap::Release` error, or trigger the shutdown watchdog. Closing short
configuration probes during startup also produced access violations. The
launcher can report exit code 0 despite shutdown errors, so a zero exit alone
does not establish a clean shutdown. A connection to the gameplay or rendering
defects has not been established.

## SDK initialization

SDK initialization currently has patch conflicts on clean and existing dirty
SDK trees. See the [setup limitation](./SdkSetup.md#known-setup-limitation)
before rerunning the initializer; do not reset an existing dirty SDK to work
around it.
