# Co-op for Call of Pripyat

Status: agreed design for the `coop` branch of the stalker-online fork. Inspired
by NVForever's co-op (a clean-room New Vegas engine with built-in co-op), but
built on top of the existing OpenXRay engine instead of a rewrite.

This branch contains no RPG or loot changes: it is OpenXRay plus bug fixes, the
ENet network backend (see `network-backend.md`) and the build / CI setup.

## Goal

2-4 friends play through Call of Pripyat's story together, on Windows and Linux,
with the host's game as the authority.

## Decisions

| Topic | Decision |
| --- | --- |
| Story | One story: the host's save. Guests help and share quest progress and rewards. Whoever talks to an NPC does that dialog. |
| Players | 2-4 |
| Death | A dying player is downed; a teammate revives them with a medkit. If everyone is down, the host reloads. |
| Saves | The host's save keeps each guest's character and inventory by player name; they continue where they left off. |
| Time | Sleeping or skipping time needs every player ready. Cutscenes play for all. No pausing in co-op. |
| Loot | One shared world: whoever takes an item has it. Players trade or drop items to each other. |
| Friendly fire | On, reduced (about 30% damage; tunable). |
| Joining | By IP / Tailscale address first; lobby codes and a relay in phase 4. |
| Platforms | Windows and Linux, same protocol (ENet), so they can play together. |

## Architecture

**Host authoritative.** The host runs the complete game: the A-Life simulation,
story scripts, AI and saves. A guest's game is a client: it sends its own inputs
and actions and shows what the host's world says. X-Ray is already built this
way: even single player runs an in-process server (`xrServer`, `game_sv_Single`)
and a client (`CLevel`), and A-Life lives on the server side.

What single player assumes, and co-op has to change:

1. **One player character.** In single player the actor is an A-Life object
   (`CSE_ALifeCreatureActor`) from the spawn data or the save, controlled by
   the local client. The multiplayer modes instead create an actor per
   connected client through `game_sv_GameState::spawn_begin`. Guests get their
   own actor entities in the host's single-player world, created and owned per
   client, and stored by player name in the host's save.
2. **One centre for A-Life.** Objects go online / offline by distance from
   `graph().actor()`: 39 uses, 26 of them in `alife_update_manager.cpp`. With
   several players, the area around each player has to be online.
3. **Scripts assume one player.** Call of Pripyat's Lua scripts use `db.actor`
   everywhere (quests, dialogs, emissions, PDA, sleep, trading). Each use gets a
   rule: the host, the acting player, the nearest player, or all players.
4. **Single-player-only shortcuts.** Code paths that check
   `psNET_direct_connect` or `IsGameTypeSingle()` deliver messages in-process or
   skip network work; they must keep working for the host's own client while
   guests go over the network.

**Transport.** ENet (reliable / unreliable channels) on every platform; DirectPlay
is gone. Guests join by address; a handshake carries the player name and a
protocol version so mismatched builds refuse each other with a message.

## Phases

Each phase ends with something to play-test with two copies of the game.

0. **Foundation.** This branch; build on Linux and Windows CI; finish and test
   the ENet layer: host a game and join it from a second copy on the same PC.
1. **Together in the Zone.** A guest appears as a second player in the host's
   world: movement, combat, damage, deaths and the world around both players.
   Downed / revive. The riskiest phase.
2. **Items.** Shared loot, inventories, stashes, trading between players and
   with traders.
3. **Story.** The `db.actor` pass over the scripts; quests and dialogs shared;
   "everyone ready" for sleep and time skips; cutscenes for all; guests in the
   host's save.
4. **Ease of use.** Lobby codes, a relay players can host, a launcher with Host
   and Join.

## Testing

Every phase is tested by playing: two copies on one PC for phase 0, then two
machines (Linux and Windows) from phase 1. Failed CI jobs publish their logs
to `ci-log-<job>` branches (see `.github/workflows/cibuild.yml`).

## Risks

- Phase 1 touches the core single-player assumptions; some engine systems may
  turn out to depend on "one actor" in places not listed here.
- The script pass (phase 3) is large: many scripts, many story edge cases.
- Performance with several online areas at once (A-Life, AI, physics).
