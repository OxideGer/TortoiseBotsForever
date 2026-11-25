---
type: Reference
title: Developer Port Rules
description: Single-repo dual-core invariants, vertical slices, and Tortoise 1.18.1 compatibility.
tags: [developers, port-plan, census, dual-core]
status: stable
generated: { by: "antigravity/gemini", at: "2026-11-25T14:54:00Z" }
sources:
  - id: port-plan
    resource: https://github.com/TortoiseBots/TortoiseBotsForever/blob/main/forever/docs/PORT-PLAN.md
    title: Vertical-slice port plan
  - id: census
    resource: https://github.com/TortoiseBots/TortoiseBotsForever/blob/main/forever/docs/CENSUS.md
    title: Bot brain compile census
---

# Dual-Core Invariants

- **One repository, two cores:** TortoiseBotsForever shares the repository with Tortoise WoW 1.18.1 and delivers ForeverCore support in vertical slices (`forever/docs/PORT-PLAN.md`).[^port-plan]
- **Keep Tortoise 1.18.1 green:** Any change that breaks `TortoiseBots.cmake` is not finished.
- **Compile census:** `forever/docs/CENSUS.md` tracks how much of the bot brain currently compiles on ForeverCore.[^census]
- **Private WIP:** Do not reference this private repository in public TortoiseBots PRs, docs, or Discord.

Related: [Port Overview and Status](../port/overview.md), [Build and SQL Setup](../operations/build-and-setup.md).

[^port-plan]: Vertical-slice port plan
[^census]: Bot brain compile census
