# Reverse-engineering notes

Last updated: 2026-12-30

Facts about how `Game.xex` works that are not needed to build or play, but save
time when you trace it. All addresses are guest addresses in the `Game.xex` of
the [supported disc](./SdkSetup.md#supported-disc). They were checked against
the loaded game image on 2026-12-30, except where a line says it comes from a
trace.

- [Read the game image](#read-the-game-image)
- [Saves and storage](#saves-and-storage)
- [Messages between systems](#messages-between-systems)
- [Menu commands](#menu-commands)
- [Built-in debug features](#built-in-debug-features)
- [Squad behaviours and orders](#squad-behaviours-and-orders)
- [Grass](#grass)
- [Functions that code generation missed](#functions-that-code-generation-missed)

## Read the game image

`--gameplay_dump_game_image=<file>` writes the loaded image, guest addresses
`0x82000000-0x84000000`, to a file. Gaps are filled with zeros, so the file
offset is the address minus `0x82000000`. The file is game data: keep it local.

`--gameplay_call_trace=<address>,...` logs calls to the listed functions. It
sees only calls through the function dispatcher (virtual and indirect calls).
Direct calls between generated functions do not appear.

## Saves and storage

The menu creates the storage system when the player presses Start:

| Item | Address |
| --- | --- |
| Menu object (pointer) | `0x83CA2298` |
| Menu's memory-card setup | `sub_82F0D120` |
| `UIMemCard` object, held by the menu at `+0x41B2C` | table `0x82A994D8` |
| `UIMemCard` setup, creates the storage manager | `sub_833385D0` |
| Storage manager (pointer) | `0x83CF1738`, table `0x82AF36F0` |
| Active storage user, `-1` if none | `0x8364D67C`, set by `sub_8350E680` |
| Device check that runs first in all eight storage jobs | `sub_83518690` |
| Device selection, calls `XamShowDeviceSelectorUI` | `sub_83510330` |

- A storage job does nothing while the active user is `-1`.
- The storage device is chosen inside each storage job, only when it is needed.
  Choosing a device earlier therefore does not make a save start.
- A direct mission start (`--auto_start_campaign`) skips the menu. It runs the
  memory-card setup itself, but checkpoints are still not written to disk
  (traces, 2026-11-02). Restarting from the last checkpoint works within that
  session. Use the
  [normal campaign flow](./Testing.md#persistent-normal-campaign-flow) to test
  saving.
- `--auto_start_campaign_user_login=true` also runs the menu's login step,
  `sub_82F14878`. It reaches the storage system and then hangs: the main thread
  and the storage thread both wait in `sub_82BDA7C0`, the wrapper of
  `RtlEnterCriticalSection`. Which lock it is was not found. The normal flow
  does not need this option.
- The checkpoints in a level are `SaveEntityData` entries in its DBX data. SP_04
  has 20, all named `Last Checkpoint` with the file name `SAVE_4163368501`. On
  disk, progress is in the profile's `PROF_SAVE`.

[Save and storage-device survey](../RecompProjects.md#save-and-storage-device-survey)
compares this with other ports. Our handling is in
[bfbc2_gameplay_test.cpp](../../src/bfbc2_gameplay_test.cpp).

## Messages between systems

`sub_82B7E338` returns the message manager at `0x836510A0` (table `0x82A0101C`).
Each message has a category and a type.

| Table entry | Purpose |
| --- | --- |
| 2, `sub_82B7F008` | Register a listener for a category |
| 6, `sub_82B7DFE8` | Send a message by category and type |
| 7, `sub_82B7E038` | Send a finished message object in a category |

Both send functions deliver through `sub_82B7D1C0`, which calls entry 1 of every
listener with the category, the type and the message. Storage results use
category 2; `UIMemCard` listens to them with `sub_8333A800`.

## Menu commands

The menu calls the game by name. The table at `0x82A2DAE8` holds 166 pairs of
name address and number. From `0x82A2E018` on, a second list in the same form
names the values that the menu reads. `sub_82EFA558` turns a name into its
number, and two functions act on it: `sub_82DE94B8` and `sub_82F16AD0`.

| Command | Number | Command | Number |
| --- | ---: | --- | ---: |
| `startSavedSingleplayer` | 16 | `continueSP` | 101 |
| `doRestartLevel` | 18 | `newSP` | 102 |
| `doLastSavePoint` | 19 | `memCardResponse` | 109 |
| `loadSettings` | 78 | `skipCutscene` | 121 |
| `saveSettings` | 79 | `readyToLogin` | 125 |
| `startPressed` | 83 | `numDialogs` | 128 |
| `querySavedGames` | 99 | `changeStorageDevice` | 129 |

`newSP` ends in `sub_82DCBA60`, the function that a direct mission start calls.

## Built-in debug features

These names exist in the released game. None is known to work; a name alone does
not prove that the code behind it is still there.

| Settings | Purpose, judging by the name |
| --- | --- |
| `Client.DebugMenuOnLThumb` | Debug menu on a left stick click |
| `Client.SpawnPoint` | Start at a named point |
| `Client.InvertFreeCamera` | Option of a free camera |
| `Server.IsGodMode`, `Server.IsJesusMode`, `Server.HasUnlimitedAmmo` | Cheats |
| `Server.RespawnOnDeathPosition`, `Server.IsAiEnabled` | Test options |
| `Render.DebugRendererEnable` | Debug drawing |

The names `FreeCamera` and `ToggleCamera` also occur, but how a free camera is
entered is not known.

SP_04 contains debug menu entries that jump to a part of the mission: `Landing`,
`Town`, `Race`, `Race 2`, `Race 3` and `Comm Base`. They are
`DebugMenuItemEntityData` entries in `Levels/SP_04.dbx`. Their `OnActivated`
event stops the opening cutscene, among other things. Sending that event from
our code would be a real section skip.

The one test so far (2026-11-02, left stick click in the SP_04 helicopter)
showed no menu. It does not settle the question: it set
`GameRender.DebugRendererEnable`, but the category of that setting is `Render`,
so debug drawing was never on. Repeat it with the names above, also on foot.

## Squad behaviours and orders

These classes were traced for the
[squad movement fix](./KnownIssues.md#friendly-squad-movement).
`-TraceFriendlyOrders` hooks several of them.

| Class or function | Address |
| --- | --- |
| `SquadBehaviourMoveInFormation` | table `0x82A88024`, update `sub_832278D0` |
| `SquadBehaviourAirCombat` | table `0x82A88C24` |
| `GoalMoveTo` | table `0x82A89684`, clears the route in `sub_832393E8` |
| Follow-player order | table `0x82A874E8`, runs in `sub_832089D0` |
| Move order | created by `sub_8321C130` |
| Route order | runs in `sub_83208830` |
| Orders a squad may use | `sub_831F4F48` |

- `sub_831F4F48` reads a mode from the squad. Mode 1 leaves out
  `FollowPlayerOrder`; modes 2 and 3 add it, and mode 3 also adds
  `FollowLeaderIntoVehicle`. Mode 1 is normal where the squad leads the player,
  as at the start of SP_02.
- `GoalMoveTo` clears its route, among other cases, once more than five plans
  have failed. Routes that keep disappearing are a sign of failed path searches,
  not the cause.

## Grass

The settings call it undergrowth. The game keeps the plants of 7 by 7 cells of 16 by
16 m around the camera, and builds up to four cells at a time (`UndergrowthUpdateCellCount`).

| Item | Address |
| --- | --- |
| Undergrowth object | table `0x82A90AF8` |
| Update, once per frame, called only through the table | `sub_8328BC88` |
| Take a free slot for a cell and draw its mask | `sub_8328A220`, `sub_83289880` |
| Start the job that places the plants | `sub_83287900` |
| The job, reads the masks | `sub_83287128` |

A slot keeps its mask texture, three surfaces of 64x64 texels. A cell goes through
these states:

| State | Meaning |
| --- | --- |
| 0 | Unused |
| 1 | Waits for a free slot |
| 2 | Mask requested. A GPU event query tells when it is drawn |
| 3 | The job can start |
| 5 | Built. The update function then frees the slot. Ground without plants goes here directly |
| 6 | Done |
| 7 | Old plants, kept until the cell is built again |

`VisualTerrain.UndergrowthRegenerateEnable` rebuilds all cells.

The offsets in the object are in
[bfbc2_undergrowth.cpp](../../src/bfbc2_undergrowth.cpp).

## Functions that code generation missed

Code generation finds functions by following calls. A small function whose
address is only stored in a table or passed on as a callback can be missed. When
the game calls one, it stops with `Missing function 0x...` in the log and exit
code 3. Such functions are listed by hand in
[game_functions.toml](../../config/game_functions.toml) and
[splash_functions.toml](../../config/splash_functions.toml).

To find them, collect every address in the code range that the program uses as a
value:

- aligned words outside the code range, and
- addresses that the code calculates with a `lis` and `addi` pair.

Leave out those that are already registered functions or lie inside one. Most of
what remains in a gap between two functions is real. The rest are easy to tell
apart: jump tables (the words there are addresses), exception handlers (named by
a table at `0x82AFBxxx`-`0x82AFCxxx` in `Game.xex`), and zeros.

A search on 2026-12-30 found 24 in `Game.xex` and 39 in `Splash.xex`. The
[official SDK build](./OfficialSdk.md) finds all of them by itself, and its code
for them is the same. They are now in the two lists, and the same search finds
no more. Two kinds are common:

- Steps that call an object's table entry, four instructions long, passed on as
  a callback (`0x83100F68` and the ones after it).
- In `Splash.xex`, two-instruction steps that correct the object address and jump
  to the real function (`0x82DD90C8` and the ones after it).

Generating the code again takes about two minutes with the release build of the
generator.

### Do not add these

The first search, in November 2026, also turned up eight addresses that are not
functions of their own. Adding one of them, `0x83001388`, stopped the game with
`Unresolved branch from 0x830013F8 to 0x830012D8`. Seven lie inside another
function:

`0x82F991F8`, `0x82F9E4E0`, `0x82F9E658`, `0x82F9F1C4`, `0x82FCD220`,
`0x83001388`, `0x8351C6CC`

The eighth, `0x82FA899C`, is the exception handler of `sub_82FA8178`.

`0x82C0C368` and `0x82C41CF0` were left out together with these eight until
2026-12-30, but they are real functions.
