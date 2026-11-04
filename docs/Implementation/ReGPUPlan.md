# BFBC2 ReGPU Feasibility and Integration Plan

Last updated: 2026-11-03

Status: proposed, default-off experimental track. ReXGlue D3D12/Vulkan remains
the default renderer and visual oracle. This plan does not replace the
[native rendering plan](./NativeRenderingPlan.md), whose long-term purpose is
to remove Xenos emulation through Frostbite-specific scene reconstruction.

Related documents:

- [Rendering](../Rendering.md)
- [Recompilation project survey](../RecompProjects.md#regpu-and-gpu-performance-survey)
- [Native rendering vertical-slice plan](./NativeRenderingPlan.md)
- [Graphics settings and resolution scaling](./GraphicsSettings.md)
- [Gameplay and regression testing](./Testing.md)
- [Known issues and investigations](./KnownIssues.md)

## Decision

ReGPU is a credible feasibility target because current standalone ReGPU has an
explicit ReXGlue guest ABI and FH1-ReImagined has demonstrated a working
ReXGlue host adapter. It is not a native Frostbite renderer: it still consumes
the Xenos PM4 stream, translates Xenos shaders, models EDRAM, and preserves
guest-visible GPU behavior.

The approved experiment is therefore:

1. Keep the existing ReXGlue D3D12 and Vulkan paths unchanged and available.
2. Add ReGPU only behind a Windows AMD64 build option and startup-only
   selection, both off by default.
3. Time-box host integration (R1-R4) and the first stable SP_02 gameplay frame
   to ten working days. The R0 baseline runs in parallel, outside the
   time-box, because it builds digest and census tooling that does not yet
   exist.
4. Continue only when correctness and measured performance gates pass.
5. Evaluate spatial and temporal upscaling only after base rendering parity.

Do not migrate BFBC2 from ReXGlue to XenonRecomp. ReGPU's ReXGlue ABI removes
the only renderer-related reason to take on that runtime migration.

## Reference hierarchy and provenance

### Game-agnostic implementation

The implementation source of truth is
[zer0ducksgiven/ReGPU `57143cb7`](https://github.com/zer0ducksgiven/ReGPU/tree/57143cb79e8dd4de7b776c70867313cd0b1862f2)
(MIT):

- [`CMakeLists.txt`](https://github.com/zer0ducksgiven/ReGPU/blob/57143cb79e8dd4de7b776c70867313cd0b1862f2/CMakeLists.txt)
  defines `REGPU_GUEST_ABI=rexglue`, optional FSR 3 and DLSS builds, and the
  Clang/D3D12 requirements.
- [`include/regpu/regpu.h`](https://github.com/zer0ducksgiven/ReGPU/blob/57143cb79e8dd4de7b776c70867313cd0b1862f2/include/regpu/regpu.h)
  defines the renderer configuration and host callback contract.
- [`include/regpu/driver.h`](https://github.com/zer0ducksgiven/ReGPU/blob/57143cb79e8dd4de7b776c70867313cd0b1862f2/include/regpu/driver.h)
  is the ReXGlue-facing bridge for ring setup, interrupts, refresh rate, live
  switches, and register MMIO.
- [`src/gpu/renderer.cpp`](https://github.com/zer0ducksgiven/ReGPU/blob/57143cb79e8dd4de7b776c70867313cd0b1862f2/src/gpu/renderer.cpp)
  implements D3D12 rendering, resolves, texture caching, frame pacing, and the
  temporal-input reconstruction.
- [`src/gpu/hlsl.cpp`](https://github.com/zer0ducksgiven/ReGPU/blob/57143cb79e8dd4de7b776c70867313cd0b1862f2/src/gpu/hlsl.cpp)
  contains the game-agnostic Xenos-to-HLSL translator and records unsupported
  memory exports.
- [`src/gpu/fsr3.cpp`](https://github.com/zer0ducksgiven/ReGPU/blob/57143cb79e8dd4de7b776c70867313cd0b1862f2/src/gpu/fsr3.cpp)
  and [`src/gpu/dlss.cpp`](https://github.com/zer0ducksgiven/ReGPU/blob/57143cb79e8dd4de7b776c70867313cd0b1862f2/src/gpu/dlss.cpp)
  show the optional temporal-upscaler inputs and vendor runtime boundaries.

Pin this exact standalone revision for the spike. Do not begin from a
title-vendored fork. It was the repository head when this plan was audited.

The [native rendering plan](./NativeRenderingPlan.md#reference-and-licensing-boundary)
records older ReGPU `5924641b` and PGR4-ReGPU `752dcff7` revisions as
algorithm references for its own delivery. Those pins do not govern this plan,
and these pins do not govern that one.

### PGR4 operational reference

[PGR4-ReGPU `f9ee9401`](https://github.com/zer0ducksgiven/PGR4-ReGPU/tree/f9ee9401f738e9f30d6e16e97c6b43a19356454c)
is the primary title-integration reference:

- [`src/regpu_host.cpp`](https://github.com/zer0ducksgiven/PGR4-ReGPU/blob/f9ee9401f738e9f30d6e16e97c6b43a19356454c/src/regpu_host.cpp)
  configures ReGPU, fills the host callback table, starts cache precompilation,
  and enables measured title-specific switches.
- [`thirdparty/ReGPU`](https://github.com/zer0ducksgiven/PGR4-ReGPU/tree/f9ee9401f738e9f30d6e16e97c6b43a19356454c/thirdparty/ReGPU)
  is PGR4's modified renderer copy, not the same source as standalone ReGPU.
- The current integration uses a 256 MiB upload ring because PGR4 menus can
  issue about 5,000 draws per frame.
- Draw workers, early fences, asynchronous command-list splits, lean fetch,
  and direct dynamic buffers are enabled only with PGR4-specific evidence.
- PGR4's current fork adds a 1 GiB texture budget, texture-pool fixes,
  truthful-fence handling, and overwrite diagnostics that are not all present
  in standalone ReGPU. These live in the vendored renderer, not in
  `regpu_host.cpp`; the texture budget was not re-verified for this plan.
- PGR4 forwards ReGPU's interrupt-lock callbacks to a real guest interrupt
  lock. BFBC2's no-op choice below is a deliberate divergence.
- PGR4 currently disables its normal FSR 1 selection because menus were drawn
  at conflicting scales. It does not ship the optional FSR 3 or DLSS builds.

Use PGR4 to identify integration responsibilities and validation hazards.
Do not copy its pipeline seed, shader hashes, fence policy, cache budget,
environment defaults, or gameplay hooks into BFBC2.

### ReXGlue adapter reference

FH1-ReImagined's merged
[ReGPU plugin](https://github.com/FH1-ReImagined/ForzaHorizon1-ReImagined/pull/622)
proves that the ReGPU host contract can be implemented on ReXGlue. That
repository is GPL-3.0, so its adapter is behavioral reference only unless this
project deliberately accepts the license obligation. Implement BFBC2's host
bridge against ReGPU's MIT API and BFBC2's own ReXGlue interfaces.

## Findings that drive this plan

### ReGPU can shorten full-frame bring-up

If BFBC2's command stream is compatible, ReGPU attempts the complete guest
frame without first reconstructing terrain, characters, vehicles, destruction,
water, vegetation, particles, lighting, and UI. This could produce useful
performance and compatibility evidence much sooner than broad native-scene
coverage.

It does not remove Xenos emulation and is D3D12-only. A successful ReGPU path
would be an additional compatibility stack, not completion of the native
renderer or Vulkan parity.

### The host bridge is bounded

BFBC2 already uses Clang and C++23 on Windows. ReGPU checks only that the
compiler ID matches Clang and uses GNU-style flags, so the presets' `clang++`
driver is compatible even though ReGPU's error text names clang-cl. The
remaining host work is:

- abstract the `Vd*` ring and interrupt calls away from ReXGlue's concrete
  `GraphicsSystem`;
- forward the GPU register MMIO range to `regpu::driver`;
- provide guest allocation, `XHostThread`, PCR, and interrupt-dispatch
  callbacks;
- pass the existing host window, cache root, output settings, and refresh rate;
- keep ReGPU mutually exclusive with ReXGlue's native RHI, draw observers,
  texture overrides, and native renderer; and
- preserve Default.xex, Splash.xex, and Game.xex ring-buffer replacement.

Standalone ReGPU already resets the read and write pointers and increments a
ring generation under its ring mutex when a title installs a new ring. BFBC2's
own ring handoff fix lives in ReXGlue's command processor
([rexglue-primary-ringbuffer-handoff.patch](../../patches/rexglue-primary-ringbuffer-handoff.patch))
and does not apply to ReGPU. BFBC2 must still verify ReGPU's behavior across
its actual Splash-to-Game transition.

ReXApp creates the host window after `SetupPresentation` and calls
`Runtime::set_display_window` just before `Runtime::Setup`. The adapter
therefore calls `regpu::Start` from `SetupGuestGpu`, when the window handle is
available. `ReXApp::OnPreSetup` already lets a consumer substitute
`RuntimeConfig::graphics`; the SDK work is removing the unchecked casts, not
adding an injection point.

### In-tree linking has process-wide side effects

ReGPU is a static library that assumes it owns the process:

- The first `driver::SetRefreshRate` call installs a process-wide
  `std::set_terminate` handler, replacing the handler that writes BFBC2's
  abort report ([main.cpp](../../src/main.cpp)).
- Fatal renderer errors call `std::abort()`.
- Live switches are process-wide `REGPU_*` environment variables, some read
  when the library loads. An ambient variable left from another ReGPU title
  silently changes behavior.
- `REGPU_DEBUG` starts a loopback TCP control server, by default on port
  7341, for `tools/regpuctl.py`.
- Its own presenter window exits the process on `WM_CLOSE`. With
  `Config::hostWindow` set, the host owns window messages, but
  `regpu::SetWindowSize` can still resize the host window.
- Runtime shader compilation uses `fxc` through `d3dcompiler_47.dll`.
- The build requires the `py -3` launcher, which generates the FSR 1 header,
  and the FidelityFX headers even when upscaling is off. It links `onecore`,
  `ws2_32`, `winmm`, and `synchronization`.

The adapter must contain or explicitly accept each of these.

### ReXGlue-only tooling is unavailable under ReGPU

ReGPU has no ReXGlue provider, presenter, or ImGui path. When it is selected:

- the Escape runtime-settings menu, the F8 survey dialog used by
  `Start-SurveySession.ps1`, the F2/F3 overlays, and the console overlay are
  unavailable;
- presenter frame statistics and cadence logging are replaced by ReGPU's
  `onSwap`, `slowFrame`, and `cpuUsage` callbacks;
- the gameplay test's one-frame GPU trace and friendly-GPU-memory watch
  require the ReXGlue D3D12 command processor and report themselves
  unavailable; and
- the native renderer, draw observers, and texture overrides cannot run.

Oracle data that depends on these tools must come from ReXGlue runs.

### Correctness risks are title-specific

- ReGPU detects vertex-shader `eA`/`eM` memory exports but drops their writes.
  BFBC2 must prove that no required gameplay or rendering consumer depends on
  them.
- Resolves remain on the host GPU unless the host explicitly requests
  immediate or deferred guest-memory writeback. BFBC2 needs a traced policy.
- Large texture sources use a sampled content hash unless full hashing is
  forced. This can conflict with BFBC2's existing stale-texture defects.
- Fence timing that improves overlap can allow the title to overwrite memory
  before the host GPU consumes it. PGR4 needed overwrite tracing and a revised
  truthful-fence path.
- ReGPU has no complete stop-and-join API. Its current integrations save
  caches and rely on process exit. ReXGlue's `GraphicsSystem` stops dispatching
  guest interrupts once shutdown begins; ReGPU's interrupt and vblank threads
  do not, so they can call into the guest while the runtime is torn down.
- No Frostbite title has established shader, EDRAM, resolve, or temporal
  compatibility.

### Temporal inputs exist, but the boundary is heuristic

ReGPU can provide depth, Halton jitter, reconstructed per-draw motion, history
reset, and scene color to FSR 3 or DLSS. Its default scene boundary is the
first complete full-width 1280x720 color resolve. Frostbite's deferred frame
may contain multiple full-resolution intermediate resolves, so temporal
upscaling requires a BFBC2 resolve census and likely a new explicit
title-supplied boundary hook.

The inspected FSR 3 path is super resolution, not frame generation.

## Goals

- Build standalone ReGPU against BFBC2's ReXGlue ABI without changing normal
  builds.
- Select ReGPU only at process startup and report the active graphics system.
- Render Default/Splash/Game transitions and a deterministic SP_02 frame.
- Record every unsupported shader, memory export, resolve writeback, skipped
  draw, device loss, and title-specific workaround.
- Establish paired ReXGlue D3D12, ReXGlue Vulkan, and ReGPU performance data.
- Decide with evidence whether ReGPU merits a maintained optional backend.
- If base parity succeeds, determine whether spatial FSR, FSR 3, or DLSS can
  receive valid BFBC2 inputs.

## Non-goals

- Replacing ReXGlue as the default graphics system.
- Migrating the recompilation runtime to XenonRecomp.
- Claiming that ReGPU removes Xenos emulation.
- Vulkan, Linux, ARM64, macOS, Steam Deck, or vkd3d-proton support.
- Running the existing BFBC2 native renderer on ReGPU.
- Importing PGR4 shaders, pipeline seeds, title hooks, or settings.
- Enabling asynchronous draw skipping as a correctness fallback.
- FSR frame generation, DLSS frame generation, or shipping vendor runtimes in
  the initial spike.
- Suppressing errors or falling back to ReXGlue after guest execution begins.
- ImGui overlays, the runtime-settings menu, or the survey dialog under ReGPU
  during the spike.

## Proposed architecture

```text
Startup setting: bfbc2_gpu_system=rexglue|regpu
                         |
             +-----------+-----------+
             |                       |
             v                       v
   Existing ReXGlue GraphicsSystem   BFBC2 ReGPU adapter
      D3D12 or Vulkan provider         IGraphicsSystem
             |                       |
             |              regpu::Config + regpu::Host
             |                       |
             |              regpu::driver Vd*/MMIO bridge
             |                       |
             |              standalone game-agnostic ReGPU
             |                       |
             +-----------+-----------+
                         |
                    host window
```

For the feasibility spike, link the adapter and ReGPU in-tree. BFBC2 already
has `RuntimeConfig::graphics`, so a dynamic GPU-plugin ABI is unnecessary for
the first result. Consider a separate `rexgpu-regpu.dll` only after the
backend passes the continuation gates and isolation has a measured benefit.

Proposed project-owned files:

- `src/bfbc2_regpu_graphics_system.h`
- `src/bfbc2_regpu_graphics_system.cpp`
- `src/bfbc2_regpu_settings.h`
- `src/bfbc2_regpu_settings.cpp`
- `tests/bfbc2_regpu_settings_test.cpp`
- `scripts/Start-ReGPUTest.ps1`
- `patches/rexglue-graphics-system-abstraction.patch`

Proposed dependency and cache locations:

- The pinned standalone MIT revision, fetched by
  [`cmake/bfbc2_regpu.cmake`](../../cmake/bfbc2_regpu.cmake) into
  `<build>/_deps/regpu-src` only when `BFBC2_ENABLE_REGPU=ON`. A
  `third_party/ReGPU` submodule was rejected because submodule initialization
  would download it for normal builds.
- FidelityFX SDK v2.4.0 (`7539ae8b`), sparse-fetched into
  `<build>/_deps/fidelityfx-src` with only the FSR 1 shader headers and the
  license. ReGPU does not name a FidelityFX version; v2.0.0 through v2.4.0 all
  have the layout it checks, and v2.4.0 was chosen as the newest.
- `cache/regpu/<ReGPU revision>/<title id>/` for ReGPU-owned shader and
  pipeline caches.

Do not share cache files with ReXGlue or between incompatible ReGPU revisions.

## Configuration contract

Build-time:

- `BFBC2_ENABLE_REGPU=OFF` by default.
- Supported only on Windows AMD64 with Clang and D3D12. Enabling it for any
  other preset, including `win-arm64-*` and Linux, fails at configure time.
- Configure ReGPU with `REGPU_GUEST_ABI=rexglue`.
- Set `REGPU_REXGLUE_DIR` to the pinned SDK tree, which provides
  `include/rex/ppc/context.h`.
- Set `REGPU_FFX` to the exact FidelityFX `Kits/FidelityFX` folder expected by
  ReGPU's FSR 1 shader build. ReGPU requires it even with upscaling off.
- Require the Windows `py -3` launcher when ReGPU is enabled.
- Keep `REGPU_FSR3=OFF` and `REGPU_DLSS=OFF` until the temporal phase.

Startup:

- `bfbc2_gpu_system=rexglue` by default.
- `bfbc2_gpu_system=regpu` is rejected explicitly when ReGPU is not compiled.
- ReGPU requires or internally selects `gpu_backend=d3d12`; Vulkan is rejected.
- The dedicated test script selects ReGPU without changing saved player
  settings.
- The dedicated test script clears ambient `REGPU_*` environment variables
  before launch and sets only switches it names. `REGPU_DEBUG` requires an
  explicit script switch.
- Until R10, only the dedicated test script selects ReGPU. The normal
  launcher, including its Developer tab, does not expose it.

Runtime:

- Output resolution, fullscreen/window ownership, vsync, frame cap, cache
  root, and title are copied into `regpu::Config` before `regpu::Start`.
- `regpu::Start` runs from the adapter's `SetupGuestGpu`, after the host
  window exists.
- `Config::enhance=false`, `msaa=1`, `aspectW=aspectH=0`, and
  `upscaler=Off` during base bring-up. `uploadRingMB` stays at ReGPU's
  default until BFBC2 measurements justify a change.
- The active renderer, ReGPU revision, adapter, driver, output size, and
  every `REGPU_*` switch in effect are logged once.
- After the first `driver::SetRefreshRate` call, the adapter reinstalls a
  `std::terminate` handler that writes BFBC2's abort report and appends
  ReGPU's `currentStack` output.
- A ReGPU initialization failure is fatal for that launch. It must not be
  reported as success or switch graphics systems after guest execution starts.

## Host adapter contract

The adapter must provide:

| ReGPU input | BFBC2/ReXGlue source |
| --- | --- |
| `Host::base` | `Memory::virtual_membase()` |
| `Host::physicalSection` | `nullptr` initially; use the safe copy path |
| virtual allocation | `Memory::SystemHeapAlloc` |
| physical allocation | the 64 KiB physical heap with reserve and commit |
| guest-capable thread | `XHostThread` with the current `PPCContext` |
| current PCR | `XThread::GetCurrentThread()->pcr_ptr()` |
| guest interrupt call | `FunctionDispatcher::ExecuteInterrupt` with the `ThreadState` of the `XHostThread` that owns the `PPCContext` ReGPU passes |
| interrupt lock callbacks | no locking, because `ExecuteInterrupt` holds the global critical region; `interruptLockAcquire(cpu)` calls `XThread::SetActiveCpu(cpu)` to match ReXGlue's dispatch |
| shutdown gate | an adapter flag, set when shutdown begins, that turns `guestCall` and new guest-thread work into logged no-ops |
| register MMIO | `regpu::driver::ReadRegister` and `WriteRegister` |
| ring and interrupt exports | the corresponding `regpu::driver` functions |
| refresh rate | `VdQueryVideoMode` forwarded to `SetRefreshRate` |
| output window | `Runtime::display_window()->GetNativeWindowHandle()` |
| cache root | a ReGPU-specific child of `Runtime::cache_root()` |

Optional callbacks start disabled and are added only with evidence:

- `resolveWriteback`
- `rewriteShader`
- `onDraw`
- `clearBeforeDraw`
- `staticShaders`
- `pipelineSeed`

These diagnostic callbacks may be enabled immediately because they do not
change guest rendering behavior:

- `onSwap` for frame timing;
- `slowFrame`, `logThreadStacks`, and `currentStack` for the R4 watchdog and
  crash reports; and
- `cpuUsage` for R6 per-thread CPU measurement.

`bootScreen` is added with the R7 warm-up progress UI.

## ReXGlue abstraction work

Create one reproducible SDK patch rather than editing the submodule without a
patch record.

The patch must:

1. Add ring setup, read-pointer writeback, interrupt callback, and shader
   storage operations to `IGraphicsSystem`, with implementations in the
   existing `GraphicsSystem`.
2. Change `xboxkrnl_video.cpp` to call the interface instead of casting to
   the concrete `GraphicsSystem`.
3. Remove or guard the concrete casts in `ReXApp` used for provider,
   presenter, overlays, and shader-cache initialization.
4. Define `has_presentation()` and `SetupPresentation` for a graphics system
   that presents without a ReXGlue provider or presenter. Injection already
   works through `ReXApp::OnPreSetup`; ReGPU presents into the host window
   that ReXApp creates after `SetupPresentation`.
5. Preserve existing D3D12 and Vulkan behavior and test the stock path with
   ReGPU disabled.

Prefer interface methods or checked `dynamic_cast` over unchecked casts.
Do not make ReGPU types visible from the SDK.

## Phased work plan

### R0. Establish the oracle and measurement baseline

R0 runs in parallel with R1-R4 and is outside the ten-day time-box. Its
memory-export census must finish before the R4 gate is evaluated.

Tasks:

- Define a measurement profile separate from `Start-GameplayTest.ps1`'s
  defaults, which pace D3D12 at 30 FPS through the D3D12-only present limiter
  and host-clock vblank pacing:
  - no present limiter, and the same vsync and frame-cap policy on every
    backend, mapped to `Config::vsync` and `Config::maxFps` for ReGPU;
  - `resolution_scale=1` with no per-axis draw scale, matching ReGPU's fixed
    1280x720 render base;
  - `-DisableTextureOverrides` and native rendering off; and
  - a recorded `readback_resolve` mode.
- Define a fixed SP_02 input route with a stick script after the confirmed
  intro skip, rather than manual play.
- Add a guest-state digest over a named set of tracked guest state at fixed
  swap indices, plus a presented-frame digest. Neither exists in the current
  tooling.
- Run the route at least five times per ReXGlue backend in RelWithDebInfo.
  Report run-to-run noise for every timing field.
- Record adapter and driver, output size, frame count, median/p95/p99 frame
  time, per-thread CPU for the command processor, its workers, and the game
  thread, GPU time, draw and resolve counts, upload traffic, and peak
  dedicated/shared memory.
- Capture the full-screen resolve sequence, fences, queries, and CPU reads of
  resolved ranges.
- Complete a memory-export census on ReXGlue: count draws with `eA`/`eM`
  exports per shader, identify the destination ranges, and trace whether the
  CPU or a later draw consumes them.
- Record visual defects.

Gate:

- ReXGlue repeat runs produce identical guest-state digests at the chosen
  checkpoints. If they do not, the nondeterminism is characterized and the R5
  digest gate is restated against a measured tolerance before R5 starts.
- Measurement fields are populated; missing data is reported as missing, not
  zero.
- The memory-export census names every exporting shader and either a consumer
  or the evidence that none exists.
- Captures contain enough information to define the first ReGPU writeback and
  scene-boundary hypotheses.

### R1. Pin dependencies and prove the isolated build

Tasks:

- Add the default-off CMake option and pinned standalone ReGPU dependency.
- Pin or reproducibly fetch the required FidelityFX source.
- Build ReGPU's link-check target with the ReXGlue guest ABI.
- Add licenses and exact revisions to the third-party notices.
- Record the `py -3`, FidelityFX header, and `d3dcompiler_47.dll` requirements
  in [SDK setup](./SdkSetup.md).
- Verify that ordinary BFBC2 builds do not download, compile, link, or package
  ReGPU when the option is off.

Gate:

- `win-amd64-debug` and `win-amd64-relwithdebinfo` build with ReGPU on.
- Enabling ReGPU on a `win-arm64-*` or Linux preset fails at configure time
  with an explicit message.
- A clean normal build with ReGPU off has unchanged targets and runtime files.
- No game-derived shaders, captures, or pipeline data enter source control.

R1 results (2026-11-03, Clang 23.1.3, CMake 4.4.4, Windows SDK 10.0.26100).
The R1-R4 time-box started with R1 on 2026-11-03 and ends after
2026-11-16, the tenth working day.

- `regpu_linkcheck` links in `win-amd64-debug` and
  `win-amd64-relwithdebinfo` build directories with ReGPU on, with no
  unresolved symbols. The FSR 1 shader header is generated through `py -3`
  and `fxc`. The full `bfbc2_recomp` build with ReGPU on is deferred to R3,
  because nothing links ReGPU before the adapter exists.
- The pinned SDK lacks `rex/ppc/func.h`, which ReGPU includes for
  `REX_FUNC`. A one-line compatibility header in `cmake/regpu_compat`
  forwards to `rex/ppc/context.h`, so ReGPU builds without modification.
- With the option off, reconfiguring `win-amd64-debug` produced the same
  build-target list as before the change, and nothing ReGPU-related appears
  under `_deps`.
- The ARM64 and Linux rejections are implemented but unverified. On this x64
  host, x64 Clang fails CMake's compiler check for `win-arm64-*` before the
  project runs, and Linux presets do not configure on Windows.
- `fxc` must be on `PATH`, because ReGPU's embed script calls it by name. The
  configure step checks this and names the newest Windows SDK copy it finds.

### R2. Generalize the ReXGlue graphics-system boundary

Tasks:

- Implement and apply the SDK abstraction patch described above.
- Add focused SDK tests with a minimal fake `IGraphicsSystem`.
- Exercise D3D12 and Vulkan startup, overlays, shader storage, and shutdown.
- Update the SDK initialization script to apply the new patch reproducibly.

Gate:

- No unchecked cast from an injected `IGraphicsSystem` to `GraphicsSystem`
  remains on the ReGPU-reachable path.
- Existing D3D12 and Vulkan tests and deterministic launches remain unchanged.
- Reapplying all SDK patches to the pinned clean SDK succeeds.

### R3. Implement the BFBC2 ReGPU host adapter

Tasks:

- Implement memory, thread, PCR, interrupt, MMIO, refresh, cache, and window
  callbacks.
- Register the ReGPU MMIO range `0x7FC80000-0x7FC8FFFF`.
- Route `VdSetGraphicsInterruptCallback`, `VdInitializeRingBuffer`, and
  `VdEnableRingBufferRPtrWriteBack` through the interface.
- Add the startup selector and dedicated test script, including the
  environment scrub.
- Disable BFBC2 native-renderer and texture-override registration when ReGPU
  is selected, with an explicit log explaining why.
- Implement the shutdown gate and the abort-report handler described above.
- Log callback failures and allocation errors with the requested size,
  alignment, and address class.

Gate:

- ReGPU starts on BFBC2's existing host window and receives MMIO and ring
  traffic.
- Default.xex reaches its first swap without a device error or silent draw
  skip.
- Closing the process saves caches, makes no guest call after shutdown begins,
  and does not introduce a new unhandled exception, while the missing ReGPU
  stop API remains explicitly logged.
- A forced `std::terminate` still writes BFBC2's abort report.

### R4. Prove the executable and ring-buffer lifecycle

Tasks:

- Run Default.xex, Splash.xex, and Game.xex in the normal sequence.
- Verify each ring base, size, read pointer, write pointer, generation, and
  interrupt callback transition.
- Verify guest vblank pacing and read-pointer writeback.
- Add a watchdog that reports the last ring packet, wait reason, callback, and
  renderer state before declaring a hang. Use ReGPU's `slowFrame` and
  `logThreadStacks` callbacks for its renderer-side evidence.
- Run the title screen, loading transition, and deterministic SP_02 launch.

Ten-day continuation gate:

- The game reaches one stable, correctly presented SP_02 gameplay frame.
- Splash-to-Game ring replacement succeeds without stale packets.
- The completed R0 memory-export census shows no required consumer, and
  ReGPU's export counts on the same route match it.
- Failures are bounded to named shader, resolve, texture, or synchronization
  cases.

If this gate fails at the end of ten working days, park ReGPU and retain the
logs as research evidence.

### R5. Establish BFBC2 rendering correctness

Tasks:

- Extract the microcode from the 2,767 shader containers in SP_02's
  `Levels/SP_02/shaders/Single.res` and run it through ReGPU's translator
  without committing game data; classify every failure. The containers wrap
  the microcode in a D3DX header, as described in
  [file formats](../FileFormats.md). Repeat the census for each additional
  level as it is validated.
- Compare draw, index, shader, target, and resolve counts with the ReXGlue
  oracle under the R0 measurement profile.
- Start with full texture hashing for correctness. Enable sampled hashing only
  after an A/B proves no stale content.
- Trace which resolved ranges the CPU reads and implement the narrowest
  `resolveWriteback` policy. Immediate writeback requires proof that the guest
  cannot tolerate deferred data.
- Extend the R0 memory-export census to every validated level; stop the
  experiment if a required export cannot be implemented correctly.
- Add exact, revision-gated shader rewrites only after a failing shader and
  the intended console behavior are both established.
- Validate title, menus, loading, SP_01, SP_02, first-person weapon, HUD,
  transparency, collectibles, and shutdown.

Gate:

- No unreported draw, shader, resolve, query, fence, or memory-export omission.
- The fixed SP_02 route completes at least twice, and its guest-state digests
  match the R0 ReXGlue checkpoints exactly or within the tolerance R0
  established.
- Paired captures meet the project's visual acceptance method or every
  remaining difference is classified and explicitly accepted for the spike.
- No renderer workaround is enabled solely because PGR4 enables it.

### R6. Measure and tune performance

Tasks:

- Compare warm-cache ReXGlue D3D12, ReXGlue Vulkan, and ReGPU on the same
  RelWithDebInfo route, output resolution, and R0 measurement profile, with at
  least five runs per backend.
- Record median, p95, p99, and worst frame time; total GPU-emulation CPU; game
  CPU; GPU time; upload/hash time; cache misses; skipped work; and peak memory.
  Total GPU-emulation CPU is the command processor plus every thread that does
  its work: ReXGlue's command-processor and worker threads, or ReGPU's command
  processor, draw, translation, and interrupt threads as reported by
  `Host::cpuUsage`.
- A/B one optimization at a time.
- Evaluate PGR4-derived ideas only after their preconditions are reproduced:
  draw thread, draw workers, early fences, truthful fences, asynchronous
  splits, lean fetch, direct dynamic buffers, texture eviction, and PGO.
- Add overwrite tracing before changing fence completion semantics.
- Derive upload-ring and texture-cache budgets from BFBC2 measurements, not
  PGR4's 256 MiB and 1 GiB values.

Continuation gate:

- Zero device removals and zero newly skipped required draws over five fixed
  runs and a ten-minute free-play run.
- At least 15% lower total GPU-emulation CPU time and at least 10% better p99
  frame time than the best ReXGlue backend for each metric, with no median
  regression above 3%. Each difference must exceed the measured run-to-run
  noise.
- No accepted optimization changes frame/state digests or paired captures.

If ReGPU does not clear this gate, keep the measured generic optimizations as
ReXGlue research and do not maintain a second backend.

### R7. Add shader and pipeline warm-up

Tasks:

- Build BFBC2's static shader list from the user's local shader database.
- Save only hashes, translated cache data, and non-game pipeline state.
- Record a BFBC2 pipeline manifest during validated play; never import PGR4's
  manifest.
- Compile behind a bounded progress UI, through ReGPU's `bootScreen`
  callback, with cancellation and explicit errors.
- Make cache files atomic and revisioned.

Gate:

- A killed first boot cannot leave a success-shaped partial cache.
- A warm run has no shader or pipeline compilation on the measured route.
- First-boot duration and disk use are reported before the feature is exposed.

### R8. Add spatial upscaling

Tasks:

- Validate FSR 1 at 720p-to-1440p and 720p-to-4K.
- Confirm whether HUD and menus are rendered once and at the intended scale.
- Test resize, fullscreen transitions, aspect ratios, and fallback to native
  output.

Gate:

- No duplicate or incorrectly scaled menus/HUD.
- Output dimensions and sharpening are deterministic across resize.
- FSR 1 off remains bitwise equivalent to the accepted base ReGPU path where
  the capture method permits it.

### R9. Prototype FSR 3 and DLSS super resolution

Tasks:

- Add an explicit BFBC2 scene-resolve classifier or a small upstream ReGPU
  host hook; do not rely on the first full-screen resolve.
- Validate depth orientation and range, render size, jitter sign, reset events,
  frame time, exposure, and HUD composition.
- Measure motion coverage for camera, characters, vehicles, weapons,
  particles, foliage, and destruction.
- Count draws without motion variants and classify their visual effect.
- Add reactive/transparency handling if the selected API and content require
  it.
- Enable FSR 3 and DLSS in separate builds with explicit runtime-availability
  errors and native-resolution fallback.
- Review FidelityFX and NVIDIA SDK/runtime redistribution requirements before
  packaging.

Gate:

- No history use across loading, camera cuts, resize, death/respawn, or level
  transitions.
- No systematic ghosting on the validated moving-object corpus.
- HUD and menus remain sharp and are composed once.
- Unavailable DLSS produces an explicit fallback notification, not a black
  frame or a reported DLSS success.
- This phase remains super resolution only. Frame generation requires a
  separate approved plan.

### R10. Production hardening, if approved

Tasks:

- Add a real ReGPU stop-and-join lifecycle upstream or locally with tests.
- Decide whether to retain in-tree linking or move to a versioned GPU plugin.
- Add launcher Developer-tab selection and diagnostics. This is the first
  phase that exposes ReGPU outside the dedicated test script.
- Decide whether the `REGPU_DEBUG` control server remains available, and how
  it is gated.
- Test NVIDIA, AMD, Intel, resize, multi-monitor, device removal, cache
  corruption, low-memory behavior, and installer upgrades.
- Document support boundaries and recovery to the default ReXGlue backend.

Gate:

- Clean shutdown without relying on process termination.
- No change to normal ReXGlue installation, launch, or settings when ReGPU is
  absent.
- Packaging includes every required notice and redistributable, including a
  decision on `d3dcompiler_47.dll`, and no user-owned game data.

## Dependency order

```text
R0 baseline, digests, memexport census ---+--------------+
                                          |              |
R1 dependency build ----+                 v              v
                        +--> R3 host adapter --> R4 gate --> R5 correctness
R2 SDK abstraction -----+                                          |
                                                                   +--> R6 performance
                                                                   +--> R7 warm-up
                                                                           |
                                                    R6 + R7 + R5 ----------+--> R8 FSR 1
                                                                           |
                                                    R8 + temporal census --+--> R9 FSR 3/DLSS
                                                                           |
                                                    accepted R6-R9 --------+--> R10 hardening
```

R0, R1, and R2 may proceed in parallel. The R4 gate needs R0's memory-export
census; R5 and R6 need R0's digests and measurement profile. No optimization,
cache seed, or upscaler phase may bypass R5.

## Validation matrix

| Area | Required checks |
| --- | --- |
| Build off | Existing Windows AMD64, Windows ARM64, and Linux configurations do not fetch or build ReGPU |
| Build on | Windows AMD64 Debug and RelWithDebInfo; ReGPU link check; notices present; explicit configure error on ARM64 and Linux |
| SDK | Fake injected graphics system; stock D3D12/Vulkan setup, overlays, cache init, shutdown |
| Host callbacks | Allocation success/failure, alignment, thread context, PCR, active CPU, interrupt dispatch, MMIO |
| Process hygiene | Ambient `REGPU_*` variables cleared; switches logged; debug server off by default; abort report preserved; no guest call after shutdown begins |
| Lifecycle | Default, Splash, Game ring replacement; title, loading, SP_01, SP_02, shutdown |
| Correctness | Shader census, draw/resolve counts, memexport, writeback, fences, queries, texture changes |
| Performance | R0 measurement profile, uncapped and identical across backends; fixed warm-cache route; at least five repeats with reported noise; ten-minute free play |
| Upscaling | Native, FSR 1, FSR 3, DLSS/DLAA; resize, camera cut, HUD, unavailable runtime |
| Hardware | NVIDIA first; AMD before any broader exposure; record exact adapter and driver |

## Failure and fallback policy

- ReGPU is selected only at startup.
- Setup failure terminates that launch with an actionable error.
- There is no mid-frame or mid-session renderer switch.
- A dropped draw, failed shader, missing memory export, or forced placeholder is
  counted as a failure until explicitly classified.
- ReXGlue remains available on the next launch and is never modified by ReGPU
  cache or settings.
- Experimental relaxations are named, logged, and excluded from acceptance
  measurements.

## Effort estimate

Assuming one developer familiar with the current SDK fork:

- R1-R4, host integration and first gameplay frame: up to ten working days.
- R0, measurement profile, digest tooling, baselines, and memory-export
  census: in parallel with R1-R4 and outside the time-box. Re-estimate it once
  ReXGlue run-to-run determinism has been measured.
- R5-R7, bounded SP_02 correctness, performance, and cache warm-up: two to six
  additional weeks if the first gate succeeds.
- R8-R9, validated spatial and temporal super resolution: two to six
  additional weeks after base parity, depending on Frostbite's resolve
  boundary and motion coverage.
- R10 and broad campaign support: potentially months. Estimate again only
  after SP_01-SP_04 evidence exists.

The experiment is successful even if it is parked, provided it produces a
reproducible compatibility report, measured bottlenecks, and clearly bounded
reasons not to maintain ReGPU.
