# Upstream SDK graphics notes

Last assessed: 2026-11-01

The mission-2 rendering investigation found several general ReXGlue SDK
correctness defects. They are candidates for upstream fixes, not BFBC2-specific
decompilation changes. Submit them as focused, independently tested changes
rather than as one large graphics patch.

These notes record the assessment at the date above. Branches, open PRs, and
the local worktree may have changed since then. No graphics PR had been
submitted as of this assessment.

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
- [Official PR #549](https://github.com/rexglue/rexglue-sdk/pull/549) changes
  shared-memory page tracking for an opt-in Vulkan performance optimization.
  It overlaps the area of several proposed fixes but was not identified as a
  direct duplicate. Recheck its current design and coordinate with its author.
  The duplicate search was not exhaustive.
- The official SDK already used a locked bitmap copy for shared-memory
  refresh, rather than the pinned fork's bitmap-swap implementation. Review
  the remaining invalidation behavior against the target revision; do not
  assume the combined patch applies unchanged.
- The scalar-subnormal work is separate: see
  [fork PR #26](https://github.com/mchughalex/rexglue-skate3/pull/26) and
  [official PR #562](https://github.com/rexglue/rexglue-sdk/pull/562).

## Windows high-DPI presentation

The current BFBC2 executable does not declare DPI awareness in its embedded
manifest. The pinned SDK's Win32 entry point has a TODO to establish awareness
via a manifest before creating windows. A process-only compatibility layer
improved the measured presentation surface in a short BFBC2 test; see
[Windows high-DPI presentation](./Implementation/KnownIssues.md#windows-high-dpi-presentation).
Before proposing an SDK or project-template change, check current upstream
manifests and test window sizing, input, and multiple monitors. Ownership of
the permanent fix is not yet established.

## Proposed PRs

### 1. D3D12 queue-fence result handling

**Recommended first PR:** small, generic, and independently demonstrable.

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
GPU-written neighbors, and heap scribbling. The Windows
[physical-watch test](../tests/PhysicalMemoryWatch.Tests.ps1) checks that a
host protection failure terminates with an explicit fatal error.

Treat this as a separate, higher-risk PR: review host-page granularity,
locking, alias and watch lifetimes, and concurrent allocation/protection
transitions on each supported platform. Discuss the current fatal-error
policy with maintainers before upstreaming it.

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

Benchmark the per-draw cost on D3D12 and Vulkan and investigate whether
watch-driven invalidation can preserve the optimization without sacrificing
correctness. Submit this separately from the other fixes.

### 6. Fixed heap-allocation bounds

The pinned SDK's `BaseHeap::AllocFixed` checked an inclusive last-page index
with `>` rather than `>=`. A fixed range ending exactly one page beyond the
heap could therefore index past its page table. A synthetic heap test reproduced
the debug STL assertion before the local fix. The fix checks the page count
against the remaining table size before calculating the last page, preserving
the existing zero-size rounding behavior. The
[shared-memory regression](../tests/bfbc2_shared_memory_test.cpp) covers the
valid boundary and out-of-range requests.

This is a candidate for a small, independent SDK submission after checking
the current upstream revision and reproducing the regression there. Separately,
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
  failure paths and both graphics backends where relevant. The existing dirty
  SDK has unrelated initializer patch conflicts; do not reset it to prepare
  an upstream PR. See the [setup limitation](./Implementation/SdkSetup.md#known-setup-limitation).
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
