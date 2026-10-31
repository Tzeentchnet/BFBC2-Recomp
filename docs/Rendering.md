# Rendering

Last verified: 2026-10-31

This document describes the current emulated rendering path and the planned
transition to a BFBC2-specific native renderer using ReXGlue's
`NativeGuestOutputRenderer` and native RHI.

Related documents:

- [Architecture](./Architecture.md)
- [File formats](./FileFormats.md)
- [Networking](./Networking.md)
- [Xbox 360 recompilation project survey](./RecompProjects.md)

## Current path

The project currently renders exclusively through ReXGlue's emulated Xenos
pipeline:

```text
Frostbite guest rendering code
          |
          v
Xbox 360 PM4 packets, shaders, resolves, and memory exports
          |
          v
ReXGlue Xenos command processor
          |
          +------------------+
          |                  |
          v                  v
       D3D12             Vulkan
          |                  |
          +--------+---------+
                   |
                   v
            host presentation
```

The title screen is verified through this path. No call to
`SetNativeGuestOutputRenderer` exists in project-owned `src/` code, so a
BFBC2-native scene renderer is not yet registered.

The deterministic campaign test now starts Frostbite's stock single-player
loading path, but no rendered gameplay frame has been reached. Title videos,
loading activity, and a responsive process are not gameplay performance
evidence.

The `gpu_backend` setting accepts `auto`, `d3d12`, or `vulkan`. On Windows,
`auto` prefers D3D12 and falls back to another compiled backend if setup fails.

## Why emulation remains the oracle

The emulated path provides:

- Original guest draw order.
- Xenos shader behavior.
- Resolve and render-target behavior.
- Menus, videos, UI, and loading screens.
- A visual and timing reference for native work.

Native rendering must not replace the reference path globally before it can
identify a supported scene and reproduce it correctly.

## Native guest-output interface

ReXGlue invokes a registered renderer with
`NativeGuestOutputRenderContext`:

| Field | Meaning |
| --- | --- |
| Backend | D3D12 or Vulkan |
| Guest output size | Dimensions of the title output image |
| Display size | Host presentation dimensions |
| `nrhi::Device` | Long-lived resource/pipeline device |
| `nrhi::Cmd` | Frame-scoped command recorder |
| Guest-output texture | Presenter-owned destination |

The callback returns:

- `true` when it produced the frame.
- `false` when ReXGlue should use or retain emulated output.

The guest-output texture enters in `kGuestOutput` or initial `kCommon` state and
must be returned to `kGuestOutput` before a successful callback returns.

## Native RHI capabilities

The current abstraction supports:

- D3D12 and Vulkan backends.
- Default, upload, and readback buffers.
- 2D, cube, and 3D textures.
- BC1 through BC5 plus common uncompressed and HDR formats.
- Render targets and D32 depth.
- Texture views and swizzles.
- Constant buffers, buffer SRVs, root constants, and texture tables.
- Runtime HLSL compilation on D3D12.
- Prebuilt SPIR-V on Vulkan.
- Graphics pipelines, vertex/index buffers, draw and indexed draw.
- Copies, explicit texture barriers, and readback.
- Submission counters and deferred destruction.
- GPU profile regions for scene passes.

Important contracts:

- Buffer offsets and copy row pitches are 256-byte aligned.
- Device creation/destruction/mapping operations are thread-safe as documented.
- Pipeline, view, shader, and command recording operations are render-thread
  only.
- `nrhi::Cmd` is valid only during the native render callback.
- Resource destruction is deferred against the submission timeline.

## Skate 3 reference architecture

BFBC2 pins the exact ReXGlue SDK revision used by the surveyed Skate 3 Recomp
source. The reusable native-output callback, RHI, D3D12 shader-bytecode cache,
Vulkan support, presenter cadence diagnostics, and emulated-pass suppression
infrastructure are already available.

Skate's project-owned renderer is a title-specific capture and reconstruction
layer:

```text
Guest engine hooks
        |
        v
Per-frame submission and constant capture
        |
        v
Host scene snapshot at guest Swap
        |
        v
NativeGuestOutputRenderer callback
        |
        v
ReXGlue nrhi and guest-output texture
```

Important lessons adopted for BFBC2:

- Reach stable emulated gameplay before native renderer work.
- Build bounded capture and A/B comparison tools first.
- Separate guest-thread scene capture from render-thread GPU submission.
- Return `false` for every unsupported or incomplete frame.
- Implement D3D12 first, then move shared rendering through `nrhi` to Vulkan.
- Port verified material families rather than attempting a universal Xenos
  shader translator.
- Compile/cache HLSL on D3D12 and use offline SPIR-V on Vulkan.
- Suppress emulated passes only after their side effects are understood.
- Measure guest frame production separately from host presentation.

The surveyed Skate implementation contains tens of thousands of lines of
game-specific mesh, entity, palette, material, UI, video, and editor handling.
Those parts do not transfer to Frostbite. See
[RecompProjects](./RecompProjects.md) for the full survey and adaptation
boundary.

## Intended BFBC2 renderer shape

```text
Guest state and traced Frostbite submissions
                   |
                   v
          BFBC2 scene extractor
          - frame/camera state
          - visible instances
          - terrain and water
          - lights and atmosphere
          - animation/destruction state
                   |
                   v
          Native content cache
          - MeshData decode
          - Xenon texture decode
          - material approximation
          - GPU resources/lifetimes
                   |
                   v
          BFBC2 native renderer
          - shadow/depth
          - opaque/transparent
          - terrain/water/vegetation
          - lighting/post effects
                   |
                   v
             ReXGlue nrhi
                   |
                   v
           guest-output texture
```

The asset decoder should consume the neutral structures described in
[FileFormats](./FileFormats.md), not Blender-specific objects.

## Renderer registration

Project-owned startup should eventually:

1. Construct a BFBC2 renderer after runtime paths are known.
2. Register its callback with `SetNativeGuestOutputRenderer`.
3. Keep renderer state in the callback's `user_data`.
4. Unregister before destroying resources.
5. Yield with `false` whenever the current state is unsupported.

Do not store frame-scoped `nrhi::Cmd` pointers or presenter-owned texture
pointers beyond their documented lifetime.

## Emulated fallback policy

Fallback is a product requirement, not only a debugging feature.

The native renderer should yield for:

- Startup states it cannot classify.
- Unsupported menus or overlays.
- Video playback.
- Loading screens.
- Missing/corrupt native assets.
- Renderer errors.
- Any scene where visual state would be materially incomplete.

Fallback must remain available per frame. A native renderer should never turn a
recoverable missing asset into a black frame or process termination.

## Emulated-pass suppression

ReXGlue contains infrastructure that can suppress selected emulated draws and
resolves while a native renderer is actively replacing frames. This is a
performance optimization developed around Skate 3 behavior.

It must not be enabled blindly for BFBC2.

Before suppressing any pass:

- Identify its render-target dimensions and purpose.
- Determine whether it writes guest memory consumed by game logic or the native
  renderer.
- Preserve memory exports, fences, queries, and command parsing.
- Verify menus and loading transitions.
- Compare with and without suppression across captures.

Until those requirements are met, execute the complete emulated stream even
when prototyping a native overlay.

## Data acquisition strategies

Native rendering needs both static assets and dynamic frame state.

### Static data

- FbRB and DBX asset graph.
- MeshData.
- Xenon textures.
- Terrain, water, and vegetation.
- Material/shader metadata.
- Skeletons and animation metadata.

### Dynamic data

- Camera/view/projection state.
- Instance transforms and visibility.
- Animation pose.
- Destruction and composite-part state.
- Dynamic lights.
- Particle/effect state.
- Weather/time-of-day state.
- UI and post-process state.

Potential observation points:

- Frostbite scene submission functions in recompiled Game code.
- Xenos register and constant updates.
- Draw packets and vertex/index bindings.
- Render-target and resolve boundaries.
- Guest object/asset-manager structures after formats are understood.

Prefer stable Frostbite-level hooks over reconstructing the complete scene from
low-level draws, but use low-level captures to validate every hook.

## Material strategy

The first native material system should be descriptive rather than a Xenon
shader translator:

1. Resolve mesh shader-set and texture references through DBX.
2. Classify common opaque, alpha-tested, transparent, terrain, water, and
   vegetation materials.
3. Map known texture semantics to a small native shader family.
4. Preserve unknown parameters for diagnostics.
5. Fall back when a material class is unsupported.

Xenon shader microcode can remain an emulated-reference input. Translating all
microcode is not required for the first native scene.

## Coordinate and geometry validation

Public PC tools contain multiple coordinate and winding workarounds. The native
renderer and Blender importer should share one tested transform policy:

- Define Frostbite world handedness and up axis.
- Define Blender and nrhi conversion matrices explicitly.
- Validate against known map landmarks.
- Check front-face winding after conversion.
- Compare bounding boxes with guest draw data.
- Preserve source transforms for diagnostics.

Do not bury axis swaps in individual resource decoders.

## Implementation phases

### Phase 0: instrumentation

- Reach a rendered, controllable campaign frame through emulation using the
  deterministic gameplay-test launcher.
- Capture frame boundaries, cameras, render targets, and draw counts.
- Add deterministic scene/frame identifiers.
- Establish reference screenshots and GPU captures.
- Record guest gameplay-swap cadence separately from presenter cadence.

### Phase 1: content cache

- Integrate read-only FbRB/DBX indexing.
- Decode one rigid MeshData asset.
- Decode one Xenon texture.
- Upload through `nrhi::Device`.
- Validate lifetimes and cache eviction.

### Phase 2: native diagnostic overlay

- Register a renderer that copies or annotates emulated output.
- Exercise guest-output state transitions.
- Verify D3D12 and Vulkan.
- Yield cleanly when disabled.

### Phase 3: static scene

- Reconstruct camera and static instance transforms.
- Draw unlit rigid meshes.
- Add depth, culling, and basic materials.
- Compare silhouettes against emulation.

### Phase 4: terrain and environment

- Heightfields and material layers.
- Water.
- Vegetation.
- Sky and weather approximation.

### Phase 5: dynamic scene

- Skinned meshes.
- Vehicles and characters.
- Destruction/composite parts.
- Dynamic lights and shadows.

### Phase 6: effects and composition

- Particles.
- Decals and soot.
- Ambient occlusion.
- Reflections and volumetrics where justified.
- Bloom, tone mapping, and color grading.

### Phase 7: hybrid UI

- Keep native 3D output while replaying or compositing guest UI.
- Fall back for unsupported frontend states.
- Validate video, pause, loading, and multiplayer overlays.

### Phase 8: suppression and optimization

- Suppress only measured redundant emulated passes.
- Stream and evict content by submission timeline.
- Parallelize CPU decoding.
- Cache shader bytecode.
- Add GPU-stage attribution and performance budgets.

## Testing matrix

Every native milestone should cover:

| Dimension | Cases |
| --- | --- |
| Backend | D3D12, Vulkan |
| Output | 720p reference, scaled output, resize |
| State | Splash, loading, menu, gameplay, pause, video |
| Content | Indoor, outdoor, terrain, water, vegetation, destruction |
| Transition | Native-to-emulated and emulated-to-native |
| Failure | Missing asset, failed shader, failed allocation |

Acceptance requires:

- No guest-state change when native rendering is toggled.
- Correct resource states on callback exit.
- No use-after-submit or early destruction.
- Frame-by-frame fallback without a restart.
- Visual comparisons against emulated output.
- No backend-specific assumptions in shared scene code.

## Debugging and metrics

Track:

- Native and emulated frame classification.
- Assets requested, resident, pending, and evicted.
- Decode/upload bytes per frame.
- Draw counts by pass/material.
- GPU profile regions.
- Fallback reason.
- Missing resource and material types.

Avoid unbounded per-draw logs. Use capture windows and counters so rendering
diagnostics do not change timing enough to hide synchronization bugs.

## Near-term completion criteria

Before calling the renderer "native":

- A BFBC2 callback is registered through the public native-output interface.
- At least one real in-game scene is reconstructed from game state and assets.
- Both D3D12 and Vulkan produce the same scene structure.
- Menus and unsupported frames fall back correctly.
- Emulated rendering can be re-enabled live for comparison.

The current direct-campaign milestone does not meet these criteria. Campaign
loading starts, but a rendered gameplay frame has not been reached and all
verified output still uses the emulated Xenos path.
