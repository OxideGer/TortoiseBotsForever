# FusionCore-Test

A test build of TortoiseBotsForever with extra features. It is not an official release and not a merge request. Single fixes
are sent to the original projects separately.

## Based on

| Part | Version |
|---|---|
| Module | `tortoisebots/TortoiseBotsForever`, `dev` at `c58318ae6` |
| Core | `Karrz1/TrinityCore`, `forever` at `fb61a0b14a` (0.1.42.1) |
| Client | 1.60.1, build 71346 |

## Build

1. Check out the core at the commit above.
2. Apply the patches in `forever/patches/fusioncore` in order: `git am <path>/*.patch`.
3. Put this branch in `src/modules/TortoiseBots` and build as described in the module's documentation.

## Added

- The server also answers the older bot, self-bot and GM panels (`PBC`, `FBOTS` and `.playerbot`). The panels are not part of
  this branch.
- Companion creator: class, race, gender, look, name, professions.
- Companions can be kept over a restart.
- Remote windows for bags, gear, professions, camp, mail and supplies.
- Combat help for your own character with `.bot self`, and one step per key press with `.bot lazy`. You keep control, your
  character never becomes a bot. Off by default.
- Quest log, dungeon finder, raid quote before hiring, world boss call (off by default).

New settings are in `forever/conf/tortoisebots-ext.conf.dist`.

## Core patches

| Patch | Setting | Default |
|---|---|---|
| Log where a stop request came from | none | always on |
| Bots do not reduce the kill experience of players (with unit test) | `Group.KillXp.IgnoreBots` | off |
| No shared collections for accounts without a Battle.net link | `Collections.RequireBattlenetLink` | off |
| Fix a crash on start with two client languages | none | always on |

## Client languages

Bots look up spells by their English names. With another client language, extract the enUS tables as well and put them into
`data/dbc/enUS` next to your own language. Otherwise many orders answer "not trained".

## Tested

- 105 of 105 automated panel steps on a running Windows server with German and English data.
- Not tested yet: the three panels in a real game client, real raids, Linux.

## Known issues

- Memory grew by about 150 MB per hour in a run of 150 minutes. The cause is not known yet.

## Licence

AGPL-3.0-or-later like the module. Files that name GPL-2.0-or-later keep their notice. The core patches are GPL-2.0 like the core.
