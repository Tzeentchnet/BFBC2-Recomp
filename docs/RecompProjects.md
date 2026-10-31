# Xbox 360 Recompilation Project Survey

Last verified: 2026-10-31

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

## Next survey

The next project survey should test these conclusions against another Xbox 360
recompilation with either multiple dynamic XEX modules or a native rendering
path. Patterns should not be generalized from Skate alone.
