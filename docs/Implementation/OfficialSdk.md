# Build on the official SDK

The [`official`](../../official) folder holds BFBC2 Recomp on the official
ReXGlue SDK v0.16.1. It is on its way to replace the build on the Skate fork;
see [Leaving the Skate fork](../UpstreamNotes.md#leaving-the-skate-fork) for
the reasons and the comparison of the two.

Players use the build on the fork until this one does everything that one does.
Both can be built and used side by side. They share the code that needs no SDK,
the function maps in `config`, and the extracted game, but no build output.

## Set up and build

The prerequisites and the extracted disc are the same as in
[Setup](./SdkSetup.md). The SDK comes prebuilt, so there is nothing to patch.
Run this from a Visual Studio x64 developer prompt:

```powershell
.\scripts\Initialize-OfficialSdk.ps1
cd official
cmake --preset win-amd64-release
cmake --build --preset win-amd64-release
```

The first build translates the game's executables, configures itself again and
compiles the result. The script checks the download against a known checksum and
puts it in `third_party/rexglue-official`. `-Archive` takes a copy of the release
that you already have.

The result is `out\build\official-win-amd64-release\bfbc2_recomp.exe`:

```powershell
.\out\build\official-win-amd64-release\bfbc2_recomp.exe --game_data_root="$PWD\game"
```

## What it does

| | |
| --- | --- |
| Start | Menu by default. `--bfbc2.level=SP_02` starts a level, `--bfbc2.skip_intro=true` skips its opening scene in SP_02 and SP_04, `--bfbc2.skip_splash=true` skips the videos before the menu |
| Level packages | Combined by the game itself. When Splash is skipped, all levels are merged in memory. Nothing is written to the game folder or to a cache |
| Settings | `bfbc2_recomp.toml` beside the program. The option names of the build on the fork still work, in that file and on the command line |
| Saves | In `Documents\bfbc2_recomp`, as before |
| Shader cache | In `Documents\bfbc2_recomp\cache\official`, apart from the other build |

F4 opens the settings of the SDK and F3 its debug overlay.

### Saves

The official SDK has one fixed profile, with another ID than the profile of the
fork. The first start therefore copies the game's saved data from the old profile
folder to the new one. It never changes the old one, and never copies over data
that is already there. After that copy the two builds have separate saves.

### Files that are not on the disc

After Splash the game finds its packages itself. Without Splash it asks for 330
packages by names from `package.mft`, and most are not files on the disc under that
name:

- 231 are other names for one file. Each is a link in the SDK's file system.
- 99 have to be [merged](../FileFormats.md#package-manifest-and-loose-files)
  from two or more files.

The merged packages and the `XenonGameSettings.cfg` with the chosen start are an
overlay on the game folder, which reads from the game's own files. The SDK opens
a link only when the folder of its name exists, although `Stat` finds it anyway,
so the overlay has those folders too. Every name is opened once before the game
starts, and a name that does not work stops the start with a message.

## Code

| File | Content |
| --- | --- |
| `official/src/main.cpp` | The application: start-up order, save import, splash skip |
| `official/src/settings.*` | Settings, older option names and defaults |
| `official/src/game_files.*` | Package names, merged packages, `XenonGameSettings.cfg` |
| `official/src/game_hooks.cpp` | Hooks in `Game.xex` for the level start and the scene skip |
| `src/bfbc2_package_plan.*`, `bfbc2_merged_package.*`, `bfbc2_fbrb.*`, `bfbc2_gzip.*`, `bfbc2_game_settings.*`, `bfbc2_save_import.*`, `bfbc2_intro_skip.h` | Shared by both builds, without any SDK |

## Status

Checked 2026-12-29 on Windows with an RTX 5070, and on the AMD graphics of the
same computer where noted:

| Check | Result |
| --- | --- |
| Normal start to the title screen, D3D12 and Vulkan | Works |
| Menu, New Campaign, Resume Campaign | Works, from a start with `--bfbc2.skip_splash=true` |
| Menu after Splash | **Does not work.** On 2026-12-30 the picture stayed black once `Game.xex` was loaded, with `primary ring buffer failed to execute a packet` in the log (D3D12) |
| Level start SP_01 to SP_04 | Load and show their opening. SP_02 also with the scene skipped, on D3D12, Vulkan and Vulkan on AMD |
| Save of the fork build | Copied; Resume Campaign loads it |
| New save | Written, and loaded at the next start |
| The launcher's command line and `bfbc2_recomp.toml` | Understood |

Not checked yet: Linux, sound (all runs were muted), playing through a level,
checkpoints, and a mouse and keyboard in play.

Still only in the build on the fork:

- Correct shadows. The official SDK reads
  [only the first layer of the shadow map](../UpstreamNotes.md#shadow-map-layers-in-tfetch2d).
- Correct grass. It needs
  [a change in the SDK](../UpstreamNotes.md#images-that-are-drawn-once-and-read-by-the-cpu).
- [Upscaling with AMD FSR](./Upscaling.md). It needs three SDK patches, which cannot be
  applied to a prebuilt SDK.
- Correct reflections on NVIDIA graphics cards
  [without bindless resources](./KnownIssues.md#pink-textures-without-bindless-resources-fixed).
  The source of v0.16.1 has no such fix; this was not tested. By its source, the
  official SDK is free of two other faults that the fork had:
  [missing models on Vulkan](./KnownIssues.md#missing-models-on-vulkan-fixed) and
  [patches in snow and smoke](./KnownIssues.md#blue-and-black-patches-in-snow-and-smoke-fixed).
- The launcher does not build here yet, and there is no release package.
- The in-game settings menu on Escape, the session report in the log, and the
  shader preparation at the first start.
- Texture overrides, the FPS counter and `audio_device_sample_frames`. Their
  options are ignored with a line in the log.
- The test automation, the native renderer and ReGPU. What the two renderers need is
  in the [TODO list](../../TODO.md#move-to-the-official-sdk).

### First start on Vulkan

While pipelines compile, the SDK's Vulkan renderer keeps showing the last
complete picture, so a level that loads with an empty shader cache looks frozen
for 10 to 20 seconds, or longer on a busy computer. It continues by itself. D3D12 does not do this.

In some of these first starts, draws that were left out during that time ended up
in pictures the game renders only once: the clouds stayed purple and the weapon
dark or purple for as long as the level ran. It did not happen once the graphics
driver had the pipelines in its own cache. The SDK's unreleased `development`
branch (`e6b7e0ee`) does it as well, and its first start is not faster.

The settings that change this are worse. With
`--gpu.vulkan.async_skip_incomplete_frames=false` the wrong colours are visible
all the time, and with `--gpu.xenos.async_shader_compilation=false` SP_02 was
still loading after 52 seconds, against 30 with the defaults. A list of pipelines
that is prepared before the game starts, as the build on the fork has for D3D12,
would avoid both.

## Test input

`--bfbc2.test_input=24:start,33:a` presses buttons for the first player, each at
a number of seconds after `Game.xex` starts. It knows `up`, `down`, `left`,
`right`, `start`, `back`, `a`, `b`, `x`, `y`, `stick_up` and `stick_down`.

Use a copy of a save for tests, and always give a folder:
`--user_data_root=<test folder>`. Otherwise the game uses your own save.
