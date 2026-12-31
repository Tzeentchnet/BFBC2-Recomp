# Upscaling with AMD FSR

Last verified: 2026-12-30

The setting `bfbc2_upscaler` fits the picture to the window with AMD FSR. Players
choose it in the launcher, the Escape menu or RecompLauncher; it can change while
the game runs.

| Value | Name in the menus | What is upscaled |
| --- | --- | --- |
| `off` | Off (default) | Nothing; the presenter stretches the picture |
| `fsr1` | FSR 1 | The finished image, with the HUD |
| `fsr3` | FSR 3.1 | The 3D scene; the HUD is drawn at the final size |
| `fsr` | FSR 4 or 3.1 (automatic) | The same, with the newest FSR that the graphics card supports |

All of them work with Direct3D 12 and Vulkan. `bfbc2_upscaler_sharpness` is 0 to 100
percent (default 20) for all of them.

FSR 1 is also used where the others cannot be: for menus, films and loading
screens, which have no 3D scene; without AMD's DLLs, which exist only for Windows;
and if the graphics card or its driver refuses. The log and the Escape menu say what is used and why,
for example `Upscaler: FSR 3.1.6, 1280x720 to 1673x941`.

## Resolutions

The game renders at the internal render scale: 1280x720, 2560x1440 or 3840x2160.
FSR 3.1 and 4 upscale from there to the largest 16:9 size in the window, at most
3 times. If the window is not larger than the scene, the size stays, and FSR only
replaces the anti-aliasing. A window that is being resized keeps the old size
until it has not changed for 0.4 seconds.

The size of the window is in real pixels. With display scaling in Windows, for
example 150% on a 2560x1440 screen, the game used to get only 1707x960 pixels,
which Windows then enlarged. [bfbc2_dpi.manifest](../../src/bfbc2_dpi.manifest)
gives it all of them.

## FSR versions and graphics cards

`fsr` leaves the choice to AMD's DLL. According to AMD's FSR SDK 2.4.0, that is:

| Graphics card | Version |
| --- | --- |
| Radeon RX 9000 | FSR 4.1.2 |
| Radeon RX 6000 and 7000, Ryzen AI Max | FSR 4.1.2 with an INT8 model |
| Ryzen AI 9 300 and 400, Ryzen Z2 A and (AI) Z2 Extreme | FSR 4.1.2 with the lightweight INT8 model |
| All others | FSR 3.1.6 |

AMD names no other list for Vulkan, only
["feature parity"](https://gpuopen.com/manuals/fidelityfx_sdk2/whats-new/) with
Direct3D 12. On Vulkan the driver also needs version 1.3, 16-bit integers in shaders
and `VK_KHR_compute_shader_derivatives` with linear groups. Otherwise FSR 1 is used.

**FSR 4 has not been tested**, neither the normal nor the lightweight model. The
development PC has an RTX 5070 and the integrated Radeon graphics of a Ryzen 7
9800X3D. FSR 3.1.6 works on both with Direct3D 12 and Vulkan, and for both the DLLs
offer only 3.1.6 and 2.3.4. The code is the same for all versions, and the DLL gets
the same input.

## How it works

FSR 1 is the effect in ReXGlue's presenter. It needs nothing of AMD's SDK, and
`REXGLUE_ENABLE_SPATIAL_FSR` compiles it. The SDK's own `fsr2` and `fsr3` presenter
modes are not used: they get no real depth and motion.

FSR 3.1 and 4 need the 3D scene before the HUD is drawn, so they work inside the
frame:

1. [`SceneFrameTracker`](../../src/bfbc2_scene_frame.h) recognizes the parts of the
   frame from the render target registers. No shader hashes are involved.
2. The command processor moves the scene's draws by less than a pixel, differently
   in each frame.
3. The first draw that reads the finished scene, which applies bloom and tone
   mapping, starts the upscaling. The color, the depth and the motion go to AMD's
   DLL.
4. That draw and all later ones, such as the HUD, are repeated in a target of the
   final size, which is presented. The game's own draws still run. A frame that
   cannot be upscaled is shown from them.

The motion has two sources:

- **Objects:** the vertex positions of each scene draw are kept.
  [`SceneDrawMatcher`](../../patches/rexglue-scene-upscaler.patch) finds the same
  draw in the previous frame, and the difference is drawn as motion. Direct3D 12 keeps
  the positions with stream output. On Vulkan each scene draw is repeated with
  transform feedback and all its triangles culled. A driver without transform feedback
  leaves only the motion of the camera.
- **Everything else:** computed from the depth and the change of the camera, whose
  position and axes are read from the vertex shader constants.

Smoke, snow and other see-through effects are in neither. The game draws them
after the fog and before the first-person weapon, so the scene color is copied at
both points. Where the two differ, FSR relies less on earlier frames. Without this
mask, smoke showed dark outlines of what was behind it.

| File | Contents |
| --- | --- |
| [bfbc2_upscaler.cpp](../../src/bfbc2_upscaler.cpp) | Settings, FSR 1, status |
| [bfbc2_upscaler_fsr.cpp](../../src/bfbc2_upscaler_fsr.cpp) | AMD's API, for both renderers |
| [bfbc2_upscaler_d3d12.cpp](../../src/bfbc2_upscaler_d3d12.cpp) | Motion and effects mask with Direct3D 12 |
| [bfbc2_upscaler_vulkan.cpp](../../src/bfbc2_upscaler_vulkan.cpp) | Motion and effects mask with Vulkan |
| [bfbc2_scene_frame.cpp](../../src/bfbc2_scene_frame.cpp) | Parts of the frame, camera, sizes |
| [rexglue-scene-upscaler.patch](../../patches/rexglue-scene-upscaler.patch) | Jitter, output target and object motion in the SDK, with Direct3D 12 |
| [rexglue-scene-upscaler-vulkan.patch](../../patches/rexglue-scene-upscaler-vulkan.patch) | The same with Vulkan |
| [rexglue-presenter-fsr1.patch](../../patches/rexglue-presenter-fsr1.patch) | FSR 1 in the presenter without AMD's SDK |

## Cost

At the start of SP_02 on an RTX 5070 in a 1920x1080 window, measured on 2026-12-30
with `nvidia-smi` over 12 seconds. The game stays at 30 FPS in all cases, so a frame
has 33.3 ms. The same setup can differ by about 2 points from run to run.

| Render scale | Upscaling | Load, Direct3D 12 | Load, Vulkan | Graphics memory in use on the PC |
| --- | --- | --- | --- | --- |
| 1x | Off | 12% | 13% | 2.3 to 2.4 GB |
| 1x | FSR 1 | 14% | 14% | 2.4 to 2.6 GB |
| 1x | FSR 3.1, to 1920x1080 | 15% | 18% | 2.6 GB |
| 3x | Off | 60% | 61% | 6.3 to 6.5 GB |
| 3x | FSR 3.1, at 3840x2160 | 75% | 77% | 7.3 GB |

So FSR 3.1 takes 1 to 1.5 ms per frame at 1x and about 5 ms at 3x. A higher render
scale costs much more than FSR.

## Build

CMake downloads AMD's headers and four signed DLLs of a pinned FSR SDK revision
(2.4.0): two for Direct3D 12 (58 MB) and two for Vulkan (36 MB). It checks their
SHA-256 and copies the DLLs beside the executable. No compiling of AMD's code is
needed. `BFBC2_ENABLE_FSR=OFF` builds without them, and so does a failed download,
with a warning. FSR 1 works in every build. [`Package-Release.ps1`](./SdkSetup.md)
stops if the DLLs are missing. Their license allows redistribution with the text in
[THIRD_PARTY_NOTICES.txt](../../THIRD_PARTY_NOTICES.txt).

## Limits

- The first moment of a gust of smoke or snow still shows faint outlines, because
  the mask grows with the density of the smoke.
- Finely woven cloth, such as the helmets in the opening of SP_02, can show a faint
  wavy pattern with FSR 3.1. It uses the sharper textures that AMD recommends.
- Thin blades of grass look a little dotted while they move in the wind.
- FSR 3.1 and 4 need host render targets, the default of both renderers.
- Post-process anti-aliasing (FXAA) has no effect on an image that FSR 3.1 or 4 has
  upscaled.
- FSR 1 also sharpens the HUD, because it gets the finished image.

## Checking a change

`bfbc2_scene_frame_test` and `bfbc2_scene_draw_matcher_test` cover the frame
structure, the sizes and the matching. For the picture, start a mission with
`--bfbc2_upscaler=fsr3 --bfbc2_upscaler_debug_view=true`: AMD's debug view shows
the motion, the depth and the masks, and the log has AMD's warnings about the
input. `cameraNear value is very low` is expected, since the game's near plane is
at 0.1 m. Both renderers must show the same.

With the Vulkan SDK installed, also check the calls to Vulkan with
`--vulkan_validation_enabled=true --vulkan_log_debug_messages=true`. Two messages
are expected:

- Warnings about the formats of storage images. They come from AMD's DLL.
- `VUID-vkDestroySwapchainKHR-swapchain-01282` when the window is resized. The
  presenter causes it, also with upscaling off.
