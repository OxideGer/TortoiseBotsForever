---
id: play-commands-addon
title: TortoiseBotsForeverManager Addon
category: play
summary: Installing the Forever addon, what its tabs do, and the TBM messages the server answers.
tags: [addon, tbm, gui, player-controls]
relates_to:
  - play-commands
  - play-getting-started
  - play-commands-bot-panel
---

# TortoiseBotsForeverManager Addon

**TortoiseBotsForeverManager** is the addon for the Forever build. It gives the bots' orders and state a graphical face: party orders, the roster, inventory, behaviour toggles, loot history, guild orders and the run status.

## Installation

1. Download the addon from <https://gitlab.com/tortoisebots/TortoiseBotsForeverManager>.
2. Extract it so the file lands at:
   ```text
   World of Warcraft/Interface/AddOns/TortoiseBotsForeverManager/TortoiseBotsForeverManager.toc
   ```
   (not inside a second folder of the same name).
3. Log in and type `/tbfm` in chat to open or close it. `/tb`, `/tbot` and `/tortoise` work too.

Playing without it works too. When the server enables the hint (`TortoiseBots.Player.AddonHint = 1`; it is off by default), a client that has sent no add-on message by about 45 seconds after entering the world gets one system line saying that the bots have a control panel and where to get it. The line is shown once per character and does not come back on a later login; a GameMaster can clear that with `.tb addonhint reset <character>`. GameMasters and higher security levels never get the line themselves. The delay is `TortoiseBots.Player.AddonHintDelay` (45 seconds by default, kept between 10 and 300).

It is a different addon from the Turtle build's TortoiseBotsManager. The two share a protocol dialect, not a UI.

## Tabs

The window groups the work the way a party does it. Fight, Camp, Party, Guild, Roster and Log are always shown; Raid appears while you are in a raid, and Dungeon and Loot appear only when the server advertises `dungeon-run` or `loot-log`.

| Tab | What it is for |
| :--- | :--- |
| **Fight** | The party in a pull: attack, pull, crowd control and the combat toggles. |
| **Camp** | Between pulls: rest, loot, repair, sell, the camp and ready orders. |
| **Party** | Who does what: roles, follow and stay, formation, buffs and blessings. |
| **Roster** | Who is logged in: your owned characters, their state and the login, logout, invite and summon actions. |
| **Armory** | Gear readiness: the spec and role each of your bots plays, hit and tank defense against an opponent three levels up, and a strip of equipped slots marking empty slots and missing permanent enchants. Lists claimed guild bots, your own alts in the guild and your party bots, online or offline; the equipment strip appears only for an online bot. Shown when the server advertises `armory`. |
| **Guild** | The claimed guild bots, their professions and gear lock, and their guild orders. |
| **Raid** | The raid layout and raid-only orders; shown only while you are in a raid. |
| **Dungeon** | The dungeon run status and plans; shown only when the server advertises the `dungeon-run` capability. |
| **Loot** | Loot and roll history; shown when the server advertises `loot-log`. New loot and roll rows arrive live as the bots find them, without re-requesting a page. |
| **Log** | The protocol log: every `TBM:` line the server sent, for support and checking a panel. |

## What the server answers

The addon sends short verbs over the addon channel, not chat text. The Forever server registers these verbs:

| Verb | What it does |
| :--- | :--- |
| `action <intent>` | The party-wide orders: `attack`, `stop`, `follow`, `stay`, `flee`, `guard`, `stance`, `engage`, `rebuff`, `interrupt`, `pull`, `pullback`, `end pull`, `come`, `hold`, `comestay`, `free`, `focus skull`, `cc <mark> [bot]`, `cc clear [bot]`, `aoe [on\|off\|status]`, `loot [on\|off\|status]`, `auto cc [on\|off\|status]`, `sap [on\|off] [bot]`, `corpse run`, `release`, `repair`, `sell`, `learn`, `rest`, `drink`, `eat`, `use [bot]`, `ready`, `trade`, `raid status`, `raid tankface` and `raid douse`. The `raid custom` intents are refused because that content does not exist on ForeverCore. |
| `free` | A bare `free` from an older panel: the same order as `action free`. |
| `formation [botName] <formation>` | The party formation, or that bot's (the formation word may come first). |
| `strategy <+/-/~>name[,name...] [@role|botName]` / `strategy reset` | The scoped bots' strategies. |
| `downtime` | The same town errand as `.bot downtime`: the panel gets the ok line or the refusal code. |
| `roster` / `list` | The roster snapshot, the handshake trailer and the party's movement states. |
| `who`, `stats`, `add`, `logout`, `remove`, `summon`, `revive`, `maintenance`, `autogear`, `hire`, `status`, `lease`, `command`, `cc`, `ready`, `loot`, `focus`, `release`, `corpse`, `corpserun`, `learn` | The same words as the `.bot` commands of those names (`hire` is the fast path and needs `AiPlayerbot.HireAnywhere`). `revive` answers the same `TBM:ACTION_ACK\|revive\|<scope>\|<count>\|<detail>` line: `bot:<Name>` with count 1 for one bot, and `party` with the number raised for `revive all` (its `revive-row` lines are sent as data before it). |
| `role <bot\|self> <tank\|healer\|dps\|clear\|spec>` | The `.bot role` command: the bot's combat role or a class spec, with the kit and gear following. The Party tab's role and spec pickers send it. |
| `talents <bot> [reset]` | The `.bot talents` command: spend the bot's free talent points, or with `reset` wipe and re-spend its build. |
| `selfpanel <seq> <command>` | The words of `.bot self` for the self-bot panel. One answer per request: `TBM:SELF\|<seq>\|state\|group\|profiles\|error\|<body>`. |
| `armory [<botName>]` | The gear readiness snapshot of the bots you may order (the `.bot armory` command): claimed guild bots, your own alts in the guild and your party bots, online or offline. Offline bots get a row with their cached name, class and level but no equipment strip. Answers `TBM:ARMORY_BEGIN`, one `TBM:ARMORY` per bot and a `TBM:ARMORY_EQ` strip for each online bot, `TBM:ARMORY_END`, then the `TBM:ACTION_ACK\|armory\|roster\|<count>\|-` line. Advertised as the `armory` capability. |
| `alts` | One line per owned bot playing on its own (free mode). |
| `inv` / `inventory` / `item` | The inventory snapshot, and item moves into and out of a bot's bags. |
| `trade` | Drives a trade window with a bot. |
| `prep <bot> [repair]` | What the bot is ready with: usable food, drink, bandages, healing and mana potions, the worst durability, free bag slots and the repair cost. `repair` repairs everything at a repair vendor next to the bot, out of the bot's purse; the answer is the same two lines with what it cost. |
| `bag <bot>` / `bag <bot> move <guid> <bag> <slot> <toBag> <toSlot>` / `split ... <count>` / `merge ... <targetGuid>` | The bot's bags with every item's guid, and rearranging them. An item is named by guid and slot: a request for a slot that holds something else by now is refused. |
| `bank <bot>` / `bank <bot> deposit\|withdraw <guid> <bag> <slot>` | The bot's bank, next to a banker. Stock kept for a guild order is not deposited. |
| `remote <bot> <page>` | Pages and actions at the place where the bot stands. `mail`, `take <mail> <item>`, `money <mail> <copper>`, `send <guid> <bag> <slot> <count>` need a mailbox next to the bot; cash on delivery is never listed or paid, and `send` mails one stack to you. `supply`, `buy <item> <after> <price>` use the vendors next to the bot; `after` is what the bot owns afterwards, so a repeated request buys nothing. `route [<item>]` lists vendors within 150 yards. `camp`, `cast <spell>`, `kit <spell> <guid> <bag> <slot>` place campfires and camp features. `plan <spell> <sets>` compares the material with what you and your companions carry and `team <spell> <sets> <item> <buyerGuid> <after> <count> <price>` buys what is missing. `equip`, `enchant <guid> <bag> <slot>` open a trade with the item in the slot that is not traded, for you to enchant. |
| `remote <bot> errand <item> <count> <maxCopper>` / `remote <bot> errand cancel\|status` | Sends one of your own alts shopping (`TortoiseBots.Remote.Errand`, off by default): it walks to a vendor on its map, buys at most that many (1-255) within the cap and walks back. One trip per bot. It ends on `cancel`, any accepted order, your whisper to the bot or a party order, combat, death, a map change, no way there and after the time limit. Sent over the addon channel only: there is no `.bot` form and no panel button. |
| `behavior`, `totem`, `blessing`, `choice`, `service` | The class and behaviour orders behind those `.bot` verbs. `behavior`, `totem`, `blessing` and `choice` take `bot`, `party` or `raid`, and `raid` resolves every bot in the raid, not only your subgroup; `service` takes `bot` or `party`. |
| `professions` | A bot's profession skills, known recipes and the recipes it could learn. |
| `creator <request> <class> <race> <male\|female> <option> <choice>` | One appearance option of a race and gender, by position: the creator page steps through them. |
| `creatorpreview <request> <class> <race> <male\|female> <companion\|0> <look\|->` | A look the client can draw before the character exists. The display is sent to you alone; hire it with `preview=<id>`. |
| `creatorinspect <request> <name>`, `creatoredit <companion> <name\|-> <surname\|-> <preview\|0>` | Reads and changes one of your live hired companions: name, surname and look. |
| `raidquote <composition>` | The roster and price `hire raid` would run now. `hire raid ... confirm=<terms>` accepts exactly that. |
| `lootlog` | Paged loot and roll history. Rows for new loot and roll votes are also pushed live as bots find them. |
| `order` | Guild orders: list, search, preview, steps, the guild-bot rank report, and the give (`farm`, `craft`, `buy`, `enchant`), `cancel`, `reassign` and `meet` mutations. |
| `command <bot> bank [query]` | The bank panel's transport: `command <bot> bank` lists the bot's personal bank at a nearby banker, `command <bot> bank <item>` deposits and `command <bot> bank -<item>` withdraws, exactly as the [whisper words](whispers.md#banking) do. The bank words are claimed by the whisper path; any other `command` tail runs as the `.bot command` proxy. |
| `ai` | Saved strategy presets. |
| `features` | The server's player-facing switches; `features all <text>` searches the module's settings. |
| `run` | Run status, the nearest plan (`run here`) and the plan list; `run start [<plan>] ...`, `run pause`, `run resume`, `run stop [reason]` and `run events [since=<seq>]` drive the player commander's run (`.bot run`) and answer its lines plus the one `TBM:ACTION_ACK`/`TBM:ACTION_ERR`. |
| `commander bind party [<LeadBot>]` / `commander bind <LeadBot> [<Bot> ...] [inparty]` / `commander unbind` / `commander status` / `commander view on\|off` | The player's binding of its own bots (`AiPlayerbot.RemoteCommander`/`AiPlayerbot.DungeonSelfClear`): the same handler and the same human lines as `.bot commander`, sent as addon lines plus the one `TBM:ACTION_ACK`/`TBM:ACTION_ERR` with the intent `commander bind`, `commander unbind`, `commander status` or `commander view`. Advertised as `commander`, `commander:bind`, `commander:unbind`, `commander:status`, `commander:view`; with the view on, the server also pushes the `TBM:VIEW` frames described in [Commander Commands](commander.md#perception-feed-bot-commander-view-onoff). |
| `cmd <order> [arguments]` | The player's orders over that binding: the same handler and the same lines as `.bot cmd <order>` (the `.tb cmd` order set), sent as addon lines plus the one `TBM:ACTION_ACK\|cmd <order>\|<scope>\|<n>\|<result>` or `TBM:ACTION_ERR\|cmd <order>\|<code>\|<text>`. Advertised as `cmd`. |
| `questlog <bot> <token> list` | The quest log of a bot of yours: one `TBM:QUEST_ROW` per quest, then `TBM:QUEST_END`. |
| `questlog <bot> <token> accept\|share\|drop <questId>` / `questlog <bot> <token> turnin <questId> [rewardId]` | One quest action. Accept and turn-in need a giver or ender (creature or game object) in the bot's reach; your target is tried first. A quest with several rewards needs the reward's ID. |
| `lfg join <dungeonId> <tank\|healer\|dps>` / `lfg status` / `lfg leave` | Your place in the five-player queue of `.bot lfg`. A raid ID is refused (`raid`). |

A verb the server cannot run answers one `TBM:ACTION_ERR|<verb>|<code>|<text>` line, so the addon never waits forever. The addon's Free button sends `action free` (older panels sent a bare `free`); both are the free-move order now.

### Update notice

At server start the module asks GitHub once, in the background, for the newest release of the module and of the addon. The answer rides the handshake as `TBM:LATEST|<module>|<addon>`; the addon compares the two tags with what is installed and offers the newer download. An offline server, a failed or rate-limited lookup and `AiPlayerbot.UpdateCheck = 0` all leave both fields as `-`, and the addon shows nothing. Nothing about the lookup blocks startup: it is one `curl` with a short timeout, off the world thread.

### Capabilities

The handshake sends `TBM:CAPS` with the features this server really has. Always: `claimed-roster`, `inventory`, `professions`, `loot-log`, `behavior`, `service`, `totem`, `blessing`, `blessing-player`, `choice`, `ai`, `pull-seconds`, `flee`, `engage`, `use-object`, `downtime`, `armory`, `guild-orders`, `guild-order-steps`; in the engine build also `dungeon-run` (the `run` verb). `raid-hire` is added when `hire raid` can work: hiring and `AiPlayerbot.HireAnywhere` on, `TortoiseBots.Raid.Enable = 1` and a companion limit of at least 5. `guild-order-nobuy` is added while `AiPlayerbot.GuildOrderPlayerBuy` is off, so the addon hides its Buy option; with the switch on the token is absent and Buy is offered. `guild-order-farm` is added while `AiPlayerbot.GuildOrderPlayerFarm` allows any Farm order; without it the addon hides Farm. The token carries no source filter: the addon offers every Farm filter, and the server names the unsupported source when a give is refused. The addon's Farm window offers the Herbs, Ore, Cloth, Leather and Fish filters; a server that refuses a source says so when the player gives it. For a GameMaster: `tb-gm`. When companion hiring is on: `hiring`; when `.bot hire` works away from a recruiter: `hire-anywhere`. `focus-mark` stays off until the direct focus order lands. The addon only lights a button whose capability is on the line.

## Transport

- The client sends addon messages on the prefix `TBM`. The server accepts them when they arrive as your own self-whisper or on the group addon channel.
- On the roster reply the server names the channel it accepts in `TBM:TRANSPORT|<party|none>`: `party` while you are in a group and the server's addon channel is on (a battleground group with no pre-battleground group gets `none`); `none` otherwise. When it says `none`, the addon falls back to plain `.bot` chat for the words that exist as `.bot` commands.
- Commands are queued per requester and drained on the world thread; the cap is 128 pending commands per player. Past the cap, the excess is dropped and one error line says how many.
- A line is at most 255 bytes each way. A longer reply part is cut at 255 bytes (the server logs that once); structured lists are sent as counted `BEGIN`/`END` chunks so each row fits.
- Addon-language chat never commands a bot: a `TBM` message is a request to the addon channel, not an order to a bot's AI.

## Message streams

Every structured line starts with `TBM:`. The ones the Forever server sends:

| Stream | Meaning |
| :--- | :--- |
| `VERSION`, `PROTO`, `LATEST`, `VERBS_*`, `CAPS`, `TRANSPORT` | Handshake: module version, protocol level and minimum addon level, update-check result (`-` when unknown), advertised verbs, capabilities and the command channel. |
| `ROSTER_BEGIN`, `ROSTER`, `ROSTER_END` | The roster: one row per owned character (`guid`, name, class id, state, grouped, location, class name). The state is `online`, or `removing` once its session has been asked to log out. A hired companion is not a row (its Logout would delete it); `BOTSTATE` still names it, so the bot panels work. |
| `ALTBOTS` | Comma-separated alts of yours playing on their own (`AiPlayerbot.AltBots`). |
| `ALTSUM`, `ALTSUM_END` | One away-summary line per such alt (level, gold, quests, deaths, equipped upgrades, zone), then the count. |
| `CC_ASSIGN_BEGIN`, `CC_ASSIGN`, `CC_ASSIGN_END` | The party bots holding a crowd-control mark. |
| `CLAIMED_BEGIN`, `CLAIMED`, `CLAIMED_END` | The Guild tab: one row per guild bot you control (`guid`, name, class id, level, state, grouped, location, gear lock, professions, alt flag, class name), then your own alts playing on their own in your guild (alt flag 1). The state reads `starting`, `online`, `removing` or `offline`; professions are `<skillId>:<value>` pairs in ascending skill order (`-` when none); the gear lock is 1 at level 60. |
| `BOTSTATE_BEGIN`, `BOTSTATE`, `BOTSTATE_END` | The party bots' movement and behaviour state (`move=follow\|stay\|guard\|free\|flee\|custom`, `sap=<on|off>`, class toggles and active specs). |
| `ARMORY_BEGIN`, `ARMORY`, `ARMORY_EQ`, `ARMORY_END` | The gear readiness snapshot from `.bot armory`/the `armory` verb: the claimed guild bots, your own alts in the guild and your party bots, online or offline. A row carries spec, role, hit and defense against an opponent three levels up, and stats; an offline row has the cached name, class and level and `-` stats. One `slot:itemId:enchantId:miss:quality` strip follows each online bot only (a strip longer than one message arrives in numbered `part/parts` lines). The shapes are on the [Bot Panel](bot-panel.md#bot-armory) page. |
| `INV_BEGIN`, `INV_EQ`, `INV_ITEM`, `INV_END` | One bot's inventory snapshot: money, equipped items with durability, carried items, free and total slots. |
| `SUPPLIES`, `PREP` | The answer to `prep`: `TBM:SUPPLIES\|<bot>\|<food>\|<drink>\|<bandages>\|<healing potions>\|<mana potions>`, then `TBM:PREP\|<bot>\|<lowest durability %>\|<free slots>\|<repair copper>\|<ok or check>`. |
| `BANK_BEGIN`, `BANK_ITEM`, `BANK_END` | The answer to `bank`: each row is `TBM:BANK_ITEM\|<bag>\|<slot>\|<itemId>\|<count>\|<guid>`, the end is `TBM:BANK_END\|<bot>\|<free slots>\|<slots>`. `bag` answers with the `INV_*` lines, with the item's guid as the last field. |
| `REMOTE_ROW`, `REMOTE_END` | One `remote` page: each row is `TBM:REMOTE_ROW\|<bot>\|<page>\|<id>\|<count>\|<command>`, where the command is what `remote <bot>` takes to act on the row (`guide ...` on `route` and `material`, `tool`, `category` on `plan` are information only). The end carries the number of rows. |
| `REMOTE_SOURCE`, `REMOTE_QUOTE` | With a `plan` page, not counted in its end line: who carries an item, and the purchase offered for what is missing. |
| `REMOTE_ERRAND` | A shopping trip: `TBM:REMOTE_ERRAND\|<bot>\|<state>\|<itemId>\|<bought>\|<wanted>\|<copper spent>\|<copper cap>`. The state is `idle`, `going`, `returning` or how it ended (`bought`, `price-above-cap`, `out-of-stock`, `no-money`, `bags-full`, `vendor-gone`, `refused`, `cancelled`, `player-order`, `combat`, `dead`, `map-changed`, `unreachable`, `timeout`, `owner-gone`, `switched-off`). |
| `PROF_BEGIN`, `PROF`, `RECIPE`, `RECIPE_MISSING`, `PROF_END` | A bot's professions, known recipes (with their skill steps and order verdict) and learnable recipes. |
| `CREATOR`, `CREATOR_PREVIEW`, `CREATOR_INSPECT` | `TBM:CREATOR\|<request>\|<options>\|<optionId>\|<choices>\|<choiceId>\|<option>\|<choice>` (or `<request>\|unavailable`), `TBM:CREATOR_PREVIEW\|<request>\|<displayId>` and `TBM:CREATOR_INSPECT\|<request>\|<guid>\|<name>\|<class>\|<race>\|<gender>`. |
| `RAID_QUOTE` | `TBM:RAID_QUOTE\|<count>:<tanks>:<healers>:<damage>:<tier>:<level>:<copper>`, the terms of one `raidquote`, valid once and for ten minutes. |
| `TOTEM`, `BLESSING`, `CHOICE`, `SERVICE` | The shaman totem loadout, paladin blessings, class choices, and what a bot can conjure or portal. |
| `LOOT_BEGIN`, `LOOT`, `LOOT_END` | One page of loot and roll history with the cursor for the next page. A single `TBM:LOOT` row also arrives live, outside any page, as each bot loots an item or casts a roll vote. |
| `ORDER_BEGIN`, `ORDER`, `ORDER_END` | The guild order list: each row is `TBM:ORDER\|<bot>\|<type>\|<itemId>\|<item>\|<have>\|<want>\|<state>\|<reason>\|<zone>\|<difficulty>\|<hours>\|<keep>\|<parent>\|<goldCap>\|<step>\|<need>\|<carry>\|<bring>`. `<type>` is `farm`, `craft`, `buy` or `enchant`; an enchant row's `<itemId>` is the enchant spell and `<item>` its name. `<reason>` is `-` while nothing needs explaining; a working farm row carries `deaths` after three deaths at one place moved its zone or route, until the bot reaches the zone. `<hours>` is `1`–`24` or `inf` (no time limit); `<keep>` is `keep` or `-`; `<bring>` is the comma-separated materials the player supplies, or `-`; `<carry>` is the count in the bot's bags and mailbox not delivered yet (`0` once the hand-off succeeded). |
| `ORDER_ACCESS` | The guild's bot rank and what it reaches: bank tabs, guild gold and whether you may change the rank. |
| `ORDER_STEPS_BEGIN`, `ORDER_STEP`, `ORDER_STEPS_END` | The on-demand step timeline of one order. |
| `ORDER_ENCHANTS_BEGIN`, `ORDER_ENCHANT`, `ORDER_ENCHANTS_END` | An enchant search result or the enchant catalogue a bot knows: `TBM:ORDER_ENCHANT\|<spellId>\|<name>\|<slot>\|<reqSkill>\|<verdict>\|<reagents>`, where `<reagents>` is `itemId:need:have` joined by `;` (`-` when the cast needs none) and `<verdict>` is `ok` or the reason token. |
| `ORDER_ITEMS_BEGIN`, `ORDER_ITEM`, `ORDER_ITEMS_END` | An item search result. |
| `ORDER_WHO_BEGIN`, `ORDER_WHO`, `ORDER_WHO_END` | A guild-wide craft or enchant search: `TBM:ORDER_WHO\|<kind>\|<id>\|<name>\|<quality>\|<slot>\|<reqSkill>\|<bots>`. An enchant row's `<id>` is the spell, `<slot>` its slot token and `<bots>` is `name:skill:have:need:busy` joined by `;`. |
| `ORDER_PREVIEW` | What an order would do, from the same planner the order uses: `TBM:ORDER_PREVIEW\|<bot>\|<kind>\|<itemId>\|<item>\|<want>\|<missing>\|<difficulty>\|<zone>\|<reagents>\|<minutes>\|<goldCap>\|<bring>`. `<minutes>` is the farm order's rough finish time (travel, work and delivery) or `0` when the order has no estimate. |
| `RUN`, `RUN_HERE` | The party's run status and the nearest plan on your map. |
| `FEATURE`, `CONFIG_BEGIN`, `CONFIG`, `CONFIG_END` | The server's switches, and the result of a settings search. |
| `ACTION_TARGET`, `ACTION_PENDING` | A slow order (the `cmd loot\|open\|use\|gossip` tasks) resolved its target and was accepted: `ACTION_TARGET\|<intent>\|bot:<Name>\|<guid>\|<entry>` and `ACTION_PENDING\|<intent>\|bot:<Name>\|<seconds>\|<guid>`, sent before the result line. `<guid>` is the target's 32-hex server guid, the same text the order's reply `target=` field carries. |
| `QUEST_ROW`, `QUEST_END` | A bot's quest log: `TBM:QUEST_ROW\|<token>\|<questId>\|<complete\|incomplete\|failed>\|<goal have/need;...>\|<rewardId,...>\|<title>`, then `TBM:QUEST_END\|<token>\|<rows>`. |
| `ACTION_ACK`, `ACTION_ERR` | One answer to one request: what ran (with the scope and count) or why it did not. An order give's `ACTION_ACK` detail starts with its kind and, for a farm order, carries the same estimate sentence as its preview. |

The Turtle build's perception feed (`VIEW`) and the scout lines are not wired on Forever, so they never arrive.

## See also

- [Bot Commands Overview](README.md) for the `.bot` verbs the panels mirror.
- [Bot Panel](bot-panel.md) for the inspection and gear commands in text form.
