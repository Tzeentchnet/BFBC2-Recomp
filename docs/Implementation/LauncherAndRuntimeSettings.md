# Launcher and in-game settings

BFBC2 Recomp separates settings that are consumed during startup from settings
that have been verified safe to change while the game is running.

## Launcher

Start the native Windows launcher from the same directory as the game
executable:

```powershell
.\out\build\win-amd64-debug\bfbc2_launcher.exe
```

The launcher is divided into four tabs:

- **General:** the extracted game folder, which must contain `Default.xex`, and
  the [language](#language) of the game.
- **Graphics:** Automatic, Direct3D 12, or Vulkan backend selection; base
  resolution; internal render scale; [upscaling](./Upscaling.md); anisotropic
  filtering override;
  post-process AA; [field of view and shadow distance](./GraphicsSettings.md#xbox-game-settings-lod-and-shadows);
  fullscreen and monitor selection; prevention of screen tearing;
  native guest 2x MSAA handling; local texture overrides; and the FPS counter.
  **Use handheld preset** chooses 1x render scale, automatic upscaling,
  fullscreen, and no screen tearing; see [Handheld PCs](../SETTINGS.md#handheld-pcs).
- **Input & Audio:** XInput or SDL controller input, mouse-and-keyboard mode,
  relative mouse capture, and audio device buffer size.
- **Developer:** one-shot launch behavior described below.

The launcher saves the values from General, Graphics, and Input & Audio to
`bfbc2_recomp.toml` beside
`bfbc2_recomp.exe`, then starts that executable. It preserves unrelated TOML
keys so advanced settings can coexist with the curated launcher options. The
file is replaced atomically to avoid leaving a partially written
configuration.

Resolve readback is intentionally not exposed. The launcher always passes
`--readback_resolve=fast`; disabling resolve readback makes SP_01's 3D scene
nearly black while text and HUD overlays remain visible.

For a normal launch, the launcher passes
`--normal_frontend_settings=true`, `--readback_resolve=fast`, and a
one-second-flush `bfbc2_recomp.log` beside the executable. The persistent log
preserves the final runtime diagnostics if startup fails. The game reads a
private, in-memory copy of `XenonGameSettings.cfg` with
`Client.LoadMenu` enabled and the `Client.Level` and `Server.Level` test
overrides removed. For a [language](#language) other than English, it also
allows that language. All other settings are preserved, and the original file is
not modified. Fast resolve readback is required for SP_01's scene composition;
without it, the 3D scene is nearly black while text and HUD overlays remain
visible. A missing settings file is treated as an empty file; unreadable or
malformed files cause startup to fail with a diagnostic.

### Start without the launcher

`bfbc2_recomp.exe` needs no options. Without any, it starts the game as **Launch
Game** does, with the settings in `bfbc2_recomp.toml`. To play from Steam,
Armoury Crate, or a desktop shortcut:

1. Open `bfbc2_launcher.exe` once, choose the game folder and the settings, and
   press **Save Settings**.
2. Add `bfbc2_recomp.exe` to the other program, for example in Steam with
   **Games > Add a Non-Steam Game to My Library > Browse**.

Two things are different from a start with the launcher:

- The log is in the `logs` folder beside the executable.
- A game installed with RecompLauncher uses the saves in `Documents\bfbc2_recomp`
  instead of RecompLauncher's own, unless you add
  `--user_data_root="<its data folder>"`.

For this, `main.cpp` changes two defaults of ReXGlue: `readback_resolve` is `fast`
instead of `none`, and `log_flush_interval` is `1` instead of `0`. The
configuration file and the command line still override both.

### One-shot Developer launches

Developer choices are read only when **Launch Game** is selected. **Save
Settings** ignores them, and they are never written to
`bfbc2_recomp.toml`.

The launch modes are:

- **Normal frontend:** the complete `Default.xex -> Splash.xex -> Game.xex`
  startup path.
- **Skip Splash:** loads `Game.xex` directly, then presents the normal
  frontend.
- **Direct campaign map:** loads any of the 13 single-player levels directly
  through the stock single-player startup path. Only `SP_01` through `SP_04` are
  confirmed to reach gameplay.

Direct-map launches use a private, read-only, in-memory copy of
`XenonGameSettings.cfg`. The copy disables menu loading and selects the
requested client and server level. Comments, unrelated settings, line endings,
and any UTF-8 byte-order mark are preserved; the source file is never changed.
Automatic mission-intro skip is currently supported only for `SP_02` and
`SP_04`, so the control is disabled for `SP_01` and `SP_03`.

**Force windowed** overrides fullscreen for that launch only. Native renderer
`diagnostic`, `overlay`, and `static` modes are also one-shot and are primarily
meaningful on Direct3D 12; Vulkan yields those modes to emulation.

Renderer, resolution, fullscreen, monitor, controller-backend, and
audio-buffer changes require a new launch. Prevention of screen tearing and the
mouse-and-keyboard options also appear in the launcher so their initial values
can be selected before the game starts, even though they are safe to change
later.

Command-line arguments override saved configuration values. The deterministic
test scripts continue to pass explicit arguments and use isolated game-setting
snapshots where required. `--gameplay_test_settings_root` and
`--direct_campaign_settings_level` are mutually exclusive; combining them fails
explicitly instead of silently choosing one settings source. Without either, the
game uses the menu-enabled copy. `--no-normal_frontend_settings` makes it use the
original file.

## Language

The disc has eight languages: English, French, German, Italian, Japanese,
Polish, Russian, and Spanish. Each has its own texts, and each but Japanese its
own speech; Japanese uses the English speech. The launcher, the in-game menu,
and RecompLauncher write the choice to `user_language`, with the console's
numbers:

| Language | `user_language` | Texts | Speech |
| --- | --- | --- | --- |
| English | 1 | `fonts_us` | `streaming_vo_en` |
| French | 4 | `fonts_fr` | `streaming_vo_fr` |
| German | 3 | `fonts_de` | `streaming_vo_de` |
| Italian | 6 | `fonts_it` | `streaming_vo_it` |
| Japanese | 2 | `fonts_jp` | `streaming_vo_en` |
| Polish | 11 | `fonts_pl` | `streaming_vo_pl` |
| Russian | 12 | `fonts_ru` | `streaming_vo_ru` |
| Spanish | 5 | `fonts_es` | `streaming_vo_es` |

The console's language alone is not enough. The game compares it with its own
setting `Game.EnabledLanguages`, which is `English, French` on the disc that was
checked, and uses English for any other language without a message. The runtime
therefore adds a line such as `Game.EnabledLanguages English, German` to the
in-memory copy of `XenonGameSettings.cfg`. This also happens without the
launcher, but not with `--gameplay_test_settings_root`, whose settings file is
used exactly as it is.

- `Game.xex` asks for the console's language once (`sub_8331BB10`) and reads the
  texts while its menu system starts (`sub_82F07C58`). A new choice therefore
  needs a restart; the menu saves it for the next start and says so.
- If the packages of a language are missing, the launcher marks it as "not in
  this game folder", the in-game menu leaves it out, and the game starts in
  English with a warning in the log. A `user_language` that the game does not
  know, such as Korean, also gives English.
- The launcher and the in-game menu themselves are in English only.

Checked on 2026-12-29 with Direct3D 12: the texts and the open speech package of
all eight languages in SP_02, the title screen in German, Japanese, and Russian,
and the main menu in German and Polish. The spoken lines themselves were not
listened to.

## In-game menu

Press **Escape**, or RB and Start on a controller, to open the in-game settings
menu.
[In-game settings](../SETTINGS.md) explains each setting to players. The menu contains
only curated settings whose ReXGlue cvars are marked for hot reload:

- **Video:** prevention of screen tearing, FPS counter, texture filtering, field of
  view, shadow distance, and the Direct3D 12 host frame limiter.
- **Controls:** mouse-and-keyboard mode, mouse capture and sensitivity,
  controller vibration, and the standard keyboard/mouse bindings.
- **Audio:** mute.
- **Language:** the [language](#language) of the game, from its next start.

Changes are saved automatically to `bfbc2_recomp.toml` and, except for the
language, apply immediately. If persistence fails, the runtime value is reverted and
the menu reports the error.

Opening the menu releases relative mouse capture. The game gets no input while the
menu is open. The menu does not pause the game simulation.

### Controller

- ReXGlue looks for the buttons in `menu_chord` when the game reads the
  controller. The game does not see the button that completes them, but it does
  see the ones before it. RB alone did nothing in SP_02.
- The menu reads the controller itself (`InputSystem::GetUiGamepadState`) and
  passes it to ImGui as navigation keys. ReXGlue has no such code.
- `menu_blocks_game_input_` stops the game's input. It stays on after the menu
  closes until every button is released; otherwise B would also act in the game.
- Buttons that are already down when the menu opens do nothing until they are
  released (`FreshButtons` in `bfbc2_gamepad_menu.h`).

Checked on 2026-12-30 with a scripted controller: XInput with Direct3D 12 and
Vulkan, SDL with Direct3D 12, in SP_01, SP_02, and the main menu.

## Session report in the log

The runtime log carries `[Report]` lines, so that a player's log file is
enough to look into a stutter or performance report:

- **At startup:** the BFBC2 Recomp build (`git describe`), Windows build,
  processor, RAM, primary display mode, mains or battery power, each GPU with
  its driver version, and the effective graphics, pacing, and input settings.
  Paths and other personal values are not part of these lines.
- **Every minute, and for the whole session at exit:** frame count, average
  FPS, median/p95/p99/maximum frame time, frames over 50 and 100 ms, the
  number of graphics pipelines that were not cached yet, and how long the
  command processor was blocked on them.
- **For each frame over 100 ms:** its length and the part spent blocked on new
  pipelines, for at most ten frames a minute. Loading screens also appear
  here.
- **When the in-game menu changes a setting:** the old and new values.

A long frame that was mostly blocked on new pipelines is shader compilation
and should not repeat on the next run at the same render scale. Long frames
without pipeline time have another cause, and a high median points to the GPU
or CPU load instead. `No stored graphics pipelines for scale...` in a Direct3D
12 log means that render scale has never been played with this cache.

`--no-bfbc2_session_report` turns the startup and frame-time lines off. ReGPU
replaces the command processor that supplies frame times, so its logs have
only the startup lines.

## Shader preparation at the first start

On Direct3D 12 the game builds its shaders before it starts, behind a
"Preparing shaders" screen, instead of during play. A release has
`bfbc2_pipeline_list.bin` beside the executable for this. It names each
graphics pipeline by shader hash and render state and has no shader code.

1. **Read:** the shaders that the list names are taken from the player's own
   game files (`dist/xenon/async/startup-00.fbrb` and each level's
   `level-00.fbrb`) and added, with the listed pipelines, to ReXGlue's shader
   storage for the current render scale. The storage keeps what the player
   already had. A `.prepared` file beside it stops this from running again
   until the list changes or the cache is cleared.
2. **Build:** ReXGlue loads the storage and creates every pipeline.

Later starts find everything in the graphics driver's cache and are over
before the screen appears. A new render scale, a new driver, or a cleared
cache takes the time again. Escape, B on a controller, or the Skip button starts
the game at once;
the pipelines that are left are built during play, or at the next start.

Measured on 2026-12-26 with a Ryzen 7 9800X3D and an RTX 5070, SP_02 at 2x,
Release, each with an empty cache and a program name new to the driver:

| | Without the list | With the list |
| --- | --- | --- |
| Before the game starts | 0 s | 24 s |
| Frames over 100 ms | 50 of 1,436 | 1 of 1,867 |
| Longest frame | 2,331 ms | 350 ms |
| Blocked on new pipelines | 14.6 s | 0.05 s |

Limits:

- The list holds what the maintainer's own sessions have used. Levels nobody
  recorded still build pipelines during play.
- It is for Direct3D 12 with render target views. Vulkan, ReGPU, and the
  rasterizer-ordered view path (the default on Intel graphics) do not use it.
- A build without the file starts as before, apart from the screen while the
  existing storage loads. `--no-bfbc2_precompile_shaders` turns all of it off.

The log reports the result in a `[Report] Shader preparation:` line. The code
is in `bfbc2_shader_precompile.cpp`; the
[vertex fetch binding](../FileFormats.md#vertex-fetch-binding) is the part that
is specific to the game's Direct3D runtime.

## Safety boundary

ReXGlue assigns each cvar one of three lifecycle states:

- **Hot reload:** may be changed by the in-game menu. `user_language` is one of
  these: changing it is safe because the running game does not read it again.
- **Requires restart:** may be saved by the launcher but is not changed in a
  running process.
- **Initialization only:** fixed before the affected subsystem is created.

The menu enforces this metadata independently of which controls it displays.
Unknown settings, commands, restart-required values, and initialization-only
values are rejected by the live-settings path. This prevents a future UI
change from accidentally mutating a renderer, window, input device, or audio
device setting after its subsystem has initialized.

## RecompLauncher

[`recomplauncher.json`](../../recomplauncher.json) lets
[RecompLauncher](https://recomplauncher.com) set the game up and start
`bfbc2_recomp.exe` directly, without `bfbc2_launcher.exe`. The build copies it
beside the executable. It needs no code changes:

- The player picks their extracted game folder. RecompLauncher checks it for
  `default.xex` with title ID `454108A8` and writes it to `game_data_root` in
  `bfbc2_recomp.toml`.
- Play passes the same `--normal_frontend_settings=true` and
  `--readback_resolve=fast` as the native launcher, plus
  `--user_data_root={data}`, so saves, profiles, texture overrides and caches
  stay in the game's `recompdata` folder rather than `Documents\bfbc2_recomp`.
- The launcher's General, Graphics, and Input & Audio settings appear on the
  game's page and are written to the same `bfbc2_recomp.toml` keys. So do
  upscaling sharpness, controller vibration, and mute from the Escape menu, and
  the buttons that open that menu on a controller. Developer launches, key
  bindings, and the host frame limiter are not exposed.
- RecompLauncher has no presets, so the handheld preset is a hint in the help
  text of Render scale.
- `system` fills the System Requirements table on the game's page. Keep it the
  same as the [README](../../README.md#play).
- `opens` says that Play goes straight into the game. The shader preparation
  counts as the game, because its screen is in the game's own window.

Without RecompLauncher, nothing changes.

RecompLauncher installs and updates from the zip of the newest GitHub release,
so a change to this file reaches players with the next release.

[`.recomp.json`](../../.recomp.json) is a separate file for project lists such
as [recomp.board](https://recomp.fyi/spec): the game, the disc, the platforms
and the status. It is read from the root of `main` and is not packaged. Edit it
when one of those changes.
