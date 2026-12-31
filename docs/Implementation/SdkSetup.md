# Setup and SDK initialization

The project pins ReXGlue to Skate 3 Recomp's SDK fork. The commands below use
PowerShell from the repository root and the Windows AMD64 debug preset.

That pin is due to be replaced; see
[Leaving the Skate fork](../UpstreamNotes.md#leaving-the-skate-fork). Until
then, set up the SDK as described here. The build that will replace this one is
described in [Build on the official SDK](./OfficialSdk.md).

## Supported disc

The initial analysis is pinned to this Xbox 360 revision:

| Property | Value |
| --- | --- |
| Title | Battlefield: Bad Company 2 (USA, Korea) (En,Fr) |
| Image size | `7,838,695,424` bytes |
| SHA-256 | `A35879C8EB1AAEB3AB30EA9EDDB2966287DB7BD264F93E33C667093346A99FA2` |

You must provide your own legally obtained disc image. Other revisions require
separate function maps and validation.

## Prerequisites

- Git
- CMake 3.25 or newer
- Ninja
- Clang 18 or newer
- Visual Studio 2022 C++ build tools on Windows
- [`extract-xiso`](https://github.com/XboxDev/extract-xiso)

## Initialization

The [initializer](../../scripts/Initialize-Sdk.ps1) applies the project's
reproducible SDK patches, including codegen, dynamic-module, guest-thread
callback, precise scalar floating-point, and graphics changes.
The experimental texture-override patch follows the graphics memory and
readback patch in that sequence. The focused physical-protection range
validation patch follows the graphics memory/readback patch and runs before
the primary-ringbuffer handoff patch. Thirteen patches come last:
`rexglue-swap-timing.patch` for the
[session report](./LauncherAndRuntimeSettings.md#session-report-in-the-log),
`rexglue-shader-storage-progress.patch` for the
[shader preparation](./LauncherAndRuntimeSettings.md#shader-preparation-at-the-first-start),
`rexglue-xam-content-root-name.patch`, a
[backported save fix](../UpstreamNotes.md#official-sdk-v0120-not-adopted),
`rexglue-scene-upscaler.patch` and `rexglue-presenter-fsr1.patch` for
[upscaling](./Upscaling.md), then `rexglue-vulkan-stencil-transfer.patch`,
`rexglue-nvidia-bindful-cube-maps.patch`, `rexglue-fixed16-blending.patch`,
`rexglue-tfetch2d-layers.patch` and `rexglue-newest-resolve-readback.patch` for five
[rendering defects](./KnownIssues.md#missing-models-on-vulkan-fixed),
`rexglue-scene-upscaler-vulkan.patch` for upscaling with FSR 3.1 and 4 on Vulkan,
`rexglue-audio-device-recovery.patch` for
[lost audio devices](./KnownIssues.md#no-sound-after-the-audio-device-was-gone-fixed), and
`rexglue-prevent-tearing.patch` for
[screen tearing](./KnownIssues.md#screen-tearing-and-a-slow-game-behind-the-menu-fixed).
Two more patches change the SDK's copy of SDL.

The Skate SDK currently references an ImGui docking commit that was removed by
an upstream history rewrite. The script uses a surviving docking revision from
the same snapshot date and reapplies the SDK's small font-rasterizer gamma patch
until the SDK fork updates its pin.

Initialize the pinned SDK and its dependencies:

```powershell
.\scripts\Initialize-Sdk.ps1
```

The script can be run again on an initialized SDK, for example after a pull
adds a patch or after an interrupted run. It works out how many patches of the
series the SDK already holds and applies only the rest, restores submodules
that an interrupted checkout left without files, and reattaches ImGui if its
repository is already stored.

Two cases still stop it:

- Local edits in a file that the patches change. The script then falls back to
  checking each patch alone, and a patch whose lines a later one changed is
  reported as not applying cleanly. Nothing is overwritten. Move the edits into
  a patch, or put them aside, and run the script again. Do not reset the SDK
  before saving them.
- An `index.lock` left by a git process that was stopped. Git names the file.
  Delete it only when no git process is running, then run the script again.

### Change an SDK patch

An initialized SDK always shows local changes in `git status`, because the
patches are applied but not committed. Do not reset it and do not commit the
submodule.

A patch must be generated against the tree that the patches before it produce.
A temporary index does that without touching the files. Edit the files in
`third_party\rexglue-sdk` first, then run this from the repository root:

```powershell
$sdk = "third_party/rexglue-sdk"
$name = "rexglue-xam-content-root-name.patch"   # the patch to change
$files = "src/kernel/xam/xam_content.cpp"       # every file that it changes
$series = Select-String .\scripts\Initialize-Sdk.ps1 `
  -Pattern '^\s+"(rexglue-[\w-]+\.patch)" =' |
  ForEach-Object { $_.Matches[0].Groups[1].Value }

$env:GIT_INDEX_FILE = "$env:TEMP\bfbc2-sdk.index"
git -C $sdk read-tree HEAD
foreach ($patch in $series) {
  if ($patch -eq $name) { break }
  git -C $sdk apply --cached --ignore-space-change "$PWD/patches/$patch"
}
git -C $sdk diff --output="$PWD/patches/$name" -- $files

# Check: the whole series must reproduce the working files.
git -C $sdk read-tree HEAD
foreach ($patch in $series) {
  git -C $sdk apply --cached --ignore-space-change "$PWD/patches/$patch"
}
git -C $sdk diff --stat
Remove-Item Env:GIT_INDEX_FILE
```

- The last command may list only `thirdparty/imgui` and `thirdparty/sdl3`, which
  have patches of their own.
- Some patches start with a few lines that explain them. The new file does not
  have them, so copy them back.
- This works as written for a patch whose files no later patch changes.
  Otherwise the new patch also picks up the later changes. Remove those by hand,
  and run the check again.
- Add a new patch at the end of the list in
  [Initialize-Sdk.ps1](../../scripts/Initialize-Sdk.ps1).

[SDK reproducibility](./NativeRenderingPlan.md#sdk-reproducibility) describes
what went wrong before this was done consistently.

## Extract the disc

Extract the supported image into the ignored `game` directory:

```powershell
.\scripts\Extract-Game.ps1 `
  -IsoPath '.\Battlefield - Bad Company 2 (USA, Korea) (En,Fr).iso' `
  -ExtractXisoPath 'C:\path\to\extract-xiso.exe'
```

## Generate and build

Configure the project and run code generation:

```powershell
cmake --preset win-amd64-debug
cmake --build --preset win-amd64-debug --target bfbc2_recomp_codegen
```

Reconfigure after generation so CMake discovers the emitted source lists, then
build:

```powershell
cmake --preset win-amd64-debug
cmake --build --preset win-amd64-debug
```

Generated C++ remains local because it is derived from the user-supplied game
binary. See the [README](../../README.md#build-from-source) for launch instructions.

### Every build compiles the whole SDK again

If each build repeats about 220 steps and Ninja prints
`warning: premature end of file; recovering`, its dependency log is damaged,
usually because a build was killed. Ninja then loses every new entry again at
the next start. To repair it:

1. Make a copy of `.ninja_deps` and `.ninja_log` in the build folder, for example
   `out\build\win-amd64-debug`.
2. Run `ninja -t recompact` in that folder.
3. Build once more. That build is still long; the next one is short again.

`ninja -n` always reports `Re-running CMake`. That is not the cause.

## Package a release

Commit everything, then tag the commit (`git tag v0.2.0`). CMake puts the
result of `git describe` in the log of every build, and reads it only when it
configures. Then configure and build the `win-amd64-release` preset as above,
from a Visual Studio x64 developer prompt. Build the pipeline list for the
[shader preparation](./LauncherAndRuntimeSettings.md#shader-preparation-at-the-first-start)
from your own Direct3D 12 shader storage, and package both:

```powershell
cmake --build --preset win-amd64-release --target bfbc2_pipeline_list_tool
.\out\build\win-amd64-release\bfbc2_pipeline_list_tool.exe `
  --game .\game `
  --storage "$env:USERPROFILE\Documents\bfbc2_recomp\cache\shaders\shareable" `
  --output .\out\pipeline-list\bfbc2_pipeline_list.bin
.\scripts\Package-Release.ps1 -Version 0.2.0
```

The tool merges all render scales, and `--storage` can be repeated to add other
folders. Play the levels that the list should cover first, with
`store_shaders` on (the default). It leaves out pipelines whose shaders are not
in the game files. Build the list again after an SDK update that changes the
storage format; ReXGlue discards an old one. The list is made from the game, so
it goes into the release zip only and is never committed.
`Package-Release.ps1` stops if it is missing; `-NoPipelineList` packages
without it.

This writes `out\release\BFBC2Recomp-v0.2.0-Windows-x64.zip` with the game,
the launcher, their runtime DLLs, `bfbc2_pipeline_list.bin`,
`recomplauncher.json` and the third-party notices at the top. It never includes `bfbc2_recomp.toml`, logs, debug
symbols or game data. Attach the zip to a GitHub release tagged `v0.2.0`;
RecompLauncher installs from there.

## Optional ReGPU build

The experimental ReGPU graphics system
([status and open work](../../TODO.md#regpu)) is off by default. With `BFBC2_ENABLE_REGPU=OFF`,
nothing is fetched or built for it. It is supported only with the
`win-amd64-*` presets; other presets fail at configure time.

Additional prerequisites when it is on:

- The Windows Python launcher, so that `py -3` runs. ReGPU's build embeds its
  FSR 1 compute shaders with a Python script.
- `fxc.exe` from the Windows SDK on `PATH` for both configure and build, for
  example `C:\Program Files (x86)\Windows Kits\10\bin\10.0.26100.0\x64`. The
  configure error names the newest one it finds.
- Network access on the first configure of each build directory. CMake clones
  ReGPU `f45bc151` and a sparse checkout of the FidelityFX SDK v2.4.0 FSR 1
  headers (about 1 MB) into `<build>/_deps`. To use an existing FidelityFX
  tree, set `BFBC2_REGPU_FFX` to its `Kits/FidelityFX` folder.
- The ReGPU checkout in `<build>/_deps/regpu-src` belongs to the build. Its
  patch step resets it to the pin and applies every `patches/regpu-*.patch`
  in name order, so edits made there are lost. Change ReGPU through a patch;
  adding or editing one triggers the step on the next build.
- At run time, ReGPU compiles translated shaders through Microsoft's
  `d3dcompiler_47.dll` and loads it from beside the executable first. The
  Windows SDK ships a redistributable copy in `Redist\D3D\x64`.

ReGPU links `d3d12`, `dxgi`, `onecore`, `ws2_32`, `winmm`, and
`synchronization`. Use a separate build directory so the normal tree keeps
the option off:

```powershell
cmake --preset win-amd64-debug -B out/build/regpu-debug -DBFBC2_ENABLE_REGPU=ON
cmake --build out/build/regpu-debug --target regpu_linkcheck
```

The generated game translation units can exhaust memory at Ninja's default
parallelism in the optimized ReGPU build. If that occurs, resume the same
build with `cmake --build out\build\regpu-relwithdebinfo --parallel 2`;
completed objects are reused.

The pinned SDK predates ReXGlue's `rex/ppc/func.h`, so ReGPU builds with a
one-line compatibility header from `cmake/regpu_compat`.

See [Upstream notes](../UpstreamNotes.md) for the graphics patch's proposed
submission boundaries and upstream coordination.
