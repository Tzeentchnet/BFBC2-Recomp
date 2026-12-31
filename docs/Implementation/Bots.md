# Multiplayer against local bots

Last updated: 2026-12-31

This page records an exploration on the `bots` branch: can the multiplayer maps
be played alone, offline, against computer-controlled soldiers? Nothing of this is
in the port yet. Two research scripts build and start a prototype.

## Result

Yes, and with the soldiers and the artificial intelligence that are on the disc. In
the prototype, MP_006CQ (Arica Harbor, Conquest) runs offline with 20 campaign
soldiers around its three flags. In test runs they:

- noticed the player, turned round and shot, and killed the player;
- could be killed, and the next soldier then appeared in the same place;
- appeared in the stock kill message and kill camera, after which the player could
  choose a spawn point and return.

They do not walk. The multiplayer maps have no navigation data, and the prototype
borrows a file that does not fit. This is the main work left.

## Try the prototype

The scripts need Python 3 and use the reader's own extracted game. Nothing from the
game is in this repository. The test folder must be on the same drive as the game.

```powershell
python -I scripts/research/build_bot_level.py <extracted game folder> out/bot-level/game
python -I scripts/research/play_bot_level.py <bfbc2_recomp.exe> out/bot-level/game
```

Answer the question about a squad, then choose a kit and the Russian deployment. Each
soldier appears five times (`--lives`).
`--at deployment` puts six of them in front of the player's spawn points instead,
which is the quickest way to see a fight. Saves and settings go to
`out/bot-level/game-user`.

The unchanged files in the test folder are hard links to the game. Deleting the
folder is safe, but editing a linked file in place would change the game too.

The runs used a local build of v0.3.0 plus three commits and uncommitted changes. The
port needs no change for the prototype.

## What a multiplayer map needs

| Change | Without it |
| --- | --- |
| `LevelData.HasAI` set to true | Soldiers appear but only stand there. The server skips the start of its AI (`sub_82C91E50`). |
| `LevelData.PathfindingTypes`, copied from SP_02 | The game crashes while loading (null call in `sub_8322BC18`). |
| `Output/xenon/ai/levels/<level>/{infantry,vehicle}/pathdata.hpd` | The game crashes while loading (null call in `sub_82BCA330`). |
| 227 files from `sp_common` and SP_02, 3.0 MB | The map's packages lack this campaign soldier, its weapon and its behavior. |
| The menus' single-player flag set to 0 | The game crashes when the player dies. |

**Spawners.** Campaign enemies and multiplayer spawn points are the same class,
`SoldierSpawnEntityData`. A multiplayer one has no `SoldierKit` and no `Template`.
With both set, and an event connection from `HumanPlayerEntityData.OnPlayerEnter` to
`Spawn`, it creates a soldier.

**Respawning.** `OnKill` connected to `Spawn` of the same spawner did not bring the
soldier back, even with `AllowMulipleSpawn` set. SP_02 connects `OnKill` to the
`Spawn` of the next spawner, and that works.

**Single-player flag.** The tests start the map through the routine that starts the
campaign (`sub_82DCBA60`). It sets a byte at offset `0x41AB0` of the menu object
(pointer at `0x83CA2298`). The death screen then asks for a game tip, `sub_82DC45C8`
returns without filling in its two results, and the menu calls through them. With the
byte at 0, the tip, the squad panel and the multiplayer loading map appear.
`play_bot_level.py` writes it from outside. The port should set it, or start the map
the way the multiplayer menu does.

## Existing projects

Neither of the two servers that were suggested as a base can be used for this.

- [`bfbc2-server-with-bots`](https://github.com/JeffMolenaar/bfbc2-server-with-bots)
  has no server and no bot code, only settings, setup scripts and placeholders. It
  expects Venice Unleashed, which is a
  [Battlefield 3 platform](https://veniceunleashed.net/). It has no license.
- [`bfbc2-server`](https://github.com/jkuettner/bfbc2-server) packs the dedicated
  server for PC and an emulator of EA's master server into containers. Its README
  does not mention bots, and it states no license. The Xbox 360 game runs its own
  server in the same process, so it is not needed offline. The master server could be
  a reference for online play later (see [Networking](../Networking.md)). The
  project has [moved to Codeberg](https://codeberg.org/jkuettner/bfbc2-server).

According to a
[comment from 2019](https://steamcommunity.com/app/24960/discussions/0/1815422173030107911),
bot mods for the PC version also put campaign soldiers on the multiplayer maps.

## Plan

### 1. Make the soldiers walk

Every campaign level has navigation data for the Kynapse middleware, 0.2 to 25 MB for
infantry. No multiplayer level has any. The file starts with `Kynogon HPD` and a
little-endian table of sectors with their bounds; the rest is not decoded.

Find out first what the smallest file is that lets one soldier walk on flat ground.
Then choose:

- **Generate the files** from the collision geometry of each map. This gives the best
  behavior, because the campaign's cover, flanking and vehicle logic can then work.
  It needs the whole format.
- **Walk without a mesh.** The game contains `CCanGo_RayCast` and `CGoto_Trivial`,
  which by their names test a straight line and walk along it. Combined with hand-made
  routes between flags this could be enough for infantry. Whether the game can be set
  to use them is not known.

### 2. Move the changes into the port

- Apply the level changes in memory, where `src/bfbc2_package_plan.cpp` already
  merges packages. This needs a DBX writer in C++. The Python one reproduces all 861
  DBX files of the MP_006CQ package byte for byte.
- Accept multiplayer levels as a start level, and set the single-player flag.
- Test through Splash as well. A direct start loads packages differently and hides
  low memory (see [Known issues](./KnownIssues.md#shared-packages-loaded-twice-fixed)).

### 3. Make it a match

- Score and round: the display shows 0 to 0 with the placeholder "the text" for team
  names. How a round starts, and whether soldiers count as players for tickets and
  flags, has not been examined.
- Send soldiers to flags, for example with the campaign's `AreaOrder` and
  `SearchAndDestroyOrder`.
- Soldiers for both teams, in the right uniforms and with all four kits. The
  prototype uses Russian soldiers for the American team.
- Respawning without a limit.

### 4. Everything else

Vehicles, the other modes and the rest of the 20 multiplayer levels, and settings for
the number of soldiers and their skill. `Server.DifficultyMode` exists, but its effect
on these soldiers has not been measured.

## Open question: dark weapons

In the first tests the player's rifle and hands looked black. The weapon model, its
textures and its attachments do load: a brightened picture shows them in full, and the
weapon is lit normally after turning on the spot. It is dark when the sun is behind it.
Whether an Xbox 360 shows it as dark has not been compared.
