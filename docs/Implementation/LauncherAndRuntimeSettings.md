# Launcher and in-game settings

BFBC2 Recomp separates settings that are consumed during startup from settings
that have been verified safe to change while the game is running.

## Launcher

Start the native Windows launcher from the same directory as the game
executable:

```powershell
.\out\build\win-amd64-debug\bfbc2_launcher.exe
```

The launcher provides:

- The extracted game folder. The selected folder must contain `Default.xex`.
- Automatic, Direct3D 12, or Vulkan graphics backend selection.
- Base resolution, internal render scale, fullscreen mode, and display monitor.
- Vertical synchronization.
- XInput or SDL controller input.
- Mouse-and-keyboard mode and relative mouse capture.
- Audio device buffer size.

The launcher saves these values to `bfbc2_recomp.toml` beside
`bfbc2_recomp.exe`, then starts that executable. It preserves unrelated TOML
keys so advanced settings can coexist with the curated launcher options. The
file is replaced atomically to avoid leaving a partially written
configuration.

For a normal launch, the launcher also passes
`--normal_frontend_settings=true`, `--readback_resolve=fast`, and a
one-second-flush `bfbc2_recomp.log` beside the executable. The persistent log
preserves the final runtime diagnostics if startup fails. The game reads a
private, in-memory copy of `XenonGameSettings.cfg` with
`Client.LoadMenu` enabled and the `Client.Level` and `Server.Level` test
overrides removed. All other settings are preserved, and the original file is
not modified. Fast resolve readback is required for SP_01's scene composition;
without it, the 3D scene is nearly black while text and HUD overlays remain
visible. A missing settings file is treated as an empty file; unreadable or
malformed files cause startup to fail with a diagnostic.

Renderer, resolution, fullscreen, monitor, controller-backend, and
audio-buffer changes require a new launch. Vertical synchronization and the
mouse-and-keyboard options also appear in the launcher so their initial values
can be selected before the game starts, even though they are safe to change
later.

Command-line arguments override saved configuration values. The deterministic
test scripts continue to pass explicit arguments and use isolated game-setting
snapshots where required. An explicit `--gameplay_test_settings_root` takes
precedence over `--normal_frontend_settings` for diagnostic launches.

## In-game menu

Press **Escape** to open or close the in-game settings menu. The menu contains
only curated settings whose ReXGlue cvars are marked for hot reload:

- **Video:** vertical synchronization, FPS counter, texture filtering, and the
  Direct3D 12 host frame limiter.
- **Controls:** mouse-and-keyboard mode, mouse capture and sensitivity,
  controller vibration, and the standard keyboard/mouse bindings.
- **Audio:** mute.

Changes apply immediately and are saved automatically to
`bfbc2_recomp.toml`. If persistence fails, the runtime value is reverted and
the menu reports the error.

Opening the menu releases relative mouse capture. ReXGlue suppresses guest
gameplay input while ImGui owns keyboard or mouse input, then restores normal
input when the menu closes. The menu does not pause the game simulation.

## Safety boundary

ReXGlue assigns each cvar one of three lifecycle states:

- **Hot reload:** may be changed by the in-game menu.
- **Requires restart:** may be saved by the launcher but is not changed in a
  running process.
- **Initialization only:** fixed before the affected subsystem is created.

The menu enforces this metadata independently of which controls it displays.
Unknown settings, commands, restart-required values, and initialization-only
values are rejected by the live-settings path. This prevents a future UI
change from accidentally mutating a renderer, window, input device, or audio
device setting after its subsystem has initialized.
