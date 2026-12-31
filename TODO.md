# TODO

Last updated: 2026-12-30

Open work on upscaling and on the two optional renderers. All of them are off by
default, so they do not affect normal play. Players can turn on upscaling; the two
renderers are for developers. Smaller plans for the normal game are in the backlog:

- [Upscaling](#upscaling) with AMD FSR in the normal renderer
- [ReGPU](#regpu), an experimental Direct3D 12 replacement for the emulated
  graphics path
- [Native renderer](#native-renderer), which draws the game's scene itself instead
  of emulating the Xbox GPU
- [Move to the official SDK](#move-to-the-official-sdk), which concerns all three
- [Backlog](#backlog), which is not scheduled

Defects in the normal renderer are in
[Known issues](docs/Implementation/KnownIssues.md). Do not attribute them to
upscaling or to either optional renderer.

When an item is done, delete it here and record the result in the document that
covers the subject. This file replaces three older ones. Their finished steps, run
logs and measurements are in the last published versions:
[ReGPU plan](https://github.com/Tzeentchnet/BFBC2-Recomp/blob/dad9eae/docs/Implementation/ReGPUPlan.md),
[ReGPU checklist](https://github.com/Tzeentchnet/BFBC2-Recomp/blob/dad9eae/ReTODO.md),
[native renderer list](https://github.com/Tzeentchnet/BFBC2-Recomp/blob/dad9eae/TODO_NATIVERENDERING.md).

## Upscaling

FSR 1, 3.1 and 4 work in the normal renderer with Direct3D 12 and Vulkan; see
[Upscaling with AMD FSR](docs/Implementation/Upscaling.md).

- [ ] **Test FSR 4** on a Radeon RX 9000, an RX 6000 or 7000, and a processor that
      gets the lightweight model, with Direct3D 12 and Vulkan. Each needs a mission,
      with the version from the `Upscaler:` line of the log. The development PC can
      only run FSR 3.1.
- [ ] Play all missions with FSR 3.1, and look for frames that are not upscaled, for
      objects that leave trails, and for wrong motion after a camera cut. On Vulkan,
      only the start of SP_02 has been tested.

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
  closes cleanly. The last recorded run is from 2026-12-01.
- The game paces itself at 30 FPS, so at 1x and 2x resolution ReGPU and the normal
  renderer are equally fast. At 4x, ReGPU held 30.0 FPS and the normal renderer
  20.0 FPS (RTX 5070, 2026-11-04, RelWithDebInfo). A release build of the normal
  renderer reached 26.6 to 26.7 FPS at 4x in another test on 2026-12-29, so the lead
  is probably smaller now. Measure it again in [R6](#r6-performance).
- The normal renderer had wrong shadows, grass, smoke and snow until 2026-12-30
  ([Known issues](docs/Implementation/KnownIssues.md#shadows-that-slide-with-the-camera-fixed)).
  Older comparisons with it do not show what is correct in these places.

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

These block R5. Use a build with the renderer fixes of 2026-12-30, because pictures
and counts from before them are outdated.

- [ ] Build ReGPU again and repeat the
      [lifecycle test](docs/Implementation/Testing.md#regpu-lifecycle). The SDK
      patches have changed since its last run.
- [ ] Capture the full-screen resolve sequence, fences, queries, and CPU reads of
      resolved memory on the normal renderer. Start from
      `-TraceGpuFrameAfterIntroSeconds`. One such read is known: the
      [grass masks](docs/Implementation/ResearchNotes.md#grass).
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
      this. Some closes are known to log errors
      ([Test-window shutdown](docs/Implementation/KnownIssues.md#test-window-shutdown)).

### R5: correct rendering

- [ ] Run the shaders of the other levels through ReGPU's translator
      (`Start-ReGPUPrewarm.ps1 -AllLevels`) and record the cause of every failure.
      All 1,778 shaders of SP_01 and 2,727 of SP_02 compile (2026-12-01).
- [ ] **Shadows.** At the current pin, `TFetch2D` in ReGPU's `src/gpu/hlsl.cpp`
      ignores the third coordinate, which selects one of the three
      [shadow-map layers](docs/FileFormats.md#shadow-maps). Shadows should therefore
      slide with the camera, as they did in the normal renderer. This was read from
      the code, not tested. The fix belongs upstream too.
- [ ] **Grass.** The CPU reads grass masks that the GPU draws. ReGPU does not write
      them back to guest memory, and `bfbc2_undergrowth.cpp`, which waits for them,
      does nothing without ReXGlue's command processor. Compare the start of SP_01
      with the normal renderer. This was also read from the code.
- [ ] **Smoke and snow.** Repeat the comparison in SP_02. The earlier one used the
      normal renderer's wrong
      [blending](docs/Implementation/KnownIssues.md#blue-and-black-patches-in-snow-and-smoke-fixed).
- [ ] Compare draw, index, shader, target and resolve counts with the normal
      renderer. ReGPU's adapter interface does not report these counters yet.
- [ ] Explain why the D3D12 draw count varied by about 15% over the five R0 runs
      before using draw counts as a test.
- [ ] Start with full texture hashing. Allow sampled hashing only after a comparison
      shows no stale textures.
- [ ] Trace which resolved memory the CPU reads, and write back as little as
      possible. Today only the 256x32 RGBA32F particle-lighting table is written
      back; the grass masks are missing.
- [ ] Check these fixes beyond SP_02, including lower mip levels, collision and
      shutdown: [terrain and exposure](docs/Implementation/KnownIssues.md#regpu-sp_02-terrain-geometry-and-exposure-local-fixes-broader-validation-pending),
      [snow lighting](docs/Implementation/KnownIssues.md#regpu-sp_02-snow-atmosphere-lighting-sp_02-validated-broader-routes-pending)
      and [scope brightness](docs/Implementation/KnownIssues.md#regpu-rifle-scope-brightness-sp_02-validated-broader-routes-pending).
- [ ] Repeat the memory-export census on every level that is validated, and compare
      ReGPU's count on the normal start sequence, not only in SP_02. Stop the
      experiment if a needed export cannot be implemented.
- [ ] Replace the ring while a packet is in flight, or show that the game always
      drains the ring first.
- [ ] Settle the skipped line-list draw (primitive type 2) in the menus. The one
      skipped draw at frames 1200 and 1800 of the normal start sequence may be the
      same one: both frames have only 300 draws, like a menu.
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
      The same run answers the first item of [R5](#r5-correct-rendering). Measure the
      `Maximum` cache profile from an empty cache too.
- [ ] Check that warm runs of other levels compile nothing.

### R8: FSR 1

- [ ] Test 720p to 1440p and 720p to 4K, with resizing, fullscreen changes, other
      aspect ratios and the return to native output.
- [ ] **Done when:** menus and HUD are drawn once and at the right size, and turning
      FSR 1 off gives the accepted R5 picture.

### R9: FSR 3 and DLSS super resolution

Super resolution only. Frame generation needs its own plan. FSR 3.1 already works in
the normal renderer, so start from
[how it works there](docs/Implementation/Upscaling.md#how-it-works).

- [ ] Mark the end of BFBC2's 3D scene explicitly. ReGPU's default, the first
      full-width resolve, is not reliable for this game. `SceneFrameTracker` in
      `src/bfbc2_scene_frame.h` recognizes it from the render target registers.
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
- In SP_02 it draws 665 of the level's 1,941 static placements, with 20 meshes. It
  skips the other 1,276, because it does not support
  [multi-part meshes](#6-load-multi-part-meshes) yet.
- The 20 meshes have 53 different material subsets: 27 with a color texture, 19 that
  only write depth, and 7 that draw as a checkerboard. Of the 27, 19 blend several
  layers, and 5 of these are decoded.
- The decoded ones are two wall materials: Walkway (pixel shaders 492 and 739) and
  Stones (68 and 1004). Neither has been compared with the real picture.
- `static` produces no native SP_02 frame. It did until it began to reject frames
  with materials that are not decoded yet
  ([results](docs/Implementation/NativeRenderingPlan.md#material-gate-results)).
  With `-AllowSubstituteMaterials` it still does.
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
      an SDK observer. `rexglue-scene-upscaler.patch` already hands the finished
      scene's color and depth to the upscaler on D3D12 (`SceneUpscaleInputsD3D12`).
- [ ] Test native draws against that depth in `overlay`, and optionally in `static`,
      with a tolerance for the different projections.
- [ ] **Done when:** hidden wall parts, and the ground under the player, disappear
      from the native layer.

### 4. Choose how to handle materials (project owner's decision)

Decoding each material by hand is reliable but grows with every prop: about 20
shaders for 13 SP_02 meshes. The alternative is to translate the game's pixel shaders
with the SDK's translator, which the plan currently rules out. `bfbc2-tool-suite` has
a translator too, checked against this game's shaders
([Other projects](docs/UpstreamNotes.md#other-projects)).

- [ ] Choose one, and record it in the plan's
      [confirmed decisions](docs/Implementation/NativeRenderingPlan.md#confirmed-decisions).

### 5. Clear the remaining blockers for a native SP_02 frame

- [ ] Materials in the opening view: razor wire (pixel shaders 361 and 1558), boulder
      (30 and 740), sandbags (347, 1192, 1264 and 1597), and the cattle fences
      (`FenceCattle_*`), which show bare wood without the snow on it.
- [ ] The textures `SP02_CliffFace_01_C` and `SP04_CliffFace_01_C`, which draw as a
      checkerboard. Both are RGB565 (format 5, red in the high bits, sRGB, 1024x1024,
      11 mips). Add it to `GetFormatLayout` and let the renderer accept it; today
      both take only BC1 to BC3. The native RHI already has `kB5G6R5_UNORM`.
- [ ] The `buildingblocks_concrete` shaders (8 placements in SP_04), reported as
      `diffuse-texture-ambiguous`.
- [ ] The other objects that draw as a checkerboard in SP_02. The barrel
      (`OildrumExplosive_t01v01`), the metal of the lamppost and the telephone pole,
      and the stair rail are `diffuse-texture-ambiguous`, like the boulder and the
      base of the razor wire. The bark of `TreeStump_Object_01` is
      `shader-entry-missing`.
- [ ] **Done when:** `static` logs `native>0` in SP_02 without
      `-AllowSubstituteMaterials`.

### 6. Load multi-part meshes

`LoadStaticScene` skips 1,276 of SP_02's 1,941 static placements. Their meshes are all
in the level archive, but they are composite, and the mesh decoder reads only rigid
ones. Three of the 12 objects are fences and fence posts, with 1,014 placements; the
other nine, such as wooden walls and barriers, have 262. A native SP_02 frame does not
need them, because `static` checks only draws of meshes that it knows. The picture
does.

- [ ] Decode [composite meshes](docs/FileFormats.md#mesh-sets), which hold the parts of
      destructible objects: read the part index of each vertex, apply the part
      matrices, and draw only undamaged parts. One mesh holds both the undamaged and
      the ruined parts. Each `PartComponentData` in the blueprint lists its
      `HealthStateData`, and the one with the most `Health` names the undamaged part.
      Two of the 12 objects have a part whose only state has `Health` 0, so that rule
      does not settle them: `ruin` in `JerseyBarrier`, and the main part of
      `BarrierBox_Large`. Compare both with the game.
- [ ] Log each skipped object with the reason. Today the log shows only totals.
- [ ] **Done when:** every SP_02 placement has a mesh or a recorded reason.

### Later

- [ ] **Know the level instead of guessing it.** Scene loading takes one level, set at
      startup, and does not follow the game to the next one. Record the last
      `levels/*/level-00.fbrb` the game opens, through an SDK file observer or a hook
      on level loading. In a start without Splash, the game opens other levels'
      archives through symbolic links.
- [ ] **Hook Frostbite.** Trace the game code that sets up the camera, creates static
      model groups and decides visibility. Only this gives detail levels, visibility
      and destruction.
- [ ] **Compare vertex positions** with the game's own vertex data. This would also
      separate the few meshes that currently look the same to the matching.
- [ ] **Vulkan.** Move the shaders to `.hlsl` files, generate SPIR-V with hash checks,
      then add the Vulkan path.
- [ ] **Measure** the cost of matching draws in a release build. The game paces itself
      at 30 FPS, so compare the CPU time, not the frame rate.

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

## Move to the official SDK

The project will leave the Skate fork of the SDK
([decision](docs/UpstreamNotes.md#leaving-the-skate-fork)). A second build on the
official SDK v0.16.1 exists ([status](docs/Implementation/OfficialSdk.md#status)). It
uses a prebuilt SDK, so our SDK patches cannot be applied to it, and nothing on this
page works there yet.

- [ ] **Upscaling.** Bring over `rexglue-scene-upscaler.patch` and
      `rexglue-presenter-fsr1.patch` before that build replaces this one. This needs
      an SDK built from source, or the change in the SDK itself.
- [ ] **Native renderer.** v0.16.1 has neither the guest-output callback nor the
      native RHI that it is built on. Decide whether to propose them, replace them or
      stop.
- [ ] **ReGPU.** Turn the host adapter into a graphics driver. v0.16.1 lets a module
      register one, and `IXenosGraphicsDriver` in `rex/gpu/xenos_graphics_driver.h`
      has the calls for the ring buffer, the read pointer and the GPU registers. This
      was read from the headers, not tried.

## Backlog

Not scheduled. Take these up when the main work above allows it.

- [ ] **Limit the frame rate of the title screen.** With `vsync` off, the default,
      Splash.xex draws as fast as the PC can, 307 to 378 FPS on an RTX 5070, which
      wastes power on a handheld
      ([Known issues](docs/Implementation/KnownIssues.md#title-screen-without-a-frame-limit)).
      Decide first between changing the default of `vsync` and limiting only Splash.
- [ ] **Multiplayer against local bots.** A prototype on the `bots` branch runs
      MP_006CQ offline with the campaign's soldiers
      ([Bots](docs/Implementation/Bots.md)). Next, first half of step 1 of its plan:
      add patrol orders between the flags to `build_bot_level.py`. In tests, soldiers
      with such an order walked, and soldiers standing in a flag took it.
