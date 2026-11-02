# SDK initialization and setup limitations

The project pins ReXGlue to Skate 3 Recomp's SDK fork. Follow the
[setup instructions](../../README.md#setup) from the repository root to
initialize the SDK, extract the game, generate code, and build.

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

## Known setup limitation

A clean SDK patch sequence currently fails on an overlapping VFS patch after
applying the scalar patch. On the existing dirty SDK, the graphics patch also
fails both forward and reverse checks after the texture-override patch modifies
some of the same files, so an initializer rerun can stop there. The two patches
have been verified in order using an isolated index. The handle-table patch
also fails both checks on the dirty SDK. Do not reset an existing dirty SDK to
work around these issues. See [handoff.md](../../handoff.md) for the checks
performed.

See [Upstream notes](../UpstreamNotes.md) for the graphics patch's proposed
submission boundaries and upstream coordination.
