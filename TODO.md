# TODO

Last updated: 2026-12-30

Open work on upscaling and on the two optional renderers. All of them are off by
default, so nothing here affects normal play:

- [Upscaling](#upscaling) with AMD FSR in the normal renderer
- [ReGPU](#regpu), an experimental Direct3D 12 replacement for the emulated
  graphics path
- [Native renderer](#native-renderer), which draws the game's scene itself instead
  of emulating the Xbox GPU

Other defects in the normal renderer are in
[Known issues](docs/Implementation/KnownIssues.md). Do not attribute them to
either track.

When an item is done, delete it here and record the result in the document that
covers the subject. This file replaces three older ones. Their finished steps, run
logs and measurements are in the last published versions:
[ReGPU plan](https://github.com/Tzeentchnet/BFBC2-Recomp/blob/dad9eae/docs/Implementation/ReGPUPlan.md),
[ReGPU checklist](https://github.com/Tzeentchnet/BFBC2-Recomp/blob/dad9eae/ReTODO.md),
[native renderer list](https://github.com/Tzeentchnet/BFBC2-Recomp/blob/dad9eae/TODO_NATIVERENDERING.md).

## Upscaling

FSR 1, 3.1 and 4 work in the normal renderer; see
[Upscaling with AMD FSR](docs/Implementation/Upscaling.md).

- [ ] **Test FSR 4** on a Radeon RX 9000, an RX 6000 or 7000, and a processor that
      gets the lightweight model. Each needs a mission, with the version from the
      `Upscaler:` line of the log. The development PC can only run FSR 3.1.
- [ ] **FSR 3.1 and 4 on Vulkan.** AMD's SDK 2.4 supports it. It needs the jitter,
      the output target and the object motion in the Vulkan command processor.
- [ ] Move the two SDK patches to the [official SDK](docs/Implementation/OfficialSdk.md)
      before that build replaces this one.
- [ ] Play all missions with it, and look for frames that are not upscaled, for
      objects that leave trails, and for wrong motion after a camera cut.

## ReGPU

### Where it stands

- Build it with `BFBC2_ENABLE_REGPU=ON` ([setup](docs/Implementation/SdkSetup.md#optional-regpu-build))
  and run it with `scripts/Start-ReGPUTest.ps1`
  ([testing](docs/Implementation/Testing.md#regpu-lifecycle)). The launcher does
  not offer it.
- It runs only on Windows AMD64 with Direct3D 12. It is not a route to Vulkan,
  Linux or ARM64, and it still emulates the Xbox GPU.
- ReGPU is pinned to `f45bc151`, plus ten patches in `patches/regpu-*.patch`. What
  to send upstream is in
  [Upstream notes](docs/UpstreamNotes.md#regpu-integration-upstream-candidates).
- The game starts, reaches and saves the first SP_01 checkpoint, plays SP_02, and
  closes cleanly.
- The game paces itself at 30 FPS, so at 1x and 2x resolution ReGPU and the normal
  renderer are equally fast. At 4x, ReGPU held 30.0 FPS and the normal renderer
  20.0 FPS (RTX 5070, 2026-11-04).

The work is split into phases, and other documents use their names:

| Phase | Subject | Status |
| --- | --- | --- |
| R0 | Reference measurements on the normal renderer | Open: captures, comparison tolerance |
| R1 | Isolated build | Done, except the [ARM64 and Linux check](#r1-refusal-on-arm64-and-linux) |
| R2 | SDK graphics-system interface | Done, except one [manual check](#r2-manual-shutdown-check) |
| R3 | Host adapter | Done |
| R4 | Ring handoff and first stable gameplay | Done, passed 2026-11-03 |
| R5 | Correct rendering | Open, waits for R0 |
| R6 | Performance | Open, needs R5 |
| R7 | Shader and pipeline warm-up | SP_02 done, rest open |
| R8 | FSR 1 | Not started, needs R5 to R7 |
| R9 | FSR 3 and DLSS super resolution | Not started, needs R8 |
| R10 | Release hardening | Clean shutdown done, rest open |

### Rules

- The normal ReXGlue D3D12 and Vulkan renderers stay the default and the reference.
  With `BFBC2_ENABLE_REGPU=OFF`, builds must not fetch, compile, link or package
  ReGPU.
- Never copy PGR4's pipeline seeds, shader hashes, fence policy, budgets,
  environment defaults or hooks. Never copy FH1-ReImagined's adapter code, which is
  GPL-3.0.
- Never commit game-derived shaders, captures or pipeline data. The pipeline list
  `bfbc2_pipeline_list.bin` (hashes and render state only) goes into the release zip
  and stays out of the repository too.
- Change the SDK only through a patch in `patches/` that
  `scripts/Initialize-Sdk.ps1` applies, never through untracked submodule edits.
- Change ReGPU only through a `patches/regpu-*.patch`. The build resets its checkout
  in `<build>/_deps/regpu-src`, so edits made there are lost.
- Keep each ReGPU patch generic and give it a `REGPU_*` switch that turns it off, so
  that it can go upstream. A patch that only adds logging needs no switch.
- Do not turn a workaround on only because PGR4 uses it. Prove the need in BFBC2
  first, and change one optimization at a time.
- Rewrite a game shader only when both the failure and the picture the console shows
  are known.
- A dropped draw, failed shader, missing memory export or placeholder counts as a
  failure until its cause is recorded.
- ReGPU is selected only at startup. If it fails to start, that launch ends with an
  error; it never switches renderer while the game runs.
- Record the adapter, driver, preset and ReGPU revision with every result.

### R0: finish the reference measurements

These block R5.

- [ ] Capture the full-screen resolve sequence, fences, queries, and CPU reads of
      resolved memory on the normal renderer. Start from
      `-TraceGpuFrameAfterIntroSeconds`.
- [ ] Replace the single hash in the measurement digest with separate fields that
      leave out allocation addresses. The current guest-state and frame hashes
      differed in all five runs on each backend.
- [ ] Set a visual comparison method and a measured tolerance from those captures.
- [ ] **Done when:** repeat runs match within the tolerance, and the captures show
      which resolves need to be written back to guest memory and where the 3D scene
      ends.

### R2: manual shutdown check

- [ ] On both D3D12 and Vulkan with the normal renderer: launch, open and close the
      overlays, close the window, and confirm a clean exit without an abort report.
      The scripted launches kill the process at the timeout, so they do not test
      this.

### R5: correct rendering

- [ ] Run every shader of SP_02's `Levels/SP_02/shaders/Single.res` through ReGPU's
      translator and record the cause of every failure. Repeat for each further
      level.
- [ ] Compare draw, index, shader, target and resolve counts with the normal
      renderer. ReGPU's adapter interface does not report these counters yet.
- [ ] Explain why the D3D12 draw count varied by about 15% over the five R0 runs
      before using draw counts as a test.
- [ ] Start with full texture hashing. Allow sampled hashing only after a comparison
      shows no stale textures.
- [ ] Trace which resolved memory the CPU reads, and write back as little as
      possible. Today only the 256x32 RGBA32F particle-lighting table is written
      back.
- [ ] Check these fixes beyond SP_02, including lower mip levels, collision and
      shutdown: [terrain and exposure](docs/Implementation/KnownIssues.md#regpu-sp_02-terrain-geometry-and-exposure-local-fixes-broader-validation-pending),
      [snow lighting](docs/Implementation/KnownIssues.md#regpu-sp_02-snow-atmosphere-lighting-sp_02-validated-broader-routes-pending)
      and [scope brightness](docs/Implementation/KnownIssues.md#regpu-rifle-scope-brightness-sp_02-validated-broader-routes-pending).
- [ ] Repeat the memory-export census on every level that is validated, and compare
      ReGPU's count on the normal start sequence, not only in SP_02. Stop the
      experiment if a needed export cannot be implemented.
- [ ] Replace the ring while a packet is in flight, or show that the game always
      drains the ring first.
- [ ] Find the cause of the one skipped draw sampled at frames 1200 and 1800 of the
      normal start sequence.
- [ ] Settle the skipped line-list draw (primitive type 2) in the menus.
- [ ] Repeat the terrain, collision and free-play checks at the current pin, with
      paired captures of 565 textures, snow, scope, HUD, transparency, weapons and
      particles.
- [ ] Check the title screen, menus, loading, SP_01, SP_02, first-person weapon,
      HUD, transparency, collectibles and shutdown.
- [ ] **Done when:** no draw, shader, resolve, query, fence or export is skipped
      unreported; the fixed SP_02 route completes at least twice within the R0
      tolerance; and every remaining visual difference is explained and accepted.

### R6: performance

- [ ] Before the runs, make a 10% difference in 99th-percentile frame time
      measurable: use more runs, or measure only after loading. It varied by 9 to
      14% between the R0 runs.
- [ ] Account for the CPU time of all ReGPU threads, not only the command processor.
- [ ] Compare the normal D3D12, normal Vulkan and ReGPU renderers with warm caches,
      on the same route, with at least five runs each.
- [ ] Measure the cost of the particle-table writeback without a frame cap.
- [ ] Play for at least ten minutes with texture streaming before changing the 1 GiB
      texture budget or the upload-ring size.
- [ ] Add overwrite tracing before changing when fences complete, and before
      reconsidering `REGPU_DIRECT_DYNAMIC=1`. It saves CPU time, but the game might
      overwrite memory that the GPU still reads.
- [ ] **Done when:** compared with the better normal renderer, ReGPU uses at least
      15% less CPU for GPU emulation and has a 10% better 99th-percentile frame
      time, the median is at most 3% worse, and all differences exceed the noise.
      Five fixed runs and the ten-minute play show no device removal or newly
      skipped draw.

If ReGPU does not pass, keep the generic findings for ReXGlue and stop maintaining
it. The 30 FPS pacing hides gains in the median frame time, so the CPU result
decides.

### R7: shader and pipeline warm-up

- [ ] Show progress through ReGPU's `bootScreen` callback, with cancel and clear
      errors.
- [ ] Record and review a BFBC2 pipeline seed for states that first appear on other
      routes.
- [ ] Prewarm all 33 levels from an empty cache and report the time and disk use.
      Measure the `Maximum` cache profile from an empty cache too.
- [ ] Check that warm runs of other levels compile nothing.

### R8: FSR 1

- [ ] Test 720p to 1440p and 720p to 4K, with resizing, fullscreen changes, other
      aspect ratios and the return to native output.
- [ ] **Done when:** menus and HUD are drawn once and at the right size, and turning
      FSR 1 off gives the accepted R5 picture.

### R9: FSR 3 and DLSS super resolution

Super resolution only. Frame generation needs its own plan.

- [ ] Mark the end of BFBC2's 3D scene explicitly. ReGPU's default, the first
      full-width resolve, is not reliable for this game.
- [ ] Check depth range, render size, jitter, history resets, frame time, exposure
      and HUD composition.
- [ ] Measure motion data for the camera, characters, vehicles, weapons, particles,
      foliage and destruction. Count the draws without it, and handle transparent
      and reactive surfaces if needed.
- [ ] Build FSR 3 and DLSS separately, with a clear message and native resolution
      when the runtime is missing.
- [ ] Review AMD's and NVIDIA's redistribution terms before packaging.
- [ ] **Done when:** no history survives loading, camera cuts, resizing, respawn or
      a level change; moving objects do not ghost; and the HUD stays sharp.

### R10: release hardening

- [ ] Decide whether ReGPU stays linked into the game or becomes a separate plugin.
- [ ] Decide whether to offer it on the launcher's Developer tab.
- [ ] Decide whether the `REGPU_DEBUG` control server stays, and what guards it.
- [ ] Test resizing, fullscreen, MSAA, several monitors, device removal, damaged
      caches, low memory and installer upgrades. AMD, Intel and other processors
      wait until such systems are available.
- [ ] Decide how to ship `d3dcompiler_47.dll`, and package every required notice.
- [ ] Document what is supported and how to return to the normal renderer.

### R1: refusal on ARM64 and Linux

Waits for an ARM64 Windows PC and a Linux PC. It blocks nothing.

- [ ] Configure a `win-arm64-*` preset on ARM64 Windows and a `linux-*` preset on
      Linux with `-DBFBC2_ENABLE_REGPU=ON`. Both must stop with
      `BFBC2_ENABLE_REGPU is supported only on Windows AMD64`. On an x64 PC, the
      ARM64 preset fails earlier, in CMake's compiler check.

## Native renderer

The design, results and numbered findings are in the
[native rendering plan](docs/Implementation/NativeRenderingPlan.md). How to run and
inspect it is in
[Testing](docs/Implementation/Testing.md#native-static-renderer-smoke-test).

### Where it stands

- The modes are `off`, `diagnostic`, `overlay` and `static`, on D3D12 only. Camera
  and placement match the emulated picture numerically.
- All 1,832 rigid meshes on the disc decode.
- Two layered wall materials are decoded and drawn: Walkway (pixel shaders 492 and
  739) and Stones (68 and 1004). Neither has been compared with the real picture.
- `static` has never produced a native SP_02 frame, because materials that are not
  decoded yet block it.
- It draws no terrain, characters or dynamic objects, and nothing in front of a
  native object hides it.

### 1. Decode the SnowStones walls (pixel shaders 63 and 751)

`BuildingBlocks_Main_SnowStones` shows the wrong stone texture: about a third of the
right size, finer and flatter. The shader probably projects the texture from world
space, but we draw it on the mesh's own coordinates.

- [ ] Disassemble both shaders (`shader_database_survey.py --disasm`,
      `xenos_disasm`) and write the formula into the plan's
      [layered material decode](docs/Implementation/NativeRenderingPlan.md#layered-material-decode).
- [ ] Add the hashes to `FindLayeredPixelShaderModel`, the texture slots to
      `StaticMaterialModelSamplesSlot`, a model and formula to `kStaticMeshShader`,
      and any vertex-layout check to `ResolveLayeredModel`. Raise `kCacheVersion` if
      the mesh decoder changes.
- [ ] **Done when:** in a new survey at these SP_04 walls, stone size and pattern
      match the game. Compare hue and pattern, not brightness.

### 2. Compare Walkway and Stones with the game

- [ ] Run a survey session with a player at an SP_04 wall:
      `Start-SurveySession.ps1 -Level SP_04 -Target "-165,507,480"`. Other dense
      spots are (-153, 504, 473), (-150, 500, 455), (-181, 510, 478) and
      (-210, 520, 505). `bfbc2_static_scene_test` writes `<csv>.materials`, which
      shows the placements with decoded materials.
- [ ] Check the direction of the stone rows, the width and blend of the snow on top,
      and the inverted mask (`1 - tex1`) in Stones.
- [ ] **Done when:** the plan holds at least one pair of game and native pictures
      for each material, with a verdict for each property.

### 3. Hide native objects behind nearer ones

Native walls currently show through the ground and nearer objects, which blocks any
pixel comparison.

- [ ] Give the native renderer the game's main depth buffer, or its resolve, through
      an SDK observer.
- [ ] Test native draws against that depth in `overlay`, and optionally in `static`,
      with a tolerance for the different projections.
- [ ] **Done when:** hidden wall parts, and the ground under the player, disappear
      from the native layer.

### 4. Choose how to handle materials (project owner's decision)

Decoding each material by hand is reliable but grows with every prop: about 20
shaders for 13 SP_02 meshes. The alternative is to translate the game's pixel shaders
with the SDK's translator, which the plan currently rules out.

- [ ] Choose one, and record it in the plan's
      [confirmed decisions](docs/Implementation/NativeRenderingPlan.md#confirmed-decisions).

### 5. Clear the remaining blockers for a native SP_02 frame

- [ ] Materials in the opening view: razor wire (pixel shaders 361 and 1558), boulder
      (30 and 740), sandbags (347, 1192, 1264 and 1597).
- [ ] The textures `SP02_CliffFace_01_C` and `SP04_CliffFace`, which draw as a
      checkerboard. Find their formats in the
      [format table](docs/FileFormats.md#textures) and add the missing decoder.
- [ ] The `buildingblocks_concrete` shaders (8 placements in SP_04), reported as
      `diffuse-texture-ambiguous`.
- [ ] Barrels and other objects that still draw as a checkerboard.
- [ ] **Done when:** `static` logs `native>0` in SP_02 without
      `-AllowSubstituteMaterials`.

### Later

- [ ] **Know the level instead of guessing it.** Record the last
      `levels/*/level-00.fbrb` the game opens, through an SDK file observer or a hook
      on level loading. The game opens other levels' archives through symbolic links.
- [ ] **Hook Frostbite.** Trace the game code that sets up the camera, creates static
      model groups and decides visibility. Only this gives detail levels, visibility
      and destruction.
- [ ] **Compare vertex positions** with the game's own vertex data. This would also
      separate the few meshes that currently look the same to the matching.
- [ ] **Vulkan.** Move the shaders to `.hlsl` files, generate SPIR-V with hash checks,
      then add the Vulkan path.
- [ ] **Measure** the cost of matching draws in a release build, and find out what
      caps debug runs at exactly 300 frames per 20 seconds.

### Cleanup

- [ ] Finding 6: a full or stopped mesh queue turns static rendering off for good.
      Retry instead, as textures already do for a full queue.
- [ ] Finding 4: before a scene is ready, `diagnostic` hides the emulated picture
      behind an opaque marker.
- [ ] Finding 7: close the window in `static` mode, confirm a clean exit without an
      abort report, and record the result.
- [ ] The survey keeps the last decoded camera, so a capture without a camera reports
      an old one. Clear it each frame, or mark it as old in the log.
- [ ] Find out what the 76-draw frames without a main pass are (probably a menu), and
      confirm that the native renderer leaves them alone.
- [ ] Move vertex and index buffers from the upload heap to GPU memory.
- [ ] Look up meshes and materials once at startup, not by name in every frame.
- [ ] Log a changed graphics device once, not in every frame.
- [ ] Derive `kCacheVersion` from the decoder, or add a test, so that a decoder change
      cannot use old cache files.
- [ ] Read each level archive once. Scene loading and the content store both read it.
- [ ] Turn on back-face culling (front faces are
      [counter-clockwise](docs/FileFormats.md#coordinates)) and use the
      [sRGB flag](docs/FileFormats.md#textures) of color textures. Compare both with
      the emulated picture.
- [ ] Add a test that turns a recorded constant dump into a scene snapshot. Only game
      runs cover that path today.
- [ ] Update the status table and date in the native rendering plan.
