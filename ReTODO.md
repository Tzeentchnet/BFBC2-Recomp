# ReGPU TODO

Last updated: 2026-11-04. Branch: `regpu-spike` (not merged to `main`).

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
- R1 is done. The ARM64/Linux rejection check is deferred (see Deferred).
  `BFBC2_ENABLE_REGPU` (default off) in
  [cmake/bfbc2_regpu.cmake](./cmake/bfbc2_regpu.cmake) fetches ReGPU and the
  FidelityFX FSR 1 headers into `<build>/_deps`. `regpu_linkcheck` links in
  Debug and RelWithDebInfo. Setup is in
  [SdkSetup.md](./docs/Implementation/SdkSetup.md#optional-regpu-build).
  Results are under R1 in the plan.
- R2 is done except for a manual shutdown and overlay check (item 1).
  The SDK is re-pinned to the public `7eb0faf`; `Initialize-Sdk.ps1`
  applies every patch there, including
  `rexglue-graphics-system-abstraction.patch`. D3D12 and Vulkan SP_02
  launches against it are unchanged. Results are under R2 in the plan.
- R3 is done. `Start-ReGPUTest.ps1` runs SP_02 under ReGPU through the intro
  skip with 0 skipped draws in Debug and RelWithDebInfo; graceful close and
  forced terminate pass. Results are under R3 in the plan. The one visible
  defect (scene in the top-left of the frame only) was a 4x-MSAA clear of a
  1x half-resolution target. It is fixed by
  `patches/regpu-foreign-1x-msaa-view.patch`, which the build applies to the
  fetched ReGPU checkout (see R4 in the plan).
- The R4 continuation gate passes. ReGPU presents stable SP_02 gameplay,
  replaces Splash's drained ring with Game's with no stale pointer, and
  reports the same zero memory-export draws on SP_02 as the R0 census. A
  replacement with a packet in flight and ReGPU's export count on the normal
  sequence were not tested; both are R5 tasks in the plan. R5 remains blocked on the
  unfinished normalized digest/visual tolerance, captures, and baseline
  defect list.
- To build with ReGPU, use a separate build directory
  (`-B out/build/regpu-debug -DBFBC2_ENABLE_REGPU=ON`) with LLVM's `bin` and
  the Windows SDK's `fxc` folder on `PATH`.
- Existing pieces that R0 and R5 can reuse instead of rebuilding:
  - stick scripts (`src/bfbc2_stick_script.h`, `Start-GameplayTest.ps1
    -StickScript -StickScriptAfterIntroSeconds`) and the intro skip;
  - `-ReadbackResolve`, `-DisableTextureOverrides`, `-ResolutionScale`,
    `-NativeRenderMode off`, and `-TraceGpuFrameAfterIntroSeconds` on
    `Start-GameplayTest.ps1`;
  - the D3DX shader-container and microcode parser in
    `src/bfbc2_shader_database.{h,cpp}`;
  - the pass census in `src/bfbc2_pass_census.{h,cpp}`.
- The R0 memory-export census is done: no draw on the census routes
  exports, and no shader in any level's shader database can (results under
  R0 in the plan). Tools: `--memexport_census=true`
  (`rexglue-memexport-census.patch`) and
  `scripts/research/memexport_scan.py`. ReGPU's own count
  (`regpu-memexport-draw-count.patch`) is also 0 on SP_02.
- The R0 guest-state and presented-frame digest tooling is done. The fixed
  profile records swaps 3000, 6000, and 9000. ReXGlue hashes the synchronized
  raw 8888 frontbuffer; ReGPU explicitly reports that digest as missing until
  it exposes a post-resolve observer.
- The R0 measurement report tooling is done. Each fixed-profile run writes an
  atomic, checkpointed `bfbc2-measurement-report-v1` JSON file with frame-time
  percentiles, per-role thread CPU, ReXGlue GPU/draw/resolve counters, observed
  upload components, DXGI process-memory peaks, and adapter/driver identity.
  Every unavailable metric has a reason instead of a fabricated zero. ReGPU
  explicitly marks counters that its current adapter API cannot expose as
  missing.
- The five-run ReXGlue RelWithDebInfo baseline is done on D3D12 and Vulkan
  with one executable. Timing noise and resource ranges are recorded under R0
  in the plan. The run exposed and fixed missing Vulkan resolve/deferred-copy
  counter writes. All raw guest-state and presented-frame hashes were unique;
  stable campaign/output metadata matched exactly, but allocation and dynamic
  state did not. R5 remains blocked until normalized state components and a
  measured visual tolerance replace exact monolithic-hash equality.

## Rules for every item

- ReXGlue D3D12/Vulkan stays the default and the oracle. With
  `BFBC2_ENABLE_REGPU=OFF`, normal builds must not fetch, compile, link, or
  package ReGPU.
- Never copy PGR4 seeds, shader hashes, fence policy, budgets, environment
  defaults, or hooks. Never copy FH1-ReImagined adapter code.
- Never commit game-derived shaders, captures, or pipeline data.
- SDK changes go through a patch in `patches/` applied by
  `scripts/Initialize-Sdk.ps1`, never as untracked submodule edits.
- ReGPU changes go through a `patches/regpu-*.patch`, which the build
  applies to the fetched checkout (`cmake/bfbc2_regpu_patch.cmake`). Keep each
  one generic and switchable (a `REGPU_NO_*` A/B switch) so it can go upstream.
  A patch that only adds logging and changes no rendering or timing needs no
  switch; say so in the plan (as for `regpu-memexport-draw-count.patch`).
  Edits made directly in `<build>/_deps/regpu-src` are lost on the next patch
  step.
- A dropped draw, failed shader, missing memory export, or placeholder counts
  as a failure until it is classified in the plan.
- Record adapter, driver, preset, and ReGPU revision with every result.

## Time-box

R1-R4 plus the first stable SP_02 gameplay frame have **ten working days**.

Started 2026-11-03 with R1. Deadline: end of 2026-11-16 (tenth working day).

R0 runs in parallel and is outside the time-box, but its memory-export
census must be finished before the R4 gate is evaluated.

## Next (in order)

R1-R3 are done apart from item 1's manual check. R4's lifecycle work, the
frame-defect fix, the export-count comparison, and the continuation gate are
done (results under R4 in the plan). Continue the parallel R0 baseline before
starting R5.

### 1. R2: SDK graphics-system abstraction patch

Create `patches/rexglue-graphics-system-abstraction.patch`. See the plan's
"ReXGlue abstraction work".

- [x] Add ring setup, read-pointer writeback, interrupt callback, and shader
      storage operations to `IGraphicsSystem`; implement them in the existing
      `GraphicsSystem`.
- [x] Make `xboxkrnl_video.cpp` call the interface instead of casting to
      `GraphicsSystem`.
- [x] Remove or guard (checked `dynamic_cast` or interface method) the
      concrete casts in `ReXApp` for provider, presenter, overlays, and
      shader-cache setup.
- [x] Define `has_presentation()` / `SetupPresentation` for a graphics system
      with no ReXGlue provider or presenter. Injection already works through
      `ReXApp::OnPreSetup` replacing `RuntimeConfig::graphics`; do not add a
      new injection point. No ReGPU types in the SDK.
- [x] Add focused SDK tests with a minimal fake `IGraphicsSystem`.
- [x] Add the patch to `scripts/Initialize-Sdk.ps1` in the right order
      relative to `rexglue-primary-ringbuffer-handoff.patch` and the other
      graphics patches.
- [x] Rebuild `win-amd64-debug` against the patched SDK, then run one
      deterministic `Start-GameplayTest.ps1 -Level SP_02` launch each with
      `-GpuBackend d3d12` and `-GpuBackend vulkan`.
- [x] Fix `Initialize-Sdk.ps1` on the local pin: the submodule is re-pinned
      to the public `7eb0faf`, the pin's unpatched audio and `xam_input`
      changes are now patches, and the script applies the whole series.
- [ ] Check graceful shutdown and the overlays on both backends: launch
      normally, open and close the overlays, close the window, and confirm
      a clean exit with no abort report. The scripted launches end by killing
      the process at the timeout, so they don't test this.
- [ ] **Done when:** no unchecked cast from an injected `IGraphicsSystem` to
      `GraphicsSystem` remains on the ReGPU-reachable path; D3D12 and Vulkan
      startup, overlays, shader storage, and shutdown are unchanged (existing
      tests plus a deterministic `Start-GameplayTest.ps1` launch per backend);
      reapplying all patches to a clean pinned SDK succeeds. If the full SDK
      rebuilds every time, run `ninja -t recompact`.

### 2. R0: oracle and measurement baseline (parallel, outside time-box)

- [x] Define the measurement profile as a separate mode or script, not by
      changing `Start-GameplayTest.ps1` defaults: no present limiter
      (`--vblank_no_vsync_use_present_limiter` off), identical vsync and frame
      cap on every backend, `resolution_scale=1` with no per-axis scale,
      `-DisableTextureOverrides`, native rendering off, recorded
      `readback_resolve` mode.
- [x] Define a fixed SP_02 route as a committed stick script that starts
      after the confirmed intro skip.
- [x] Add a guest-state digest over a named set of guest state at fixed swap
      indices, and a presented-frame digest. Write down which state is in the
      set and why.
- [x] Add reporting for frame count, median/p95/p99 frame time, per-thread
      CPU (command processor, its workers, game thread), GPU time, draw and
      resolve counts, upload traffic, and peak dedicated/shared memory.
      Missing values are reported as missing, not zero.
- [x] Run the route at least five times on ReXGlue D3D12 and five on Vulkan
      in RelWithDebInfo. Report run-to-run noise for every timing field.
- [ ] Capture the full-screen resolve sequence, fences, queries, and CPU
      reads of resolved ranges (start from `-TraceGpuFrameAfterIntroSeconds`).
- [x] Memory-export census on ReXGlue: per shader, count draws with
      `eA`/`eM` exports, find the destination ranges, and trace whether the CPU
      or a later draw reads them. Result: 0 exporting draws on D3D12 and
      Vulkan SP_02 and on the D3D12 normal sequence (frontend through SP_01),
      and 0 exporting shaders across all 34 shader databases. CPU reads were
      not traced because there are no exports to trace.
- [ ] Record visible defects of the ReXGlue baseline.
- [ ] **Done when:** repeat runs give identical guest-state digests at the
      checkpoints, or the nondeterminism is characterized and a tolerance is
      written into the plan's R5 gate; every measurement field is populated
      or marked missing; every exporting shader has a named consumer or
      evidence that none exists; captures support a first writeback policy and
      scene-boundary hypothesis. Then re-estimate R0's effort in the plan.

### 3. R4: executable and ring lifecycle (ten-day gate)

- [x] Run Default.xex -> Splash.xex -> Game.xex in the normal sequence:
      `Start-ReGPUTest.ps1 -NormalSequence` runs `Start-NormalCampaign.ps1
      -Flow new_game` (Start tapped on Splash, new SP_01 campaign, throwaway
      profile).
- [x] Log and verify each ring base, size, read/write pointer, generation, and
      interrupt-callback transition, including ReGPU's reset on the real
      Splash-to-Game handoff.
- [x] Verify guest vblank pacing and read-pointer writeback.
- [x] Hang watchdog: ReGPU's own watchdog calls the adapter's
      `logThreadStacks`, which adds a `hang report` line (ring, pointers,
      writeback, callback) to the thread stacks and `LogState`.
- [x] Run the title screen, the loading transition, and the deterministic
      SP_02 launch.
- [x] Classify the one skipped frontend draw (a line list, primitive 2) and
      the `VdPersistDisplay` allocation error. Both are in the plan under R4.
- [x] Fix the scene filling only the top-left of the frame (R3). The
      resolve and present rectangles were correct. The cause was a 4x-view
      clear of the 1x 640x360 atmosphere target, fixed by a ReGPU patch.
      Debug and RelWithDebInfo SP_02 frames now match ReXGlue's coverage.
- [x] Compare ReGPU's memory-export counts on the route with the R0 census.
      `regpu-memexport-draw-count.patch` logs ReGPU's count: 0 in 8,400
      SP_02 frames, matching the census. ReGPU does not detect pixel-shader
      exports at all (none exist in BFBC2).
- [x] **Gate (by the deadline above):** one stable, correctly presented SP_02
      gameplay frame; Splash-to-Game ring replacement with no stale packets;
      R0 census shows no required export consumer and ReGPU's counts match it;
      remaining failures are bounded to named shader, resolve, texture, or
      synchronization cases.
- [ ] **If the gate fails:** park ReGPU, keep the logs as evidence, write the
      outcome into the plan, and stop. Do not start R5.

## Later phases (only after the R4 gate passes)

Each phase's tasks and gate are in the plan. Expand them here when the phase
before them is done.

- **R5 correctness** (needs the rest of R0: normalized digest fields with a
  measured tolerance, the resolve captures, and the baseline defect list):
  translator census of the
  2,767 SP_02 `Single.res` shader containers (reuse the shader-database
  parser; commit no game data), draw/resolve count comparison with the oracle,
  full texture hashing first, narrowest traced `resolveWriteback` policy,
  the stronger far-scene haze seen in ReXGlue's SP_02 frame (R4, "Frame
  defect"),
  per-level export census, validation of title through SP_02 and shutdown.
- **R6 performance**: five runs per backend under the R0 profile; pass needs
  at least 15% less GPU-emulation CPU and 10% better p99 than the best
  ReXGlue backend, no median regression above 3%, all above noise. If it
  fails, keep generic findings as ReXGlue research and stop maintaining
  ReGPU. Read the plan's R6 note on the R0 baseline first: the 30 fps game
  pacing hides renderer gains in the median, five runs cannot resolve a
  10% p99 gain, so the CPU criterion decides the gate.
- **R7 warm-up**: BFBC2-only static shader list and pipeline manifest, atomic
  revisioned caches, `bootScreen` progress UI.
- **R8 FSR 1**, then **R9 FSR 3/DLSS super resolution** (explicit BFBC2
  scene-resolve boundary, not the first full-screen resolve; no frame
  generation).
- **R10 hardening**, if approved: real stop-and-join, plugin decision,
  launcher Developer-tab exposure, `REGPU_DEBUG` policy, hardware matrix,
  packaging and `d3dcompiler_47.dll` decision.

## Deferred

### R1: verify the non-AMD64 rejection

Deferred on 2026-11-03: no ARM64 Windows or Linux host is in use. It does
not block any gate.

- [ ] On an ARM64 Windows host, configure a `win-arm64-*` preset with
      `-DBFBC2_ENABLE_REGPU=ON` and confirm the `BFBC2_ENABLE_REGPU is
      supported only on Windows AMD64` error. On a Linux host, do the same
      with a `linux-*` preset. (On an x64 Windows host, the ARM64 preset fails
      in CMake's compiler check before the project's own check runs.)
- [ ] **Done when:** both messages are recorded under R1 in the plan.

## Not ReGPU work

Existing ReXGlue rendering defects (tracked in the handoff and
[KnownIssues.md](./docs/Implementation/KnownIssues.md)) and the native
renderer ([TODO_NATIVERENDERING.md](./TODO_NATIVERENDERING.md)) are separate
tracks. Record ReXGlue defects in the R0 baseline, but do not fix them here.
