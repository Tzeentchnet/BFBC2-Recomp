# Upstream graphics and runtime notes

Last assessed: 2026-12-30 ([shadow-map layers](#shadow-map-layers-in-tfetch2d),
[images read by the CPU](#images-that-are-drawn-once-and-read-by-the-cpu), and the
graphics interfaces of the official SDK v0.16.1); 2026-12-29 (the Skate SDK fork
[moved 33 commits past the pin](#skate-fork-update-not-adopted) and is
[to be replaced](#leaving-the-skate-fork); official SDK v0.16.1 and its
[unreleased changes](#unreleased-changes-after-v0161); filed items); 2026-12-01 (ReGPU pin moved to `f45bc151`; the Skate SDK fork
had not moved past `7eb0faf`); 2026-11-30 ([official SDK v0.12.0](#official-sdk-v0120-not-adopted));
2026-11-10 (ReGPU integration candidates and
physical-protection callback ordering);
2026-11-02 ([native renderer and VFS patches](#native-renderer-and-vfs-patches))

The mission-2 rendering investigation found several general ReXGlue SDK
correctness defects. They are candidates for upstream fixes, not BFBC2-specific
decompilation changes. Submit them as focused, independently tested changes
rather than as one large graphics patch.

These notes record the assessment at the date above. Branches, open PRs, and
the local worktree may have changed since then. See
[Submitted upstream items](#submitted-upstream-items) for what has been filed.

## Submitted upstream items

Status as of 2026-12-29:

| Item | State | Follow-up |
| --- | --- | --- |
| [ReGPU PR #1](https://github.com/zer0ducksgiven/ReGPU/pull/1): native R16 textures | Merged 2026-11-12 | Done 2026-12-01: `regpu-r16-texture.patch` dropped with the move to `f45bc151`; the rollback switch is upstream's `REGPU_NO_NATIVE_R16=1`. |
| [ReGPU PR #2](https://github.com/zer0ducksgiven/ReGPU/pull/2): stop-and-join lifecycle | Open; rebased 2026-11-30, mergeable | Changes requested on 2026-11-12; frame-rate numbers [posted 2026-12-01](https://github.com/zer0ducksgiven/ReGPU/pull/2#issuecomment-7308561570), last commit explained 2026-12-04; no maintainer reply since; awaiting review; see [ReGPU PR #2 rework](#regpu-pr-2-rework). |
| [ReXGlue #611](https://github.com/rexglue/rexglue-sdk/issues/611): numeric settings apply partial text | Closed, fixed by `5ac3d9f1` | None. |
| [ReXGlue #612](https://github.com/rexglue/rexglue-sdk/issues/612): Vulkan presenter reuses semaphores | Closed 2026-12-04, fixed by `18e458195` | None. |
| [ReXGlue #613](https://github.com/rexglue/rexglue-sdk/issues/613): physical alias protection changes raw GPU view access | Closed, fixed by `5b8e119` | None. |
| [ReXGlue #614](https://github.com/rexglue/rexglue-sdk/issues/614): `Allowed(...)` for numeric settings | Closed 2026-12-05, fixed by `90f308947` and `a50ef05df` | None. |
| [ReXGlue #561](https://github.com/rexglue/rexglue-sdk/issues/561): Defender detection of v0.10.0 archive | Closed | None. |
| [Skate fork PR #26](https://github.com/mchughalex/rexglue-skate3/pull/26): configurable scalar subnormal handling | Open, mergeable | No review or comment yet. |

Nothing else has been filed on the Skate fork. The D3D12 queue-fence fix
([proposal 1](#1-d3d12-queue-fence-result-handling)) has not been filed; it
must be written by a person under the official SDK's contribution policy.

### ReGPU PR #2 rework

The maintainer's review asks for:

1. A rebase onto current `main`. PRs #3 to #8 conflict in `src/log.cpp`,
   `src/settings.cpp`, `src/gpu/renderer.cpp` and `src/render/presenter.cpp`.
   After `LogStop` closes `regpu.log`, late lines must go to stderr only, not
   into #3's buffer for lines logged before `LogStart`.
2. No silent drops before `Start`: the stop flag currently starts true, so
   `WriteRegister`, `InitializeRingBuffer`, `SetInterruptCallback`,
   `RaiseInterrupt` and `RendererSetShader` do nothing until `Start`. Start the
   flag false and set it only in `Stop`, or log once per dropped call kind.
3. A before/after frame-rate measurement on a real title (BFBC2 can supply it).
4. A bounded wait in `GpuStop` for a guest thread stuck in an interrupt
   callback: time out with a log line and leave that thread detached.
   dwreckgg's bounded stop (branch `up/stop-interrupts` of `dwreckgg/ReGPU`,
   a repository that no longer exists as of 2026-12-29) is a model: in-flight counting, one deadline, then later interrupts are
   dropped. On timeout, `Stop` must call `Host::joinThreads` only after the
   wait and skip releasing the renderer, because the command processor still
   returns into it.
5. Header comments: `Start` holds the lifecycle mutex for its whole run;
   `Stop` must not be called from a guest thread or under the interrupt lock.

Status on 2026-11-30: pushed to the PR (head `a2365ac`, mergeable with no
conflicts). The branch is rebased onto ReGPU `main` `f45bc15`, and items 1,
2, 4 and 5 are done in a follow-up commit. The timeout is `REGPU_STOP_TIMEOUT_MS` (default 2000 ms). It builds
with clang-cl against the pinned SDK. `regpu_lifecycle_test` (default,
`--without-host-join`, `--without-stop`, new `--stuck-guest-thread`),
`regpu_texture_test`, `regpu_ucode_test` and `regpu_linkcheck` pass, and
each lifecycle mode passed 20 of 20 runs.

Item 3, the frame-rate measurement, was done on 2026-12-01 on ReGPU
`f45bc151` plus the BFBC2 stack, with and without the stop-lifecycle patch.
The "without" build uses `-DBFBC2_REGPU_STOP_LIFECYCLE=OFF`, which leaves out
the patch and makes BFBC2 skip `regpu::Stop` and `Host::joinThreads` (it only
saves caches at shutdown, as before the patch). Three 60-second SP_02
`-PerformanceProfile` runs per variant, alternating, on an RTX 5070, with warm
shared caches (`out\runs\pr2-ab-20261201.csv`):

| Variant | FPS | Median frame | p99 frame | Command-processor CPU | Game-thread CPU |
| --- | --- | --- | --- | --- | --- |
| With the patch | 30.00 | 33.32 ms | 34.35 ms | 10.47 ms/frame | 6.23 ms/frame |
| Without the patch | 30.02 | 33.32 ms | 34.67 ms | 10.46 ms/frame | 6.31 ms/frame |

The differences are within run-to-run spread; for example, command-processor
CPU ranged from 10.28 to 10.80 ms/frame with the patch and from 10.12 to 10.64
without it. BFBC2 runs at its own 30 FPS limit, so frame rate cannot show a
small CPU cost; the CPU columns are the more sensitive measure. One run with
the patch had a single 184.6 ms frame (its p99 was 34.26 ms). The report keeps
no per-frame times, so it could not be traced. Runs without the patch also had
single long frames, up to 74.9 ms. The numbers were
[posted to the PR](https://github.com/zer0ducksgiven/ReGPU/pull/2#issuecomment-7308561570)
on 2026-12-01.

Also on 2026-12-01, `f798d05` was pushed to the PR branch. It restores LF line
endings: `1313bd4` and `a2365ac` had stored their files as CRLF, so GitHub
showed about 22,000 changed lines. The PR is now 26 files, +1,239/-181. The
`GpuStop` doorbell wake in BFBC2's patch is not in the PR, because upstream
`main` has no doorbell. Submit it with the
[notified command-processor wait](../patches/regpu-command-processor-wait.patch).

Follow-up fixes from a 2026-12-01 review, in BFBC2's patch and pushed to the
PR as `94aef4f` (explained in a PR comment on 2026-12-04): `Stop` returns `bool`, `false` when a guest GPU thread was left
running, so the host keeps its `Host` callbacks valid (BFBC2 does). The timeout
branch still saves the caches. Guest GPU threads are counted as they start, not
when `createThread` is called, so a thread the host never creates no longer
makes every stop wait out the timeout. The stop flag is set under the waiters'
mutex, so a wake-up can't be lost. `RendererStop`'s queue-idle wait is bounded
by the same timeout and leaves GPU objects unreleased if it runs out. The test
adds `--host-declines-threads`, and `--stuck-guest-thread` now holds the thread
inside `Host::guestCall`. On the PR branch, built standalone with clang-cl,
each of the five modes passed 20 of 20 runs.

The rebase exposed an existing ReGPU exit race, not caused by this PR. A
host that calls `Start` and returns from `main` without `Stop` can fault
when the vblank thread builds its function-local `LiveSwitch` while static
destructors run. A minimal Start-then-exit program crashed 4 of 30 times
on unmodified `main` and 4 of 30 with the PR. The test's `--without-stop`
mode now waits 100 ms so it tests detach-at-exit, not that race.

A DEAD OR ALIVE 4 port reported 5 crashes in 5 closes without a stop, and an
Intel UHD 770 fault in `FrameResources::~FrameResources` that releasing the
renderer during `Stop` would cover. Its author offered close and frame-rate
testing once the PR is rebased.

## Leaving the Skate fork

Decided 2026-12-29: the Skate SDK fork is outdated and no longer considered
maintained, so BFBC2 will move off it. Its renderer stays in use until there is
an option that meets and exceeds its capabilities. A good Vulkan renderer is
one of the requirements, for portability. Until then the build stays on
`7eb0faf`, and replacements are tried beside it. This replaces the earlier
decisions below.

Measured against official v0.16.1, the likely replacement:

- 49 of the 55 `rex/` headers that `src` and `tests` include no longer exist.
  The API was redesigned (`rex/setting.h` instead of `rex/cvar.h`, for
  example), so this is a port, not a rebase. The SDK has no migration command.
- 11 source files that every build needs include missing headers, about 6,800
  lines in total. The largest is `bfbc2_gameplay_test.cpp` (4,202 lines), which
  is mostly test automation.
- 8 more, about 5,100 lines, belong to the native renderer, ReGPU, and the
  capture and measurement tools. None of these are on by default.
- `bfbc2_native_render_mode` defaults to `off`, so what players see comes from
  the fork's emulated Xenos renderer on D3D12 or Vulkan. A replacement has to
  match that first. The native renderer supports only D3D12 today, and ReGPU is
  D3D12-only.
- The SDK patches have to be reviewed one by one: already fixed upstream, still
  needed, or only for diagnostics.

The port has started in the [`official`](../official) folder, beside the build on
the fork. [Build on the official SDK](./Implementation/OfficialSdk.md) says what
it does and what is missing.

### Side-by-side trial

Done 2026-12-29 with the prebuilt SDK v0.16.1 on an RTX 5070, in a separate
project under `out/official-trial` (not in Git). It recompiles the three
executables with the existing function maps and has none of the BFBC2 host code,
only hooks that skip the splash, start a level and skip its opening scene. Both
SDKs ran the same levels on both backends, for about 80 seconds each. No run
crashed.

**Picture.** Captures were taken at matching times:

| Level | Skate `7eb0faf`, Vulkan | Official v0.16.1, Vulkan |
| --- | --- | --- |
| SP_01, opening | Soldiers missing | Matches D3D12 |
| SP_02, opening and first view in play | All characters and weapons missing | Matches D3D12 |
| SP_03, opening | Characters and helicopter missing | Matches D3D12 |
| SP_04, opening and minigun view | Characters, helicopter and minigun missing | Matches D3D12 |

D3D12 was correct with both SDKs, apart from the
[shadows](#shadow-map-layers-in-tfetch2d), which are wrong on both backends of both.
That was found only later. The fork's Vulkan defect was
[fixed on 2026-12-30](./Implementation/KnownIssues.md#missing-models-on-vulkan-fixed),
after this trial.
The SP_02 view was also correct at 2x and 4x resolution, although the official
SDK logs that Vulkan resolution scaling is experimental.

**Performance.** Measured one instance at a time, vsync off, for 30 seconds at the
first view in play of SP_02. The window was 1280x720 with the official SDK and
1920x1080 with Skate, which only affects the final copy to the window. At 2x, BFBC2's own 30 FPS
limit decides the frame rate, so the CPU and GPU columns are the ones that
differ. The 2x values are two runs with a warm cache. The 4x values are every
run, in order, starting with an empty shader cache.

| | Skate D3D12 | Official D3D12 | Skate Vulkan | Official Vulkan |
| --- | --- | --- | --- | --- |
| FPS at 2x | 30.0 | 30.0 | 30.0 | 30.0 |
| p99 frame time at 2x, ms | 34.3, 34.3 | 34.2, 34.1 | 34.4, 34.5 | 34.1, 34.0 |
| CPU, all threads, ms per frame at 2x | 29.5, 29.0 | 21.3, 22.1 | 28.6, 29.7 | 22.7, 19.7 |
| GPU busy at 2x | 28% at 2,680 MHz | 27% at 1,965 MHz | 27% at 2,670 MHz | 36% at 2,700 MHz |
| FPS at 4x, each run | 26.7, 26.6 | 27.4, 30.0 | 24.7, 30.0 | 23.4, 28.4, 28.4, 26.1 |

- The official SDK needs about a quarter less CPU time on both backends.
- Its Vulkan renderer is heavier on the GPU than its D3D12 renderer: at 4x only
  D3D12 reached the 30 FPS limit in later runs. Skate's Vulkan figures are too
  good, because it leaves models out.
- At 4x the first run of three of the four was 3 to 5 FPS slower from beginning
  to end than later runs of the same scene, at a higher GPU power draw. The cause
  is not known. Compare 4x results only between later runs.
- Skate frame times come from the command processor and the trial's from the
  game's swap call, so compare p99 only roughly.
- With an empty shader cache and four instances running, the official SDK took
  about 50 seconds to reach the SP_03 opening and Skate about 25 to 30. Alone on
  SP_02 the difference was about a second, but the graphics driver may have had
  its own cache by then. First-start loading needs its own test.

These pictures came from starts with a filled shader cache. With an empty one,
the official Vulkan renderer sometimes keeps wrong colours; see
[First start on Vulkan](./Implementation/OfficialSdk.md#first-start-on-vulkan).

Not compared yet: Linux, longer play and fighting, and sound (muted). The
official SDK also lacks the fork's FSR and CAS output filters. Players can choose
FSR since v0.3.0, so [upscaling](./Implementation/Upscaling.md) has to move too.

### Shadow map layers in tfetch2D

Found 2026-12-30. `tfetch2D` can read a layer of a stacked texture, with the layer in
the third coordinate. The shader translators for D3D12 and Vulkan always read layer 0,
so [BFBC2's shadows are wrong](./Implementation/KnownIssues.md#shadows-that-slide-with-the-camera-fixed).
Our build on the fork has a
[patch](../patches/rexglue-tfetch2d-layers.patch) for it. The same code is in:

| Project | Checked on 2026-12-30 |
| --- | --- |
| Official SDK v0.16.1 and `main` | `src/gpu/xenos/pipeline/shader/dxbc_translator_fetch.cpp` and `spirv_translator_fetch.cpp` |
| Xenia `master` and Xenia Canary | `dxbc_shader_translator_fetch.cc` |
| ReGPU `main` (`f45bc151`, our pin) | `TFetch2D` and `TFetchRaw` in `src/gpu/hlsl.cpp`. Read from the code; its shadows were not tested |

The [build on the official SDK](./Implementation/OfficialSdk.md) uses a prebuilt SDK, so
it has the defect until a release fixes it or we build the SDK ourselves. Nothing has
been filed. An issue or a fix for the official SDK must be written by a person under
its contribution policy.

### Images that are drawn once and read by the CPU

Found 2026-12-30 with [BFBC2's grass](./Implementation/KnownIssues.md#grass-missing-or-in-the-wrong-places-fixed).
Two defaults are wrong for an image that the game draws once and then reads with the
CPU:

- `readback_resolve` `fast` writes the copy before the newest one to guest memory. If
  the game draws unrelated images to one texture in turn, the CPU always reads an
  earlier image.
- `async_shader_compilation` leaves out draws whose pipeline is still being created.
  The image stays incomplete for good.

A [patch](../patches/rexglue-newest-resolve-readback.patch) for the fork lets the port
ask for the newest copy and tells it when a draw was left out. The official SDK v0.16.1
does both as well (`src/gpu/xenos/readback_policy.h`, and `IssueDraw` in the command
processors for D3D12 and Vulkan), and has nothing to ask for the newest copy. Nothing
has been filed.

### Unreleased changes after v0.16.1

Assessed 2026-12-29. v0.16.1 is the newest release. The `development` branch is
69 commits ahead, up to `e6b7e0ee` of 2026-12-27. It was built from source, and
a copy of [`official`](../official) was built and run on it.

**Recommendation: stay on v0.16.1 and move to the next release.** Nothing in the branch
fixes a problem that BFBC2 has today, and it would replace a checked, prebuilt
download with a 1,255-step build of an unreleased commit.

Results, on an RTX 5070:

| Check | Result on `e6b7e0ee` |
| --- | --- |
| SP_01, SP_02, SP_03, SP_04 | Start with correct pictures. SP_02 on both backends, SP_01 on D3D12, SP_03 and SP_04 on Vulkan |
| Menu and saved game | A copied save loads and Resume Campaign starts. Writing a new save was not tested |
| First start of SP_02 on Vulkan, two runs each | No change: picture frozen until after 30 seconds, in play before 35, on both versions |
| Wrong colours after a first start on Vulkan | [Still there](./Implementation/OfficialSdk.md#first-start-on-vulkan): purple clouds and weapon in the first run at 4x |
| SP_02 at 4x, Vulkan, later runs | 29.7, 28.9, 28.5 FPS, against 28.4, 28.4, 26.1 on v0.16.1. Within the spread between runs |
| SP_02 at 4x, D3D12, later runs | 30.0 FPS on both, GPU 79% busy against 81% |

What the next release will bring that BFBC2 can use:

- `b76abee2` keeps the stored shaders when a player switches between D3D12 and
  Vulkan.
- `21649671` adds `LIBRARY_FOLDER`, which puts the 20 or so DLLs in a folder
  beside the program.
- `872164ab` keeps a short button press until the game reads the gamepad, and
  `3e9048ae` applies the stick deadzone in every direction.
- `7f822edf`, `44ca69c4`, `ba83a84f` and `15f273c5` are Vulkan fixes for waiting
  on pipelines and for memory export.

What does not matter to BFBC2: the four fixes for translated instructions
(`0716dcdd`, `c4d82c17`, `33a88a6d`, `1954ac12`). The game has no `rotld`, `crnot`,
`crclr`, `crset` or `crmove`, its 9 `mtfsf` write the whole register, and none of
its 105 `mftb` reads the upper half.

What our code needs for the move:

- `gpu.driver` takes full names: `xenos-d3d12` and `xenos-vulkan` instead of
  `d3d12` and `vulkan`. `any` still works. This is one line in
  `official/src/settings.cpp`, and the only change that the test build needed.
- The `vector_math` table of the manifest became an accuracy table. BFBC2 does
  not use it.

### Other projects

Checked 2026-12-29. None has something to take over now:

- **Skate fork:** no commits since 2026-12-08, see
  [below](#skate-fork-update-not-adopted). Its new open PRs (#34 to #40) are
  mostly for its native renderer, Linux and ARM.
- **ReGPU:** `main` is still our pin `f45bc151`. The Forza Horizon fork
  `FH1-ReImagined/ReGPU` has 14 commits of its own. If work on ReGPU continues,
  look at `0311caae` and `3db109a1`, which publish a resolve only after its copy
  is recorded.
- **bfbc2-tool-suite:** now written in Rust, 1,749 commits past the version we
  took file format knowledge from. It has a specification of the formats, an
  XMA2 decoder and a shader translator checked against BFBC2's Xbox shaders. It
  is a reference for texture and shader work, not a dependency. Commit
  `1dbf2fc` was used to audit [File formats](./FileFormats.md#sources).
- **BC2_Blender:** our own importer, version 0.10.0. It reads PC, Xbox 360 and
  Battlefield 1943 files, and its format notes were used in the same audit. It
  is GPL-3.0-or-later, so none of its code may be copied into this repository.
- **shiftglue-sdk and pinyon-shift:** active Vulkan work, specific to Forza. The
  way they prepare pipelines before play (`bff64c34`) is a useful example for the
  shader preparation that the official build still lacks.

## Skate fork update: not adopted

**Superseded** by [Leaving the Skate fork](#leaving-the-skate-fork).


Assessed 2026-12-29. The fork's `skate3-sdk-clean` branch moved from the pin
`7eb0faf` to `8cc12cdc`, 33 commits dated 2026-12-01 to 2026-12-08. They were
not built with BFBC2.

Changes that matter to BFBC2 on Windows:

- `1b587a7e` and `537f5bdb` hand audio credits back to the guest at a steady
  5.33 ms, instead of in bursts with large audio buffers.
- `3bdf42a9` reuses freed descriptor ranges and `25cd28af` binds safe root
  defaults, against AMD device hangs. Both are in the native-render RHI.
- `00754f77` opens config files by their Unicode path. BFBC2 covers this with
  [its own manifest](#unicode-paths-on-windows).
- `fe7ccb05` pins stock ImGui v1.92.5 and drops `RasterizerGamma`, which should
  make the ImGui fallback commit and gamma patch unnecessary.

Of the first 30 SDK patches, applied in order to `8cc12cdc`, 25 apply. The other
five have 12 rejected hunks:

| Patch | Rejected hunks | Cause |
| --- | --- | --- |
| `rexglue-gameplay-diagnostics.patch` | 2, `function_dispatcher.cpp` | The fork now logs guest state itself (`7dd7f58c`). |
| `rexglue-graphics-memory-and-readback.patch` | 2, D3D12 and Vulkan `command_processor.cpp` | The D3D12 hunk only changes formatting. |
| `rexglue-vfs-longest-symbolic-link.patch` | 2, `virtual_file_system.cpp` | The fork has its own longest-match lookup (`203fdeaf`); probably droppable. |
| `rexglue-runtime-settings-lifecycle.patch` | 3, `cvar.cpp` | Overlaps the new config reading and writing. |
| `rexglue-silent-audio-pacing.patch` | 3, `audio_system.cpp`, `sdl_audio_system.cpp` | The fork paces the silent driver too (`597e0fbb`); probably droppable. |

`rexglue-xam-content-root-name.patch` applies to `8cc12cdc` as well, because the
fork still has that defect.

## Unicode paths on Windows

Fixed 2026-12-29. The launcher and the SDK turn paths into narrow strings, which
Windows encodes in the PC's code page, while toml++ expects UTF-8. With v0.2.0
in a folder named with an accent, the launcher stopped with "Cannot load BFBC2
settings" and the game reported that `game_data_root` was missing. With letters
outside the code page, both ended with an unhandled exception.

[A manifest](../src/bfbc2_utf8.manifest) now makes UTF-8 the code page of the
game and the launcher, on Windows 10 1903 and later. It covers the SDK and the
project's own conversions, so the fork's `00754f77` was not ported. Keep the
manifest after an SDK update, because that commit does not change BFBC2's code.
Earlier launchers also cut a game folder off at its first accented letter when
they saved it. Such a config still loads; select the game folder again.

## Official SDK v0.12.0: not adopted

**Superseded** by [Leaving the Skate fork](#leaving-the-skate-fork).

**Checked 2026-12-29, v0.16.1:** neither v0.16.1 nor
`development` (`e6b7e0ee`) has the native renderer interface, and the D3D12
queue-fence defect is still in both. From v0.16.1, the copy of the root name in
`XamContentCreate` (`87fb6fd0`) is backported as
`rexglue-xam-content-root-name.patch`. This is a precaution: BFBC2's profile
save was seen to run on the calling thread, which the defect does not affect.
The PowerPC codegen fixes in that release do not matter here: the
generated code uses `mtfsf` only with the full mask 255, and none of `mftbu`,
`rotld`, `crnot`, `crclr`, `crset` or `crmove`.

Assessed 2026-11-30. BFBC2 explicitly stays on the pinned Skate SDK fork
(`7eb0faf`) and does **not** update to official
[ReXGlue v0.12.0](https://github.com/rexglue/rexglue-sdk/releases/tag/v0.12.0)
(`80d48f4`) for now. The blocker is the native renderer: v0.12.0 has no
`NativeGuestOutputRenderer`, `SetNativeGuestOutputRenderer` or `native_rhi`
(`nrhi`). These exist only in the Skate fork, and the BFBC2 native renderer
and its [observer patch](../patches/rexglue-native-render-observers.patch)
are built on them. Moving would mean replacing that layer, not only rebasing.

Other costs measured at the same time:

- None of the 30 `rexglue-*.patch` files apply to v0.12.0 (each checked
  independently with `git apply --check --ignore-space-change`). Upstream
  moved graphics sources from `src/graphics/` to `src/gpu/xenos/` and heap
  code to `src/kernel/memory.cpp`.
- Several local fixes are already upstream and would be dropped rather than
  ported: `AllocFixed` bounds (now `>= page_table_.size()`), vertex-buffer
  residency ([#510](https://github.com/rexglue/rexglue-sdk/issues/510),
  closed by `cf75b896f`), the CPU-write-before-watch texture case
  (`36cd208e9`), and probably the VFS status codes (`ba6b0b783`).
- The D3D12 queue-fence defect described [below](#1-d3d12-queue-fence-result-handling)
  is still present in v0.12.0 and `development`, at
  `src/gpu/xenos/d3d12/command_processor.cpp:2963`.
- The Skate fork had not moved past `7eb0faf`; fork PRs
  [#23](https://github.com/mchughalex/rexglue-skate3/pull/23) and
  [#26](https://github.com/mchughalex/rexglue-skate3/pull/26) were still open.

Revisit this when the native renderer can run on an official-SDK interface
(for example the title-side HLE route upstream recommends over command
processor changes), or when the Skate fork adopts a newer SDK. Until then,
backport individual upstream fixes onto the fork's patch stack as needed.

Upstream's [contributing policy](https://github.com/rexglue/rexglue-sdk/blob/development/docs/site/pages/contributing.md)
declines AI-generated code, issues and pull requests, and asks contributors
to discuss command-processor changes with maintainers first. Upstream
submissions listed in these notes must be written by a person.

## Context and coordination

- The local fixes are in
  [rexglue-graphics-memory-and-readback.patch](../patches/rexglue-graphics-memory-and-readback.patch),
  which touches 14 SDK files. The patch and its focused tests were uncommitted
  when assessed. The [SDK initializer](../scripts/Initialize-Sdk.ps1) applies
  it after the scalar floating-point patch.
- The pinned [Skate SDK fork](https://github.com/mchughalex/rexglue-skate3)
  was based on `7eb0faf7787f5e01333c228b8e3f03c32f7295ea`.
  [Fork PR #23](https://github.com/mchughalex/rexglue-skate3/pull/23) proposes
  an SDK upgrade; its source was `Kurtisone/rexglue-skate3` at
  `e955023855e06dfca56488f83edaf16d716018b2` when checked. Compare against
  its current head before backporting or submitting fixes.
- Official SDK `development` was at
  `bd833a2ab69d305f99ddf57418fc38ffec8af93d`; `main` was at
  `c94f5ebdcb3c9d1a460ca48e04f9758448f8d518`. Both contained the fence defect
  described below, as did the fork upgrade branch. Check the current SDK and
  its preferred PR base before preparing submissions.
- [Official PR #549](https://github.com/rexglue/rexglue-sdk/pull/549) changed
  shared-memory page tracking for an opt-in Vulkan performance optimization.
  It was closed without merging on 2026-11-14.
- The official SDK already used a locked bitmap copy for shared-memory
  refresh, rather than the pinned fork's bitmap-swap implementation. Review
  the remaining invalidation behavior against the target revision; do not
  assume the combined patch applies unchanged.
- The scalar-subnormal work is separate: see
  [fork PR #26](https://github.com/mchughalex/rexglue-skate3/pull/26) and
  [official PR #562](https://github.com/rexglue/rexglue-sdk/pull/562). Official
  PR #562 was closed without merging on 2026-11-23; fork PR #26 was still
  open on 2026-11-30.
- Official ReXGlue commit
  [`56cad34`](https://github.com/rexglue/rexglue-sdk/commit/56cad34b44557890ae4991cffe7aaa92432bb245)
  validates both sides of a physical protection request before callbacks can
  consume one-shot write watches. BFBC2 carries a focused adaptation for the
  older pinned Skate SDK; do not submit that compatibility friendship back to
  a newer tree that does not need it.

## ReGPU integration upstream candidates

The 2026-11-10 mainline refresh initially found ReGPU's issue and pull-request
lists empty. The two highest-rated code candidates were subsequently submitted
as [ReGPU PR #1](https://github.com/zer0ducksgiven/ReGPU/pull/1) and
[ReGPU PR #2](https://github.com/zer0ducksgiven/ReGPU/pull/2). Recheck the
tracker immediately before filing any remaining candidate because the original
empty-tracker observation is dated, not a reserved issue namespace.

On 2026-12-01 the pin moved from `3fc85761` to ReGPU `main` `f45bc151`
(PRs #1 and #3 to #13). The stack was rebased with `git rebase`: the R16 patch
was dropped (merged upstream), RGBA32F lost its R16 switch, the atomic
shader-cache patch now wraps upstream's `WriteCacheFile`, and the
stop-lifecycle patch is now ReGPU PR #2's content (`a2365ac`, normalized to
LF) plus a doorbell wake in `GpuStop`, which the notified command-processor
wait needs so that `Stop` does not time out on an idle ring. The other six
patches are unchanged. ReGPU's cache, lifecycle (20 runs of each mode),
linkcheck, resolve-layout, texture and ucode tests and
`bfbc2_regpu_settings_test` passed against the pinned SDK, and the
[2026-12-01 smoke runs](./Implementation/Testing.md#regpu-mainline-integration-smoke)
passed in the game, including a window close through `regpu::Stop`.

On 2026-12-29 ReGPU `main` was still `f45bc151`. The copy inside
[PGR4-ReGPU](https://github.com/zer0ducksgiven/PGR4-ReGPU) (`715ac0d0`,
2026-12-13) has newer performance work, such as static geometry in video memory
and lighter pixel shaders, that is not in ReGPU `main`.

PR #2's line endings were restored to LF on 2026-12-01 (`f798d05`); see
[ReGPU PR #2 rework](#regpu-pr-2-rework).

The upstream disposition of the remaining patches is:

| Local change | Upstream action | Evidence and remaining work |
| --- | --- | --- |
| [Notified command-processor wait](../patches/regpu-command-processor-wait.patch) | Focused ReGPU PR | Generic ring-doorbell change with an immediate rollback. Three BFBC2 trials reduced command CPU by 60.8% without changing packet semantics. Rebase and repeat the benchmark against current main. |
| [Foreign 1x MSAA view handling](../patches/regpu-foreign-1x-msaa-view.patch) | ReGPU PR after a focused regression | Fixes a generic 4x-view clear incorrectly covering only the top-left of a foreign 1x target. Add a minimal renderer test or reproducible trace that contains no game data. |
| [Memory-export draw count](../patches/regpu-memexport-draw-count.patch) | Keep local unless upstream wants diagnostics | Logging-only census used to prove BFBC2 has zero exporting draws on validated routes. It does not implement memory exports. |
| Native R16 textures (`regpu-r16-texture.patch`, since removed) | [ReGPU PR #1](https://github.com/zer0ducksgiven/ReGPU/pull/1), merged 2026-11-12 | Submitted the two-byte `DXGI_FORMAT_R16_UNORM` path with a focused format/source-size/fallback test. `REGPU_NO_NATIVE_R16=1` retains the decoded RGBA8 path for A/B testing and rollback. |
| [Native RGBA32F textures](../patches/regpu-rgba32f-texture.patch) | Separate ReGPU PR after a format test | Generic native-format support, but it should not be coupled to the R16 review merely because the patches share a table. |
| [Standalone 565 channel order](../patches/regpu-texture-565-channel-order.patch) | Issue or PR with conformance evidence | BFBC2 and ReXGlue evidence says standalone `k_5_6_5` has red in the low five bits, unlike BC endpoints. Because changing it may alter other titles, include an isolated payload test and call out compatibility risk. |
| [1D/2D texture weights](../patches/regpu-texture-weights.patch) | ReGPU PR after translator tests | Implements previously zero `getWeights1D`/`getWeights2D` results. Add instruction-level expected-output tests before submission. |
| [Atomic shader-cache publication](../patches/regpu-z-atomic-shader-cache.patch) | Compare with merged ReGPU PR #4 first | [ReGPU PR #4](https://github.com/zer0ducksgiven/ReGPU/pull/4) (merged 2026-11-12) writes cache files through a uniquely named temporary file and a rename; since 2026-12-01 the local patch calls its `WriteCacheFile`. What is left to submit is complete-file DXBC validation with corrupt-entry removal on load, and treating a file another worker already published as success. |
| [Compressed/versioned shader cache](../patches/regpu-zz-shader-cache-optimization.patch) | Design issue first | The measured 60.6% disk reduction is useful, but the change is large, introduces profiles and Windows compression APIs, and changes cache migration/pruning policy. Agree on format and portability before proposing code. |
| [Stop-and-join lifecycle](../patches/regpu-zzz-stop-lifecycle.patch) | [Open ReGPU PR #2](https://github.com/zer0ducksgiven/ReGPU/pull/2), changes requested | See [ReGPU PR #2 rework](#regpu-pr-2-rework). Submits public idempotent `Stop()`, optional `Host::joinThreads` coordination, ordered cache/resource teardown, and deterministic normal/debug/no-host-join/concurrent-stop coverage. |
| [Resolve/fetch layout fallback](../patches/regpu-zzzz-resolve-fetch-layout.patch) | Design issue first | Correctly preserves BFBC2's tiled-resolve/linear-fetch reinterpretation, but choosing guest memory over a logical host image is subtle and needs cross-title rules and a generic test. |

Two host-side findings need separate treatment:

- ReGPU's `LiveSwitch` treats every nonempty value, including `"0"`, as
  enabled. This forced
  [the BFBC2 adapter](../src/bfbc2_regpu_settings.cpp) to remove an explicit
  `REGPU_NO_SETTLED_SKIP=0` before ReGPU reads the environment. File a design
  and documentation issue before changing global parsing semantics; existing
  users may rely on presence-only switches.
- Defaulting `REGPU_NO_SETTLED_SKIP=1` is BFBC2 policy, not a generic ReGPU
  fix. Upstream already exposes the switch. Keep the default local unless
  broader title evidence supports changing upstream behavior.

Do not file the sampled one-draw frontend skip or the two recovered first-use
compilation waits yet. The skip reason was not traced, and the waits did not
reproduce in a second fresh-profile sequence. They are honest local caveats,
not actionable upstream reports.

## Windows high-DPI presentation

The pinned SDK's Win32 entry point has a TODO to establish DPI awareness via a
manifest before creating windows. BFBC2 has its own manifest for that since
2026-12-30; see
[Windows high-DPI presentation](./Implementation/KnownIssues.md#windows-high-dpi-presentation-fixed).
Before proposing an SDK or project-template change, check current upstream
manifests and test multiple monitors.

## Proposed PRs

### 1. D3D12 queue-fence result handling

**Recommended first PR:** small, generic, and independently demonstrable.
Still present on 2026-12-29 in v0.16.1
(`src/gpu/xenos/d3d12/command_processor.cpp:3000`), `development` and the Skate
fork's `8cc12cdc`. On 2026-11-30, checked in v0.12.0, no matching issue or PR
was found. The fence-completion event is auto-reset and unsignaled, so a
successful `Signal` leads to an infinite wait on an unarmed event.

In the [upstream command processor at the assessed revision](https://github.com/rexglue/rexglue-sdk/blob/bd833a2ab69d305f99ddf57418fc38ffec8af93d/src/graphics/d3d12/command_processor.cpp#L3117),
an `HRESULT` from queue `Signal` is used as a boolean inside `SUCCEEDED`.
Successful `Signal` normally returns `S_OK` (zero), so short-circuit
evaluation skips `SetEventOnCompletion`; the outer `SUCCEEDED` still treats
the resulting zero as success. The code can then wait on an unarmed event.
Signal and event-registration failures also need to be reported separately.

The local [queue-fence helper](../third_party/rexglue-sdk/include/rex/graphics/d3d12/queue_fence.h)
checks each `HRESULT` directly. The
[policy test](../tests/bfbc2_readback_policy_test.cpp) covers success and
both failure paths with fakes. The
[D3D12 fence test](../tests/bfbc2_d3d12_fence_test.cpp) uses a real blocked
WARP queue and checks all 256 copied bytes after completion. These exercise the
shared helper and readback policy, not the complete command processor. Port a
regression into the SDK and add command-processor coverage where practical.

### 2. Texture and shared-memory invalidation

Guest writes could occur after a texture snapshot was taken but before its
invalidation watch was registered. A separate race could mark a base or mip
component current even though it became outdated after load preparation.
The local fix arms watches earlier, marks only prepared components current,
and makes failed loads eligible for retry.

Additionally, refreshing shared-memory validity must notify texture watches
for discarded CPU-backed pages while retaining GPU-written pages. The local
fix also avoids duplicate watch notifications during cache clearing. The
official SDK's assessed [refresh implementation](https://github.com/rexglue/rexglue-sdk/blob/bd833a2ab69d305f99ddf57418fc38ffec8af93d/src/graphics/shared_memory.cpp#L100)
already used a lock and bitmap copy, so establish which watch-notification
changes are still needed on the chosen base rather than porting the pinned
fork's bitmap fix wholesale.

**Partly fixed upstream (2026-11-30 check).** Official `36cd208e9` keeps a
texture outdated when the CPU writes it before it is watched, which covers the
first race. The prepared-component race and the refresh watch notifications
have not been checked against `development`.

[Texture regressions](../tests/bfbc2_texture_invalidation_test.cpp) reproduced
both lost-invalidation cases before the local fix. They cover base and mip
components, batched and standalone loading, refresh, and retries.
[Shared-memory regressions](../tests/bfbc2_shared_memory_test.cpp) cover
refresh, cache clears, and preservation of GPU-written pages. Reproduce the
remaining issues against current upstream and split these changes further if
they can be reviewed and tested independently.

### 3. Deferred physical-alias watches

A physical page can be cached before one of its guest aliases is allocated or
writable. The old implementation skipped that alias's write watch; after
allocation, a guest write through it could leave the cached page stale.
The local [physical-memory implementation](../third_party/rexglue-sdk/src/system/xmemory.cpp)
retains pending watches and rearms them when allocation or protection permits.
Making an alias available without a CPU write must not by itself discard
GPU-written data; debug heap scribbling, however, is a write.

The [shared-memory test](../tests/bfbc2_shared_memory_test.cpp) reproduced
the missed upload before the fix and covers allocation modes, reserve and
recommit, protection changes, 4 KiB, 64 KiB, and 16 MiB guest pages,
GPU-written neighbors, and heap scribbling.

Official commit `56cad34` fixes a related callback-ordering defect: the old
`PhysicalHeap::Protect` could fire callbacks after validating one heap range,
then fail when the translated parent or local alias range was invalid. A
callback that consumed a deferred write watch could therefore invalidate a
cached page even though protection never changed. The local
[`rexglue-physical-protect-range-validation.patch`](../patches/rexglue-physical-protect-range-validation.patch)
extracts `BaseHeap::CheckProtectRangeLocked`, preflights the parent and local
ranges, and only then fires callbacks. The pinned SDK also needs
`friend class PhysicalHeap`; this is an adaptation detail, not part of the
generic behavior.

`FailedProtectionPreservesDeferredWatches` reserves and commits one page, asks
to protect two, verifies that the request fails, verifies no extra shared
memory upload occurred, then writes the valid page and verifies its deferred
watch still triggers an upload. The Windows
[physical-watch test](../tests/PhysicalMemoryWatch.Tests.ps1) checks that a
host protection failure terminates with an explicit fatal error.

The callback-ordering fix is already official; keep only the older-SDK
adaptation local. The broader deferred-alias implementation remains a
separate, higher-risk PR: review host-page granularity, locking, alias and
watch lifetimes, and concurrent allocation/protection transitions on each
supported platform. Discuss the current fatal-error policy with maintainers
before upstreaming it.

### 4. Delayed resolve readback

A previous readback slot could be used before its GPU submission completed,
or an in-flight buffer could be evicted. The local change checks readiness,
mapping and written length, selects a safe action for the readback mode, and
retains in-flight buffers. It also checks Vulkan mapped-memory invalidation.

The [readback policy test](../tests/bfbc2_readback_policy_test.cpp) covers
completed, pending, unwritten, unmapped, missing, and undersized slots. The
[WARP test](../tests/bfbc2_d3d12_fence_test.cpp) exercises a real blocked
queue, but not the complete D3D12 or Vulkan command processor. Add
backend-level coverage and validate buffer lifetime and failure handling on
both backends before submission.

### 5. Vertex-buffer residency

Both backends could reuse a residency decision solely because vertex-fetch
constants were unchanged, even after guest memory changed. The local change
requests the needed ranges through shared-memory validity tracking on each
draw. The [shared-memory test](../tests/bfbc2_shared_memory_test.cpp) checks
that a guest write causes a subsequent vertex-buffer request to upload again;
it is not a full GPU-draw test.

**Fixed upstream (2026-11-30 check).** Official issue
[#510](https://github.com/rexglue/rexglue-sdk/issues/510) tracked the same
stale vertex-buffer symptom and was closed as completed on 2026-11-14 by
`cf75b896f` ("request the shared memory range when a vertex fetch goes out of
sync", both backends). Nothing to submit; drop the local change when moving to
an SDK that includes it.

### 6. Fixed heap-allocation bounds

The pinned SDK's `BaseHeap::AllocFixed` checked an inclusive last-page index
with `>` rather than `>=`. A fixed range ending exactly one page beyond the
heap could therefore index past its page table. A synthetic heap test reproduced
the debug STL assertion before the local fix. The fix checks the page count
against the remaining table size before calculating the last page, preserving
the existing zero-size rounding behavior. The
[shared-memory regression](../tests/bfbc2_shared_memory_test.cpp) covers the
valid boundary and out-of-range requests.

**Fixed upstream (2026-11-30 check).** Official `BaseHeap::AllocFixedLocked`
in `src/kernel/memory.cpp` now rejects an end page `>= page_table_.size()`.
Nothing to submit. Separately,
the physical-heap allocation paths have TODOs to roll back a successful parent
operation if pinning the guest alias fails. That failure has not been
reproduced; rollback for `AllocFixed` must account for pre-existing allocations
and should not be assumed safe without focused tests.

## Validation and submission guidance

- Use the [focused regression commands](./Implementation/Testing.md#focused-regression-tests)
  to reproduce the local results. The graphics tests passed on Windows; the
  D3D12 integration portion used WARP. They do not prove full rendering
  correctness or cross-platform behavior.
- Port generic, synthetic regressions into the SDK's own tests. Where
  applicable, demonstrate failure on the target upstream revision and success
  after each isolated fix. Do not include game-derived traces, screenshots, or
  assets in upstream submissions.
- Build and test against a fresh appropriate upstream revision, including
  failure paths and both graphics backends where relevant. The local SDK
  holds the whole patch series as uncommitted changes; do not reset it to
  prepare an upstream PR. See the
  [setup guide](./Implementation/SdkSetup.md#initialization).
- The post-fix mission-2 samples showed an intact popup and visible weapon in
  two short runs, but both encountered shutdown errors. Intermittency and
  limited sampling mean none of these fixes is proven to resolve the reported
  visual symptoms. See [Rendering](./Rendering.md) for the evidence and
  limitations.

## Separate texture-override pilot

The experimental D3D12 texture-override work is stored in
[rexglue-texture-overrides.patch](../patches/rexglue-texture-overrides.patch)
after the graphics patch. Its local PC asset exporter is BFBC2-specific, while
the runtime matching and binding hook is in the SDK. It is separate from the
correctness-fix PR candidates above and has not been assessed as an upstream
PR proposal.

Before considering submission, review the generic configuration and pack
interface, content-identity ambiguity, shader and resource lifetime coverage,
performance, Vulkan behavior, and licensing of the separate Blender plugin
integration. Keep game-derived packs, screenshots, and traces out of any
submission. See [Local PC texture overrides](./Implementation/TextureOverrides.md)
for what the pilot actually verifies.

## Native renderer and VFS patches

These patches were extracted from an unpublished SDK commit on 2026-11-02;
see [SDK reproducibility](./Implementation/NativeRenderingPlan.md#sdk-reproducibility).
None has been checked against current official SDK `development`, the Skate
fork's head, or [fork PR #23](https://github.com/mchughalex/rexglue-skate3/pull/23).
Do that before filing anything. The two graphics patches were compared with the
headers of the official v0.16.1 on 2026-12-30; the results are below.

| Patch | Upstream action | Target |
| --- | --- | --- |
| Native-render observers | Issue now; PR after the API settles | Skate SDK fork |
| Primary ring-buffer module handoff | PR | Fork, then official SDK if applicable |
| Graphics-system abstraction | PR now that ReGPU R4 passed | Fork; the official SDK has its own interface |
| VFS longest-prefix symbolic links | PR | Fork, then official SDK if applicable |
| VFS status codes | PR, adapted | Fork, then official SDK if applicable |
| VFS full-path alias precedence | Issue first | Fork |
| `.hpd` read-position logging | Keep local | — |

### Primary ring-buffer module handoff

[rexglue-primary-ringbuffer-handoff.patch](../patches/rexglue-primary-ringbuffer-handoff.patch)
serializes ring configuration through the GPU worker and resets both command
ring pointers when a title initializes a replacement ring. BFBC2 initializes
one ring in `Splash.xex` and another shortly after `Game.xex` is registered.
Keeping Splash's nonzero write pointer while switching the backing address
allowed the worker to parse unpublished Game-ring memory and intermittently
hit the generic primary-ringbuffer assertion.

The patch also makes command-processor callback queuing thread-safe and logs
the packet header and ring offsets if a complete packet still fails. These are
generic command-processor lifecycle fixes rather than BFBC2-specific behavior.

### Graphics-system abstraction

[rexglue-graphics-system-abstraction.patch](../patches/rexglue-graphics-system-abstraction.patch)
lets a title inject an `IGraphicsSystem` that is not a ReXGlue
`GraphicsSystem` (the [ReGPU experiment](../TODO.md#regpu)). It moves ring
setup, read-pointer writeback, the interrupt callback, and shader storage onto
the interface, adds `provider()` and `presenter()` getters that return null by
default, and removes the unchecked `static_cast`s in `xboxkrnl_video.cpp` and
`ReXApp`. `GraphicsSystem` already implemented every method, so the stock
D3D12 and Vulkan paths are unchanged. A unit test injects a fake system.

This is a generic SDK change with no ReGPU types. The ReGPU R4 gate passed:
two fresh-profile Default -> Splash -> Game sequences replaced the drained
ring, reached the first SP_01 checkpoint, and completed its save cycle. Rebase
the fake-system regression and patch against the current fork, then prepare a
focused PR.

The official SDK v0.16.1 does not need it. A module named `rexgpu-<family>-<name>`
can register its own graphics driver there (`rex/driver_module.h`), and
`IXenosGraphicsDriver` in `rex/gpu/xenos_graphics_driver.h` has the calls for the
ring buffer, the read pointer and the GPU registers. The ReGPU adapter has not been
tried with it.

### Native-render frame and draw observers

[rexglue-native-render-observers.patch](../patches/rexglue-native-render-observers.patch)
adds three hooks beside `NativeGuestOutputRenderer`:

- A guest frame-boundary observer, called from `VdSwap` on the guest thread.
- A per-draw observer, called on the command-processor thread before each
  non-copy draw is issued. The base `CommandProcessor` fills it once for both
  backends. It exposes the 512 float constants, primitive type, index count,
  vertex and pixel shader ucode hashes, index-buffer guest address and format,
  and raw render-target, depth, color-mask, and viewport registers.
- A command-swap observer, called on the command-processor thread when the
  `VdSwap` packet is executed. It runs before `IssueSwap`, and therefore before
  the native guest-output renderer, for the same frame. It is ordered with the
  draw observer: every draw observed since the previous command swap belongs
  to this frame.

It also adds `nrhi::kTexturePlacementAlignment` (512).

Any title-specific renderer built on the native-output interface needs this
kind of observation, so the use case is generic. That interface exists only in the
Skate fork: the headers of the official SDK v0.16.1 have no guest-output callback,
draw observer or native RHI. Open an issue on the fork describing the use case
before submitting a PR, because the API is likely to change:

- The command processor's `counter_` is not a swap ordinal. In SP_02 it
  advanced by 3 per command swap, so the observation does not expose it.
  Observers count command swaps themselves.
- Coverage validation still needs vertex-fetch addresses; the index-buffer
  address is already present.
- Each observer and its user data are stored as two separate atomics, and
  unregistering does not wait for in-flight callbacks. The existing
  `SetNativeGuestOutputRenderer` has the same limitation. Callers cannot
  safely destroy `user_data` after unregistering, because a callback that
  already loaded the pointer may still run. BFBC2 compensates on its side:
  its observers check a global mutex-guarded owner, and renderer shutdown
  takes the render mutex and switches the mode off before it releases any
  state (finding 7 in the
  [renderer audit](./Implementation/NativeRenderingPlan.md#findings)). A
  draining SDK registration API was deliberately not added. `OnShutdown` can
  run while guest and command-processor threads are still terminating, and a
  blocking unregister could add to the existing shutdown-watchdog problems.
  Propose a draining API upstream only with a defined shutdown order, for
  example a reader count or epoch that unregistration waits on.
- The draw observation points directly into the live register file. Document
  that it is callback-scoped, or copy only the requested ranges.

Draws cost one atomic load when no observer is registered. Measure the
per-draw cost with an observer registered before proposing it. The alignment
constant is small and generic, and can be submitted with any related `nrhi`
change.

### VFS symbolic-link resolution

These three patches apply in sequence to `virtual_file_system.cpp`. They
support BFBC2's exact package aliases and archive overlays; see
[Architecture](./Architecture.md).

- [Longest-prefix matching](../patches/rexglue-vfs-longest-symbolic-link.patch):
  the SDK selected the first prefix match in `std::unordered_map` iteration
  order. With nested aliases, the selected target therefore depended on hash
  order. The patch chooses the longest match and breaks ties
  lexicographically. This is a generic determinism fix and the best PR
  candidate; add an SDK unit test with two nested aliases. On 2026-11-30
  official `development` stored links in a vector and took the first match in
  registration order: deterministic, but still not the longest match.
- [Status codes](../patches/rexglue-vfs-status-codes.patch) (official
  `ba6b0b783` likely covers this; verify before filing): a missing parent
  now returns `STATUS_OBJECT_PATH_NOT_FOUND` and a missing leaf returns
  `STATUS_OBJECT_NAME_NOT_FOUND`, instead of `STATUS_NO_SUCH_FILE` for both.
  This matches NT semantics. The hunks also edit the fork-specific
  `LogSkate3ChanCenterStreamFileOpen` calls, so adapt them for official SDK.
- [Full-path alias precedence](../patches/rexglue-vfs-full-path-symbolic-link.patch):
  when opening without a root entry, `OpenFile` first resolves the full path
  through symbolic links, before parent and child lookup. An exact full-path
  alias therefore takes precedence over, or stands in for, an entry under the
  parent device. This changes lookup precedence for every title that
  registers such aliases. Discuss it in an issue before proposing it.

### Patches recovered from SDK pin `f2523cf`

The SDK pin `f2523cf` (2026-11-03) carried two changes that no patch
reproduced. They were extracted on 2026-11-03 so that `7eb0faf` plus the
patch series matches the pin; see the
[R2 notes](https://github.com/Tzeentchnet/BFBC2-Recomp/blob/dad9eae/docs/Implementation/ReGPUPlan.md#r2-generalize-the-rexglue-graphics-system-boundary)
in the former ReGPU plan.
Neither has been assessed for upstream yet.

- [rexglue-silent-audio-pacing.patch](../patches/rexglue-silent-audio-pacing.patch)
  makes the silent audio driver release the guest's frame semaphore from a
  consumer thread at a 5.33 ms cadence, not immediately from `SubmitFrame`,
  and lets `SDLAudioSystem::DestroyDriver` delete a non-SDL driver.
- [rexglue-synthetic-input-packet-numbers.patch](../patches/rexglue-synthetic-input-packet-numbers.patch)
  advances the synthetic input packet number only when the injected state
  changes, keeps it at or above the physical packet number, and adds
  `WasOwnedSyntheticInputSequenceApplied`.

### Lost audio devices

Fixed 2026-12-31; see
[Known issues](./Implementation/KnownIssues.md#no-sound-after-the-audio-device-was-gone-fixed).

- [rexglue-sdl-audio-device-migration.patch](../patches/rexglue-sdl-audio-device-migration.patch)
  is SDL's own fix
  [`5ff9c119f`](https://github.com/libsdl-org/SDL/commit/5ff9c119fcd40bcd0b7b62283df0b3b8b6d7994d)
  of 2026-07-19 for the pinned SDL. After two streams moved to a new default device, SDL
  used freed memory when they were closed. Drop the patch once the SDK has a newer SDL.
- [rexglue-audio-device-recovery.patch](../patches/rexglue-audio-device-recovery.patch)
  adds a thread to `SDLAudioSystem` that closes and reopens devices that no longer ask
  for sound. By its cause the defect is not specific to BFBC2, but to titles with a
  Win32 window and XInput on this SDK. SDL must quit audio on the thread that pumps
  its events, so the reopening runs there when SDL is also used for controllers or
  windows. Whether the official SDK has the defect was not checked.

### Screen tearing

Added 2026-12-31; see
[Known issues](./Implementation/KnownIssues.md#screen-tearing-and-a-slow-game-behind-the-menu-fixed).

[rexglue-prevent-tearing.patch](../patches/rexglue-prevent-tearing.patch) adds the
setting `prevent_tearing` to the presenters for Direct3D 12 and Vulkan. It also keeps
`d3d12_strict_vsync_present` from slowing the guest down while UI is drawn. That defect
is not specific to BFBC2. With Vulkan's FIFO modes chosen by hand, without
`prevent_tearing`, it is still there. Whether the official SDK has it was not checked.

### Local diagnostics

The `.hpd` read-position field folded into
[rexglue-handle-table-and-io-diagnostics.patch](../patches/rexglue-handle-table-and-io-diagnostics.patch)
is BFBC2 investigation logging and should stay local. The handle-table
allocation change in the same patch was not assessed in this pass.

[rexglue-memexport-census.patch](../patches/rexglue-memexport-census.patch)
adds the default-off `--memexport_census` log (exporting draws, their
destination ranges, and later draws that fetch from them) and a public
`TextureCache::GetFetchConstantGuestRanges` helper. It is generic, but it was
written for the ReGPU R0 census, so keep it local unless another title needs
it.
