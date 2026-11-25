---
type: Architecture
title: Port Overview and Status
description: Headless session design, working features on ForeverCore, and unported systems.
tags: [port, forevercore, status, commands]
status: stable
generated: { by: "antigravity/gemini", at: "2026-11-25T14:54:00Z" }
sources:
  - id: tb-commands
    resource: https://github.com/TortoiseBots/TortoiseBotsForever/blob/main/forever/docs/TB-COMMANDS.md
    title: ForeverCore .tb GM command reference
  - id: unported
    resource: https://github.com/TortoiseBots/TortoiseBotsForever/blob/main/forever/docs/UNPORTED.md
    title: Unported engine parts list
---

# Architecture

TortoiseBotsForever ports TortoiseBots to **ForeverCore** (`Karrz1/TrinityCore`, branch `forever`) without modifying core code: the module uses only public game APIs and script hooks, logging bots in as headless character sessions with no game client.

# What Works Today

Bots are driven via `.tb ...` in GM chat or `tb ...` on the worldserver console (full reference in `forever/docs/TB-COMMANDS.md`):[^tb-commands]

- Bot character creation, login/logout, and grouping with a player.
- Core TortoiseBots engine for following and combat (warrior and priest ported).
- Party orders: attack, pull, follow, stay, come, free, focus, roles (`tank`, `healer`, `DPS`), and party commander.
- Dungeons: entering instances, death/revive, and full Ragefire Chasm runs led by a tank bot from a dungeon plan.
- Doors, chests, looting, bags, and the observability dashboard (`tools/observability`, `run-dashboard-forever.sh`).

# Not Ported Yet

- `.bot` player commands and addon protocol (`TortoiseBotsForeverManager` currently bridges through `.tb`).
- Pool bots and the living world, hired bots, Auction House, guild orders, battlegrounds, and remaining classes/engine parts tracked in `forever/docs/UNPORTED.md`.[^unported]

Related: [Build and SQL Setup](../operations/build-and-setup.md), [Developer Port Rules](../developers/port-rules.md).

[^tb-commands]: ForeverCore .tb GM command reference
[^unported]: Unported engine parts list
