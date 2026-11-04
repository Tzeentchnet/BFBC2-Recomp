# ReGPU TODO

Last updated: 2026-11-03. Branch: `regpu-spike` (not merged to `main`).

This list tracks what to do next on the ReGPU experiment. It is drawn from
[ReGPUPlan.md](./docs/Implementation/ReGPUPlan.md), which is the reference
for every decision, contract, and gate below. The evidence and run logs go in
the plan; this file holds the order and the exit criteria. Update both when an
item changes, and delete items here once they are done.

## Where things stand

- The feasibility plan is written and audited. Pins: standalone ReGPU
  `57143cb7` (MIT, implementation source), PGR4-ReGPU `f9ee9401` (operational
  reference only), FH1-ReImagined PR 622 (GPL-3.0, behavioral reference only;
  do not copy code).
- No ReGPU code, CMake option, dependency, SDK patch, or script exists yet.
- Existing pieces that R0 and R5 can reuse instead of rebuilding:
  - stick scripts (`src/bfbc2_stick_script.h`, `Start-GameplayTest.ps1
    -StickScript -StickScriptAfterIntroSeconds`) and the intro skip;
  - `-ReadbackResolve`, `-DisableTextureOverrides`, `-ResolutionScale`,
    `-NativeRenderMode off`, and `-TraceGpuFrameAfterIntroSeconds` on
    `Start-GameplayTest.ps1`;
  - the D3DX shader-container and microcode parser in
    `src/bfbc2_shader_database.{h,cpp}`;
  - the pass census in `src/bfbc2_pass_census.{h,cpp}`.
- Missing tooling that the plan depends on: guest-state digest,
  presented-frame digest, frame-time percentile reporting, per-thread CPU
  reporting, and a memory-export (`eA`/`eM`) census.

## Rules for every item

- ReXGlue D3D12/Vulkan stays the default and the oracle. With
  `BFBC2_ENABLE_REGPU=OFF`, normal builds must not fetch, compile, link, or
  package ReGPU.
- Never copy PGR4 seeds, shader hashes, fence policy, budgets, environment
  defaults, or hooks. Never copy FH1-ReImagined adapter code.
- Never commit game-derived shaders, captures, or pipeline data.
- SDK changes go through a patch in `patches/` applied by
  `scripts/Initialize-Sdk.ps1`, never as untracked submodule edits.
- A dropped draw, failed shader, missing memory export, or placeholder counts
  as a failure until it is classified in the plan.
- Record adapter, driver, preset, and ReGPU revision with every result.

## Time-box

R1-R4 plus the first stable SP_02 gameplay frame have **ten working days**.

- [ ] Write the R1 start date here and in the plan when R1 begins:
      `start: ____`, `deadline: ____`.

R0 runs in parallel and is outside the time-box, but its memory-export
census must be finished before the R4 gate is evaluated.

## Next (in order)

R0, R1, and R2 can proceed in parallel. If one worker does them serially,
take R1 first (cheapest, answers "does it build"), then R2, with R0 measurement
runs in the gaps between builds.

### 1. R1: pin dependencies and prove the isolated build

- [ ] Add `BFBC2_ENABLE_REGPU` (default `OFF`) to `CMakeLists.txt`. Fail at
      configure time with an explicit message on any non-Windows-AMD64 or
      non-Clang preset (`win-arm64-*`, Linux).
- [ ] Add `third_party/ReGPU` pinned to `57143cb7`. Fetch only when the option
      is on.
- [ ] Pin or reproducibly fetch the exact FidelityFX source that revision
      expects; set `REGPU_FFX` to its `Kits/FidelityFX` folder. Do not take it
      from PGR4.
- [ ] Configure ReGPU with `REGPU_GUEST_ABI=rexglue`,
      `REGPU_REXGLUE_DIR=<pinned SDK>` (must provide
      `include/rex/ppc/context.h`), `REGPU_FSR3=OFF`, `REGPU_DLSS=OFF`.
- [ ] Require `py -3` at configure time when the option is on.
- [ ] Build ReGPU's link-check target.
- [ ] Add ReGPU and FidelityFX licenses and exact revisions to
      `THIRD_PARTY_NOTICES.txt`.
- [ ] Document `py -3`, the FidelityFX headers, `d3dcompiler_47.dll`, and the
      extra link libraries (`onecore`, `ws2_32`, `winmm`, `synchronization`) in
      [SdkSetup.md](./docs/Implementation/SdkSetup.md).
- [ ] **Done when:** `win-amd64-debug` and `win-amd64-relwithdebinfo` build
      with the option on; ARM64/Linux fail at configure with the message; a
      clean build with the option off has the same targets and runtime files
      as `main` (diff the target list and the output directory).

### 2. R2: SDK graphics-system abstraction patch

Create `patches/rexglue-graphics-system-abstraction.patch`. See the plan's
"ReXGlue abstraction work".

- [ ] Add ring setup, read-pointer writeback, interrupt callback, and shader
      storage operations to `IGraphicsSystem`; implement them in the existing
      `GraphicsSystem`.
- [ ] Make `xboxkrnl_video.cpp` call the interface instead of casting to
      `GraphicsSystem`.
- [ ] Remove or guard (checked `dynamic_cast` or interface method) the
      concrete casts in `ReXApp` for provider, presenter, overlays, and
      shader-cache setup.
- [ ] Define `has_presentation()` / `SetupPresentation` for a graphics system
      with no ReXGlue provider or presenter. Injection already works through
      `ReXApp::OnPreSetup` replacing `RuntimeConfig::graphics`; do not add a
      new injection point. No ReGPU types in the SDK.
- [ ] Add focused SDK tests with a minimal fake `IGraphicsSystem`.
- [ ] Add the patch to `scripts/Initialize-Sdk.ps1` in the right order
      relative to `rexglue-primary-ringbuffer-handoff.patch` and the other
      graphics patches.
- [ ] **Done when:** no unchecked cast from an injected `IGraphicsSystem` to
      `GraphicsSystem` remains on the ReGPU-reachable path; D3D12 and Vulkan
      startup, overlays, shader storage, and shutdown are unchanged (existing
      tests plus a deterministic `Start-GameplayTest.ps1` launch per backend);
      reapplying all patches to a clean pinned SDK succeeds. If the full SDK
      rebuilds every time, run `ninja -t recompact`.

### 3. R0: oracle and measurement baseline (parallel, outside time-box)

- [ ] Define the measurement profile as a separate mode or script, not by
      changing `Start-GameplayTest.ps1` defaults: no present limiter
      (`--vblank_no_vsync_use_present_limiter` off), identical vsync and frame
      cap on every backend, `resolution_scale=1` with no per-axis scale,
      `-DisableTextureOverrides`, native rendering off, recorded
      `readback_resolve` mode.
- [ ] Define a fixed SP_02 route as a committed stick script that starts
      after the confirmed intro skip.
- [ ] Add a guest-state digest over a named set of guest state at fixed swap
      indices, and a presented-frame digest. Write down which state is in the
      set and why.
- [ ] Add reporting for frame count, median/p95/p99 frame time, per-thread
      CPU (command processor, its workers, game thread), GPU time, draw and
      resolve counts, upload traffic, and peak dedicated/shared memory.
      Missing values are reported as missing, not zero.
- [ ] Run the route at least five times on ReXGlue D3D12 and five on Vulkan
      in RelWithDebInfo. Report run-to-run noise for every timing field.
- [ ] Capture the full-screen resolve sequence, fences, queries, and CPU
      reads of resolved ranges (start from `-TraceGpuFrameAfterIntroSeconds`).
- [ ] Memory-export census on ReXGlue: per shader, count draws with
      `eA`/`eM` exports, find the destination ranges, and trace whether the CPU
      or a later draw reads them. **Must finish before the R4 gate.**
- [ ] Record visible defects of the ReXGlue baseline.
- [ ] **Done when:** repeat runs give identical guest-state digests at the
      checkpoints, or the nondeterminism is characterized and a tolerance is
      written into the plan's R5 gate; every measurement field is populated
      or marked missing; every exporting shader has a named consumer or
      evidence that none exists; captures support a first writeback policy and
      scene-boundary hypothesis. Then re-estimate R0's effort in the plan.

### 4. R3: BFBC2 ReGPU host adapter

Needs R1 and R2. Follow the plan's "Host adapter contract" table exactly.

- [ ] Add `src/bfbc2_regpu_graphics_system.{h,cpp}` implementing
      `IGraphicsSystem`: memory (`virtual_membase`, `SystemHeapAlloc`,
      64 KiB physical heap, `physicalSection = nullptr`), `XHostThread` with
      `PPCContext`, PCR, `ExecuteInterrupt` dispatch, interrupt-lock callbacks
      as no-ops that call `XThread::SetActiveCpu(cpu)`, register MMIO,
      refresh rate from `VdQueryVideoMode`, window handle, and cache root.
- [ ] Register MMIO `0x7FC80000-0x7FC8FFFF` to `regpu::driver`
      `ReadRegister`/`WriteRegister`.
- [ ] Route `VdSetGraphicsInterruptCallback`, `VdInitializeRingBuffer`, and
      `VdEnableRingBufferRPtrWriteBack` through the interface.
- [ ] Call `regpu::Start` from `SetupGuestGpu`, after the host window exists.
      Base config: `enhance=false`, `msaa=1`, `aspectW=aspectH=0`,
      `upscaler=Off`, default `uploadRingMB`.
- [ ] Cache root: `cache/regpu/<ReGPU revision>/<title id>/`; never shared
      with ReXGlue.
- [ ] Add `src/bfbc2_regpu_settings.{h,cpp}` and
      `tests/bfbc2_regpu_settings_test.cpp`: `bfbc2_gpu_system=rexglue|regpu`,
      default `rexglue`; reject `regpu` when not compiled and reject Vulkan.
- [ ] Add `scripts/Start-ReGPUTest.ps1`: selects ReGPU without touching saved
      player settings, clears all ambient `REGPU_*` variables, sets only named
      switches, and requires an explicit switch for `REGPU_DEBUG`. Do not
      expose ReGPU in the launcher (that is R10).
- [ ] When ReGPU is selected, skip native-renderer, draw-observer, and
      texture-override registration with an explicit log line.
- [ ] Log once: active renderer, ReGPU revision, adapter, driver, output
      size, and every `REGPU_*` switch in effect.
- [ ] Shutdown gate: an adapter flag set when shutdown begins that makes
      `guestCall` and new guest-thread work logged no-ops. Log that ReGPU has
      no stop-and-join API.
- [ ] After the first `driver::SetRefreshRate`, reinstall a `std::terminate`
      handler that writes BFBC2's abort report (see `src/main.cpp`) and
      appends ReGPU's `currentStack`.
- [ ] Enable only the diagnostic callbacks (`onSwap`, `slowFrame`,
      `logThreadStacks`, `currentStack`, `cpuUsage`). Leave
      `resolveWriteback`, `rewriteShader`, `onDraw`, `clearBeforeDraw`,
      `staticShaders`, and `pipelineSeed` unset.
- [ ] Log callback and allocation failures with size, alignment, and address
      class. Initialization failure is fatal for the launch; no fallback to
      ReXGlue after guest execution starts.
- [ ] **Done when:** ReGPU starts on the existing host window and receives
      MMIO and ring traffic; Default.xex reaches its first swap with no device
      error or silent draw skip; closing saves caches, makes no guest call after
      shutdown begins, and adds no new unhandled exception; a forced
      `std::terminate` still writes the abort report.

### 5. R4: executable and ring lifecycle (ten-day gate)

- [ ] Run Default.xex -> Splash.xex -> Game.xex in the normal sequence.
- [ ] Log and verify each ring base, size, read/write pointer, generation, and
      interrupt-callback transition. ReXGlue's handoff patch does not apply to
      ReGPU; verify ReGPU's own reset on the real Splash-to-Game handoff.
- [ ] Verify guest vblank pacing and read-pointer writeback.
- [ ] Add a hang watchdog reporting the last ring packet, wait reason,
      callback, and renderer state; include `slowFrame` and
      `logThreadStacks` output.
- [ ] Run the title screen, the loading transition, and the deterministic
      SP_02 launch.
- [ ] Compare ReGPU's memory-export counts on the route with the R0 census.
- [ ] **Gate (by the deadline above):** one stable, correctly presented SP_02
      gameplay frame; Splash-to-Game ring replacement with no stale packets;
      R0 census shows no required export consumer and ReGPU's counts match it;
      remaining failures are bounded to named shader, resolve, texture, or
      synchronization cases.
- [ ] **If the gate fails:** park ReGPU, keep the logs as evidence, write the
      outcome into the plan, and stop. Do not start R5.

## Later phases (only after the R4 gate passes)

Each phase's tasks and gate are in the plan. Expand them here when the phase
before them is done.

- **R5 correctness** (needs R0 digests and profile): translator census of the
  2,767 SP_02 `Single.res` shader containers (reuse the shader-database
  parser; commit no game data), draw/resolve count comparison with the oracle,
  full texture hashing first, narrowest traced `resolveWriteback` policy,
  per-level export census, validation of title through SP_02 and shutdown.
- **R6 performance**: five runs per backend under the R0 profile; pass needs
  at least 15% less GPU-emulation CPU and 10% better p99 than the best
  ReXGlue backend, no median regression above 3%, all above noise. If it
  fails, keep generic findings as ReXGlue research and stop maintaining
  ReGPU.
- **R7 warm-up**: BFBC2-only static shader list and pipeline manifest, atomic
  revisioned caches, `bootScreen` progress UI.
- **R8 FSR 1**, then **R9 FSR 3/DLSS super resolution** (explicit BFBC2
  scene-resolve boundary, not the first full-screen resolve; no frame
  generation).
- **R10 hardening**, if approved: real stop-and-join, plugin decision,
  launcher Developer-tab exposure, `REGPU_DEBUG` policy, hardware matrix,
  packaging and `d3dcompiler_47.dll` decision.

## Not ReGPU work

Existing ReXGlue rendering defects (tracked in the handoff and
[KnownIssues.md](./docs/Implementation/KnownIssues.md)) and the native
renderer ([TODO_NATIVERENDERING.md](./TODO_NATIVERENDERING.md)) are separate
tracks. Record ReXGlue defects in the R0 baseline, but do not fix them here.
