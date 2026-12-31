# In-game settings

Press **Escape** while the game is running to open this menu, and Escape again
to close it. On a controller, hold **RB** and press **Start**. It works in the
game's menus and in a mission.

![The settings menu over a mission](./ui/escape-menu.png)

- Every change is saved at once and applies immediately. Only the language waits
  for the next start of the game.
- The game keeps running behind the menu. It ignores your controls while you use
  the menu, but enemies do not wait, so take cover first.
- These are the settings of the recompilation. The game's own options are still
  under **Options** in its main menu.

## With a controller

![The menu used with a controller](./ui/controller.png)

| Button | What it does |
| --- | --- |
| Hold RB, then press Start | Opens the menu |
| D-pad or left stick | Moves the white frame to another setting |
| A | Turns a setting on or off, opens a list, or takes hold of a slider |
| Left, right | Moves a slider that you have taken hold of |
| B | Closes a list, lets go of a slider, or closes the menu |
| LB, RB | Changes the tab |
| Right stick | Scrolls |
| Start | Closes the menu |

- The text below the settings explains the one in the white frame.
- The keys for mouse and keyboard can only be changed with a keyboard.
- To open the menu with other buttons, close the game and choose them in
  RecompLauncher, or add a line such as `menu_chord = "lb+start"` to
  [`bfbc2_recomp.toml`](#where-the-settings-are-saved). Buttons are `a`, `b`, `x`,
  `y`, `lb`, `rb`, `l3`, `r3`, `back`, `start`, `dpad_up`, `dpad_down`,
  `dpad_left`, and `dpad_right`. Avoid `back+start`: Steam uses it itself on some
  controllers.

## Video

![The Video tab](./ui/video.png)

| Setting | Default | What it does |
| --- | --- | --- |
| Prevent screen tearing | Off | Shows each frame only when your screen is ready for it, so that the picture does not tear. This adds a slight delay, and variable refresh rate (FreeSync, G-Sync) may not work with it. |
| Show FPS counter | Off | Shows the [frame rate](#fps-counter) in the top right corner. **F2** switches it too. |
| Texture filtering | Game default | Keeps ground and walls sharp when you see them at a shallow angle. 16x is the sharpest and costs a little graphics power. "Off" turns it off even where the game uses it. |
| Upscaling | Off | Fits the picture to your screen with AMD FSR instead of stretching it. See [Upscaling](#upscaling). |
| Upscaling sharpness | 20% | How much FSR sharpens the picture. You only see it while upscaling is on. |
| Field of view | 73 degrees | How much you see from side to side on a 16:9 screen, up to 110 degrees. Scopes keep their zoom and your weapon keeps its size. Cutscenes get wider too. |
| Shadow distance | 100 m | How far away you still see shadows, from 50 to 200 m. More distance needs more graphics power. |
| Host frame limiter | Off | Limits how many frames per second are shown. Works with Direct3D 12 only. |
| Frame limit | 120 FPS | The limit, from 60 to 240 FPS. You can only change it while the limiter is on. |

### Frame rate

**The game runs at 30 FPS.** It sets this pace itself in the main menu, on loading
screens and in missions, and no setting here makes it faster.

**The title screen has no such limit.** It draws as many frames as the PC can,
several hundred per second on the development PC. That does no harm but uses power,
which matters on battery. With Direct3D 12, **Prevent screen tearing** limits it to
the refresh rate of your screen.

Up to v0.3.0 there was a setting called Vertical sync. It did not prevent tearing and
only changed the title screen, so it is gone. A `vsync = true` in
[`bfbc2_recomp.toml`](#where-the-settings-are-saved) still limits the title screen to
30 FPS.

### Upscaling

The game renders at 1280x720 unless you raise the render scale in the launcher.
Upscaling makes the most of that on a larger screen and costs less graphics power
than a higher render scale.

| Choice | What it does |
| --- | --- |
| Off | Stretches the picture to the window. |
| FSR 1 | Sharpens the edges of the finished picture. Jagged edges stay. Works on every graphics card. |
| FSR 3.1 | Also smooths jagged and flickering edges, and draws the HUD at full sharpness. Works on every graphics card that runs the game with Direct3D 12. With Vulkan, some may need a newer driver. |
| FSR 4 or 3.1 (automatic) | Uses FSR 4 if your graphics card supports it, and FSR 3.1 if not. FSR 4 needs a Radeon RX 6000 or newer, or a recent Ryzen AI or Ryzen Z2 processor. |

- **Try "FSR 4 or 3.1 (automatic)" first.**
- The line **Now:** below shows what is used. If it says FSR 1 although you chose
  another one, it also says why.
- Menus, films and loading screens always use FSR 1.
- You can combine it with a higher render scale. Without a larger screen, FSR 3.1
  and 4 then only smooth the edges.
- FSR 4 has not been tested yet, because it needs a graphics card that the
  developers do not have. Reports are welcome.

### Handheld PCs

For a ROG Ally or another handheld, open `bfbc2_launcher.exe` once and press **Use
handheld preset** on its Graphics tab. It chooses:

- **1x render scale.** The usual 2x renders 2560x1440, more than the screen of a
  handheld can show.
- **FSR 4 or 3.1 (automatic)**, which fits the picture to the screen.
- **Fullscreen.**
- **Prevent screen tearing**, which also saves power on the
  [title screen](#frame-rate).

RecompLauncher has no such button. There, set Render scale to 1x, Upscaling to
automatic, Window to Fullscreen, and Prevent screen tearing to On.

If the game then runs below 30 FPS, change Upscaling to FSR 1 in this menu. It
needs less graphics power.

The preset has not been tested on a handheld yet, so reports are welcome.

After that you no longer need the launcher:
[start the game directly](./Implementation/LauncherAndRuntimeSettings.md#start-without-the-launcher)
from Steam or Armoury Crate.

### FPS counter

![The FPS counter](./ui/fps-counter.png)

- **FPS:** frames per second. 30 is full speed.
- **ms:** the time for one frame. 33.3 ms is 30 FPS.
- **wait:** the part of that time spent waiting for the graphics card. If the
  frame rate is below 30 and this number is close to the one above it, the
  graphics card is the limit. A lower render scale in the launcher helps then.

## Controls

![The Controls tab](./ui/controls.png)

| Setting | Default | What it does |
| --- | --- | --- |
| Enable mouse and keyboard | On | Lets you play with mouse and keyboard. The game sees them as an Xbox controller. Turning this off also turns off mouse capture, which you have to turn on again yourself. |
| Capture mouse while playing | On | Hides the pointer and keeps it in the game, so that you can turn without limit. The pointer is free while this menu is open or another window is active. |
| Mouse sensitivity | 1.00 | How fast you turn with the mouse, from 0.10 to 5.00. |
| Controller vibration | On | Lets a controller vibrate. |

The launcher and RecompLauncher turn the first two on. If you start
`bfbc2_recomp.exe` directly without a saved configuration, both are off.

### Mouse and keyboard bindings

Click **Mouse and keyboard bindings** to see and change the keys.

![The key bindings](./ui/key-bindings.png)

| Name in the menu | Default key | Typical action |
| --- | --- | --- |
| Move forward, backward, left, right | `W`, `S`, `A`, `D` | Move |
| Sprint / left-stick click | `Shift` | Sprint |
| Fire / right trigger | `LMB` | Fire |
| Aim / left trigger | `RMB` | Aim |
| A button | `Space` | Jump, select in menus |
| B button | `C` | Crouch, back in menus |
| X button | `E` | Interact, reload |
| Y button | `F` | Switch weapon |
| Left shoulder, right shoulder | `Q`, `R` | Actions of your class |
| Melee / right-stick click | `MMB` | Melee |
| D-pad up, down, left, right | `Up`, `Down`, `Left`, `Right` | D-pad actions |
| Back / scoreboard | `Tab` | Scoreboard |

To change a key, click its field, type the name of the new key, and press Enter
or click somewhere else.

- **Write the names exactly as here, with the same capitals.** The menu accepts a
  misspelled name, but then the action has no key.
- Letters and digits are their own names. Others are `Space`, `Shift`, `Control`,
  `Alt`, `Tab`, `Return`, `Backspace`, `CapsLock`, `Up`, `Down`, `Left`, `Right`,
  `F1` to `F24`, and `Numpad0` to `Numpad9`.
- The mouse buttons are `LMB` (left), `RMB` (right), `MMB` (middle), `Mouse4`, and
  `Mouse5`.
- For more than one key, put commas between them: `E,C`. Combinations such as
  `Control+C` do not work.
- The Start button, which pauses the game, is on the Enter key. It is not in this
  list; its line in `bfbc2_recomp.toml` is `keybind_start = "Return"`.

## Audio

![The Audio tab](./ui/audio.png)

| Setting | Default | What it does |
| --- | --- | --- |
| Mute audio | Off | Turns off all sound of the game. |

## Language

![The Language tab with the list open](./ui/language.png)

The language of the game's texts and speech: English, French, German, Italian,
Japanese, Polish, Russian, or Spanish. Japanese has English speech.

**Restart the game after a change**, because it loads its texts and speech only
when it starts. The list has only the languages that your copy of the game
contains. This menu itself is always in English.

## About

![The About tab](./ui/about.png)

How to open and close the menu, and a **Close settings** button that does the same
as Escape.

## Settings that need the launcher

The graphics API, resolution, render scale, antialiasing, fullscreen, monitor,
texture overrides, controller backend, and audio buffer can only change before
the game starts. Set them in `bfbc2_launcher.exe`. See
[Launcher and in-game settings](./Implementation/LauncherAndRuntimeSettings.md).

## Where the settings are saved

In `bfbc2_recomp.toml`, in the same folder as `bfbc2_recomp.exe`. The launcher
uses the same file. If a change cannot be saved, the menu undoes it and says so.
After a change, the menu shows the name of the setting in this file:

| Setting | Name in the file | Values |
| --- | --- | --- |
| Prevent screen tearing | `prevent_tearing` | `true`, `false` |
| Show FPS counter | `show_fps_counter` | `true`, `false` |
| Texture filtering | `anisotropic_override` | `-1` game default, `0` off, `1` to `5` for 1x, 2x, 4x, 8x, 16x |
| Upscaling | `bfbc2_upscaler` | `"off"`, `"fsr1"`, `"fsr3"`, `"fsr"` (automatic) |
| Upscaling sharpness | `bfbc2_upscaler_sharpness` | `0` to `100` |
| Field of view | `bfbc2_field_of_view` | `60` to `110` |
| Shadow distance | `bfbc2_shadow_distance` | `50` to `200` |
| Host frame limiter | `d3d12_present_frame_limiter` | `true`, `false` |
| Frame limit | `d3d12_present_frame_limiter_fps` | `1.0` to `1000.0` |
| Enable mouse and keyboard | `mnk_mode` | `true`, `false` |
| Capture mouse while playing | `mnk_capture_mouse` | `true`, `false` |
| Mouse sensitivity | `mnk_sensitivity` | `0.01` to `10.0` |
| Controller vibration | `hid_rumble_enabled` | `true`, `false` |
| Key bindings | `keybind_...`, such as `keybind_a` | Key names, such as `"Space"` |
| Mute audio | `audio_mute` | `true`, `false` |
| Language | `user_language` | [Numbers](./Implementation/LauncherAndRuntimeSettings.md#language) |

Edit the file only while the game is closed. To return to a default, choose it in
the menu or delete the line from the file.
