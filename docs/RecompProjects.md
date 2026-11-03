# Xbox 360 Recompilation Project Survey

Last verified: 2026-11-02

This document records implementation patterns from other Xbox 360 native
recompilation projects that are applicable to Battlefield: Bad Company 2.
Each survey separates reusable runtime infrastructure from title-specific
reverse engineering.

Related documents:

- [Architecture](./Architecture.md)
- [Rendering](./Rendering.md)
- [File formats and Blender importer roadmap](./FileFormats.md)

## Evaluation criteria

Projects are evaluated for:

- Build, manifest, and code-generation organization.
- Host application lifecycle.
- ReXGlue or other runtime modifications.
- Dynamic XEX handling.
- Emulated and native rendering integration.
- Shader analysis, compilation, and caching.
- Frame pacing and performance measurement.
- Input, audio, filesystem, and platform integration.
- Deterministic bring-up and regression-testing techniques.
- Handling of user-owned game data and generated code.

## Skate 3 Recomp

Surveyed revisions:

- [Skate 3 Recomp `f6e0ae87`](https://github.com/mchughalex/skate3recomp/tree/f6e0ae87fdfecbadb5c1e36c55d66a744187a3cd)
- [Skate ReXGlue fork `7eb0faf`](https://github.com/mchughalex/rexglue-skate3/tree/7eb0faf7787f5e01333c228b8e3f03c32f7295ea)
- [Skate 3 Recomp v2.0.2](https://github.com/mchughalex/skate3recomp/releases/tag/v2.0.2)

BFBC2 already pins the same ReXGlue fork and exact SDK revision as the surveyed
Skate 3 source. The native guest-output interface, native RHI, shader cache,
presenter cadence diagnostics, input backends, audio system, and platform
fixes are therefore already present in BFBC2's dependency.

### Project scale and maturity

At the surveyed revision, Skate 3 Recomp had:

- 227 source commits and nine releases.
- About 36,000 native-render-related source lines, excluding generated
  SPIR-V.
- About 4,000 HLSL lines.
- 47 guest-function overrides feeding native rendering.
- About 140 commits touching the native-render implementation.
- 1,750 retail and 1,727 Title Update 3 explicit function-boundary entries,
  plus 139 for EAWebKit.

The native renderer was developed after the emulated game was already
operational. Its history progressed from capture tools, to a first D3D12
geometry pass, to materials and special modes, then to the common RHI and
Vulkan. This is a useful sequencing model; the resulting renderer is not a
drop-in replacement for another title's renderer.

The v2.0.0 release reports more than twice the frame rate at about one quarter
of the GPU power draw versus the emulated renderer, with a larger uplift on
Apple Silicon. These are project-reported figures rather than BFBC2
performance expectations.

### Runtime and code generation

Skate's host follows the normal `rex::ReXApp` lifecycle:

1. Resolve portable or per-user paths.
2. Install game data and the supported title update when needed.
3. Construct the runtime and host presentation.
4. Register title-specific settings, input gating, and debug UI.
5. Register the separately generated EAWebKit module.
6. Launch the guest.

Its build has separate code-generation manifests for the main XEX and
EAWebKit. Retail and Title Update 3 use separate function maps, and the
build extracts XEXP patches from the user's title-update package before
code generation.

Useful BFBC2 implications:

- Keep each supported executable revision tied to its own hashes, manifest,
  and function configuration.
- Continue generating each dynamic XEX separately.
- Preserve explicit `setjmp`/`longjmp` metadata.
- Fail code generation when a revision-specific patch anchor no longer
  matches.
- Do not treat generated C++ as distributable project source.

BFBC2's Default/Splash/Game lifecycle is more complex than Skate's main
XEX plus EAWebKit arrangement because Splash and Game dynamically replace
one another at the same guest image base. Skate's registration pattern is
useful prior art but does not replace BFBC2's dynamic module manager.

### Native renderer architecture

Skate's title-specific native path is:

```text
Guest engine hooks
  - mesh and sorted-list submissions
  - transforms and bone palettes
  - shader constants and texture bindings
  - 2D, video, photo, and editor state
          |
          v
Per-frame capture records
          |
          v
Host FrameScene construction at guest Swap
          |
          v
Published scene snapshot
          |
          v
NativeGuestOutputRenderer callback
          |
          v
ReXGlue nrhi
          |
          +------------------+
          |                  |
          v                  v
       D3D12              Vulkan
```

The renderer callback returns `true` only when it produced a complete native
frame. Returning `false` yields to or retains emulated Xenos output. A sticky
pipeline failure also falls back to emulation, and a live renderer toggle
allows immediate A/B comparison.

The reusable framework is implemented by ReXGlue:

- [`NativeGuestOutputRenderer`](https://github.com/mchughalex/rexglue-skate3/blob/7eb0faf7787f5e01333c228b8e3f03c32f7295ea/include/rex/graphics/native_guest_renderer.h)
- [`native_rhi`](https://github.com/mchughalex/rexglue-skate3/blob/7eb0faf7787f5e01333c228b8e3f03c32f7295ea/include/rex/graphics/native_rhi.h)

The non-reusable portion is the Skate scene reconstruction: its guest
addresses, object layouts, mesh and palette extraction, material
classification, photo/editor handling, and HLSL ports. BFBC2 needs an
equivalent Frostbite-specific layer.

### Shader strategy

Skate does not use a general Xenos-to-native material translator. It:

1. Captures guest shader microcode, constants, textures, and draw state.
2. Disassembles microcode with ReXGlue's shader analyzer.
3. Reconstructs important material behavior in project-owned HLSL.
4. Validates native output against the emulated renderer and offline captures.
5. Groups known materials into a bounded set of native shader families.

On D3D12, embedded HLSL is compiled at runtime and its DXBC is cached by a
content-derived key. Vulkan uses offline-compiled SPIR-V for the same HLSL
entry points and variants.

BFBC2 should use the same process while taking advantage of Frostbite
DBX/material metadata and similarities with the PC data. Unknown materials
must remain diagnosable and fall back rather than silently rendering as a
plausible but incorrect substitute.

### Deterministic bring-up

Skate's demo-path component is one of the most directly useful patterns. It:

- Hooks named frontend state transitions.
- Completes the intro movie at the title's own movie-update point.
- Injects synthetic controller input.
- Waits for an explicit guest gameplay-presence value.
- Runs scripted input after gameplay settles.
- Stops its worker thread cleanly during shutdown.

BFBC2 now follows the same separation:

- `src/bfbc2_gameplay_test.cpp` owns the test-only campaign monitor and stock
  single-player startup call.
- `scripts/Start-GameplayTest.ps1` owns the temporary
  `XenonGameSettings.cfg`, refuses to overwrite an existing override, waits
  for the game process, and removes only an unchanged file that it created.
- The launcher enables Splash/menu/movie bypass, native-resolution emulation,
  30 FPS pacing, and presenter cadence logging.

BFBC2 still needs an authoritative gameplay-state signal and a scripted
movement/look verification sequence. Process liveness, loading threads, and
video playback are not sufficient proof that gameplay has been reached.

### Debugging and parity tools

Skate's native-render development uses:

- Live native/emulated switching and a visible active-renderer indicator.
- Paired native/emulated screenshots.
- Bounded draw, constant-bank, buffer, and guest-memory captures.
- Offline Xenos microcode disassembly.
- Frame-scoped scene-ring history.
- Synthetic camera motion and animation-pose signal recording.
- Per-stage CPU and GPU timings.
- Content fingerprints and bounded GPU-resource caches.

BFBC2 should add these incrementally. The first useful deliverable is a
bounded emulated-frame capture containing frame boundaries, render targets,
draws, shader identities, constants, texture fetches, and vertex/index
bindings. A complete debug overlay is not required before the first capture.

### Frame pacing

Skate distinguishes:

- Guest frame production at the title's Swap boundary.
- Emulated/native GPU work.
- Host presenter cadence.
- Display refresh and VRR behavior.

Its title-specific limiter uses an absolute schedule so sleep error does not
accumulate. BFBC2 targets 30 FPS, so validation must independently measure
guest gameplay swaps and host presents. A presenter reporting 30 updates per
second does not prove that gameplay, camera, or simulation state advanced 30
times.

### Input, audio, and platform support

Most portable behavior is supplied by the shared ReXGlue fork:

- XInput and SDL controller backends.
- Mouse/keyboard controller emulation.
- Audio and XMA host systems.
- D3D12, Vulkan, and MoltenVK support.
- Settings, keybind, profile, content-device, and portable-path support.

Skate's project layer mainly adds title-specific UI, installer behavior,
input gating, and automation. It does not provide a separate renderer-neutral
audio or networking implementation for BFBC2 to adopt.

### Licensing and content boundary

The ReXGlue fork used by both projects carries its permissive license in the
[SDK repository](https://github.com/mchughalex/rexglue-skate3/blob/7eb0faf7787f5e01333c228b8e3f03c32f7295ea/LICENSE).
BFBC2 directly uses and modifies that SDK under those terms.

A dependency's license does not automatically set the license of unrelated
application-owned source. The surveyed Skate application revision did not
contain a separate root license file, so BFBC2 directly reuses SDK interfaces
and independently implements the applicable architecture and title-specific
behavior rather than copying Skate's game-specific source.

Both projects keep retail executable data, assets, generated recompilation
output, DLC, and title-update payloads out of source control. Installer and
tooling code operates on files supplied by the user.

### Adopted and deferred patterns

Adopted now:

- Exact Skate ReXGlue fork and SDK revision.
- Reproducible SDK patches.
- Separate deterministic gameplay-test component.
- Safe temporary test-settings launcher.
- Guest-thread safe-point scheduling for the stock campaign call.
- Presenter cadence logging during the 30 FPS gameplay test.
- Per-revision code-generation configuration.

Adopt after rendered gameplay is stable:

- Bounded guest draw/state capture.
- Live native/emulated toggle and renderer indicator.
- Paired A/B screenshots.
- D3D12-first native diagnostic output.
- BFBC2 material-family HLSL and D3D12 shader caching.
- Offline SPIR-V and Vulkan after D3D12 correctness.
- Emulated-pass suppression only after per-pass validation.

Do not transfer directly:

- Skate guest addresses and structure offsets.
- Skate mesh, palette, entity, or frontend hooks.
- Skate material classifications and shader implementations.
- Skate-specific suppression pitch rules.
- Skate's assumptions about a single main executable and EAWebKit.

## ReGPU and GPU performance survey

Assessed: 2026-11-02. Question: is ReGPU a viable or easier way to get better
performance than ReXGlue's emulated Xenos path?

**Decision: continue with the
[native rendering plan](./Implementation/NativeRenderingPlan.md) on ReXGlue.**
ReGPU stays a reference for MIT-licensed ideas. It is not an integration
target.

Surveyed revisions:

- [PGR4-ReGPU `dd2f4dd1`](https://github.com/zer0ducksgiven/PGR4-ReGPU/tree/dd2f4dd19fdbb128020cdc96cce231c49c7a9bf2),
  which vendors ReGPU under `thirdparty/ReGPU`.
- [ReGPU `5924641b`](https://github.com/zer0ducksgiven/ReGPU/tree/5924641be58ed9ad7baefc54d44f40e61c9323cc).
- [ForzaHorizon1-ReImagined `a27387e4`](https://github.com/FH1-ReImagined/ForzaHorizon1-ReImagined/tree/a27387e45a5187089a748f12c98af72045408bf9)
  (ReXGlue).
- [RecompiledHaloReach `329148bb`](https://github.com/Dyotson/RecompiledHaloReach/tree/329148bb156e0710bcf7f89ced1044461ea7f18f)
  (ReXGlue).
- [pgr4-native `89705a9b`](https://github.com/safzanpirani/pgr4-native/tree/89705a9bef1a6e23ffcbde1a5d064c5eb4254dec)
  (ReXGlue).

### What ReGPU is

ReGPU replaces the Xenos GPU emulator; it is not a scene renderer. Like
ReXGlue's emulated path, it executes the guest PM4 command stream. It
translates Xenos microcode to HLSL compiled with fxc and maps EDRAM surfaces
onto D3D12 render targets. It therefore competes with ReXGlue's emulated
backend, not with the BFBC2 native renderer.

Design points relevant to performance:

- Draw recording on worker threads, with early fences.
- A command-stream lookahead that predicts upcoming shaders and pipelines.
- Resolves that stay on the GPU.
- Disk-cached shaders and pipelines, plus optional ahead-of-time compilation
  of every shader found in the game files.

The project logs report PGR4 gains on a Ryzen 5800X, for example 116 to about
155 fps on one starting grid. These are single-title measurements without a
ReXGlue comparison on the same scene.

### Constraints for BFBC2

- **Backend.** D3D12 only. The native rendering plan requires Vulkan parity.
- **Accuracy trade-offs.** These conflict with the stale-texture and resolve
  defects investigated in [Rendering](./Rendering.md#mission-2-rendering-investigation):
  - Memexport writes are dropped by the shader translator.
  - Large textures are change-checked with a sampled hash: every 64th dword
    plus the ends.
  - Resolves are written back to guest memory only when the host requests
    it.
- **Resolution.** The internal render size is fixed at 1280x720 (`kWidth` and
  `kHeight` in `renderer.cpp`). This matches the guest output observed in
  BFBC2 smoke runs.
- **Coverage.** Proven on Forza Motorsport 2, Forza Motorsport 4, and PGR4.
  New titles are brought up through per-title shader rewrites and resolve
  write-back rules. No Frostbite title has been tested.
- **Integration.** A `REGPU_GUEST_ABI=rexglue` build exists: the ReXGlue kernel
  keeps the `Vd*` exports and forwards them to `regpu::driver`, and ReGPU
  handles ReXGlue's `XE_SWAP` packet. No public ReXGlue project using this
  mode was found. BFBC2 would need its own `IGraphicsSystem` adapter for
  register MMIO and the `Vd*` calls. It would also need host callbacks for
  physical allocation, guest-callable threads, interrupt dispatch, and the
  interrupt lock, plus window handoff.
- **What would be lost.** The SDK graphics memory and readback fixes, texture
  overrides, the native-output callback and `nrhi` used by the BFBC2 native
  renderer, the native-render observers, resolution scaling, and Vulkan.

### ReXGlue performance evidence

None of these measurements are from BFBC2.

- **ForzaHorizon1-ReImagined** (`docs/perf.md`): races were bound by the
  emulated GPU's command-processor thread. RecompiledHaloReach SDK patches
  0028-0032 raised a seven-car race from about 41.5 to 59.7 fps, at a 60 fps
  cap. Patches 0036, 0038, and 0039 raised a race at 144 Hz from 72.8 to
  97.2 fps. The project also adapted ReGPU's lookahead as a ReXGlue
  pipeline-lookahead patch.
- **RecompiledHaloReach** (`docs/sdk_patches.md`) documents each patch.
  Patches that are not specific to Vulkan:

  | Patch | Change |
  | --- | --- |
  | 0029 | Type-0 register writes as ranges; −30% command-processor CPU per draw |
  | 0030 | `WAIT_REG_MEM` wakes on the guest vblank instead of sleeping 1 ms |
  | 0031 | Already-valid shared-memory requests skip the global lock |
  | 0032 | An unchanged fetch-constant rewrite keeps its bindings |
  | 0039 | `clear_memory_page_state` off by default; the pinned Skate fork already defaults it off |

  Patch 0028 is Linux-specific.
- **pgr4-native** (`docs/pgr4-perf-plan.md`): a native D3D-hook renderer took
  6.99 ms per frame against 7.94 ms for ReXGlue's Xenos path, 12.6% less,
  because game code dominated the frame. Enabling the recompiler's
  register-as-local options cut 17.9% on their own.

### Applying this to BFBC2

- No valid BFBC2 performance baseline exists yet. The recorded 66.67 ms per
  swap equals a 15 fps vblank multiple. The launchers default to the
  `win-amd64-debug` preset.
- [bfbc2_recomp_manifest.toml](../bfbc2_recomp_manifest.toml) enables none of
  the register-as-local code-generation options that the pinned SDK supports
  (`cr_as_local`, `non_volatile_as_local`, and related options).
- The vertex-buffer residency fix in
  [rexglue-graphics-memory-and-readback.patch](../patches/rexglue-graphics-memory-and-readback.patch)
  requests shared-memory ranges under the global lock on every draw. Reach
  0031 targets the same cost for pages that are already valid.

Follow-ups that do not change the native rendering plan, in order:

1. Measure the deterministic SP_02 route on a Release or RelWithDebInfo
   build. Record per-thread CPU for the command processor, game main thread,
   and render thread, plus GPU time and draw counts.
2. A/B the register-as-local code-generation options.
3. Port the applicable Reach patches one at a time with A/B runs, pairing
   0031 with the BFBC2 residency fix.
4. Consider ReGPU's lookahead (MIT) if pipeline-creation hitches appear.
5. Run a time-boxed ReGPU spike only if the command processor remains the
   limit after steps 1-3, and only as an isolated experiment.

### Licensing

- ReGPU and PGR4-ReGPU are MIT. PGR4-ReGPU added its root `LICENSE` on
  2026-11-02 (commit `4166b2d`); earlier revisions had no repository-wide
  grant. Copied code must retain the notice, as the
  [native rendering plan](./Implementation/NativeRenderingPlan.md#reference-and-licensing-boundary)
  requires.
- RecompiledHaloReach and pgr4-native are MIT.
- ForzaHorizon1-ReImagined is GPL-3.0. Treat its source and patches as
  reference only; port equivalent changes from the MIT Reach originals.

## Save and storage-device survey

Surveyed 2026-11-02 while investigating why BFBC2 checkpoints never save.
No surveyed port is a Frostbite title, and none needed to unblock a save that
never reached storage. The shared lesson is that a title saves only after its
own memory-card code has a storage device on record, and that choice is
normally made in the Press Start flow.

| Project | Finding |
|---|---|
| [MW2 recompiled](https://github.com/PaulCombal/mw2-recompiled/blob/HEAD/docs/saves.md) | The memcard code keeps one device word per controller; zero means "nobody chose" and puts the selector in front of the player. The console remembers the choice in the profile, so the port hooks `Memcard_InitializeSystem` and fills empty entries with device 1. `XamShowDeviceSelectorUI` must return `ERROR_IO_PENDING`; any other result, success included, is "the player refused". The title refuses to save if `XamContentGetDeviceData` reports too little free space. Create-always and truncate must empty the package first. |
| [SSF2T HD Remix](https://github.com/saulob/ssf2t-hd-remix-recompiled/blob/HEAD/docs/save-and-achievements.md) | No project code: the stock frontend calls the device selector, and ReXGlue's content manager handles the rest. |
| [Ridge Racer 6](https://github.com/Sirhalo23/RidgeRacer6-Recompilation/blob/HEAD/docs/SDK-NOTES.md) | ReXGlue answers an open of a missing package with `ERROR_PATH_NOT_FOUND`; RR6 accepts only `ERROR_FUNCTION_FAILED` (0x65B) as "no save yet" and treats anything else as a broken device. |
| [DPRecomp](https://github.com/LittleBitUA/DPRecomp/blob/HEAD/docs/CHANGELOG.md) | The save routine treats every error except "device not connected" and "write protected" as "not finished yet" and polls forever. |
| Dead Rising 2 (`docs/gotchas.md`) | The storage-device-selector path ran only in captures whose drive went through the frontend. |
| Skate 3, Army of Two, Forza Horizon | No save gating work: Army of Two's content-manager changes overlay DLC files; Forza Horizon's work is its own encrypted save format. |

BFBC2's SDK already writes device 1 from the selector, returns
`ERROR_IO_PENDING` through `xeXamDispatchHeadless`, and reports 3 GB free on
the dummy hard disk. The RR6 error-code mismatch may matter once BFBC2 reaches
storage. Unlike MW2, BFBC2 selects a device lazily inside each storage
operation, so preselecting one does not by itself make a save start; see the
[handoff](../handoff.md).

## Next survey

The next project survey should test these conclusions against another Xbox 360
recompilation with multiple dynamic XEX modules. The native rendering and GPU
performance survey above covers racing titles only; patterns should not be
generalized from them or from Skate alone.
