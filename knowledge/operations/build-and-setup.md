---
type: Playbook
title: Build and SQL Setup
description: Pinned ForeverCore checkout, CMake flags, config placement, and world DB updates.
tags: [build, cmake, config, sql, forevercore]
status: stable
generated: { by: "antigravity/gemini", at: "2026-11-25T14:54:00Z" }
sources:
  - id: pinned-core
    resource: https://github.com/TortoiseBots/TortoiseBotsForever/blob/main/forever/PINNED_CORE
    title: Pinned ForeverCore commit
  - id: sql-readme
    resource: https://github.com/TortoiseBots/TortoiseBotsForever/blob/main/forever/sql/README.md
    title: World SQL updater steps
---

# Build

Build inside a `Karrz1/TrinityCore` (`forever` branch) checkout at the commit pinned in `forever/PINNED_CORE`:[^pinned-core]

```bash
git clone git@github.com:TortoiseBots/TortoiseBotsForever.git src/modules/TortoiseBots
cmake -S . -B build -DBUILD_TORTOISEBOTS=1 -DTORTOISEBOTS_SLICE1=ON
cmake --build build -j"$(nproc)"
cmake --install build
```

- `BUILD_TORTOISEBOTS=1` enables the module.
- `TORTOISEBOTS_SLICE1=ON` compiles the ported bot engine (without it bots log in but do not think).

# Configuration and SQL

- `cmake --install` copies `tortoisebots.conf.dist` into `worldserver.conf.d/`.
- Copy `forever/conf/aiplayerbot.conf.dist` to `aiplayerbot.conf` next to `worldserver.conf`.
- Register `forever/sql/world` in `updates_include` so the core updater applies dungeon plans and boss rows (see `forever/sql/README.md`).[^sql-readme]

Related: [Port Overview and Status](../port/overview.md), [Developer Port Rules](../developers/port-rules.md).

[^pinned-core]: Pinned ForeverCore commit
[^sql-readme]: World SQL updater steps
