---
id: play-guild-orders
title: Guild Orders
category: play
summary: How to send guild bots to farm or craft items for the guild bank, and what each order state means.
tags: [guild, orders, farm, craft, guild-bank]
relates_to:
  - play-commands-roster-and-hiring
  - play-commands-addon
  - play-getting-started
  - server-settings-guild-orders
---

# Guild Orders

In your own guild you can send a bot to fetch items for real: it crafts or gathers them and brings them to the guild bank. No cheats: the bot gathers, crafts and shops the same way a player would. Orders are given and followed in the **TortoiseBotsForeverManager** addon (the Guild tab), not from chat.

## Quick start

Before you start:

- A bot of yours in the guild. Invite a pool bot like any player (`/ginvite <name>`); it accepts when it may (see [Guild bots](getting-started.md#guild-bots)).
- Your guild rank must be allowed to edit officer notes.
- For bank delivery, an unlocked guild bank. Tab 1 opens to the bots' rank by itself from the next server restart; until then, or without an unlocked bank, finished items go by mail. See [Guild bank access](#guild-bank-access).

Example: 20 Copper Ore from a bot:

1. Open the addon (`/tbfm`, or `/tb`), go to the **Guild** tab and press **Order** next to the bot. Search for "copper ore", pick the Farm order and set the amount to 20.
2. Press Send. The bot checks its own bags, then works the order.
3. When the 20 are together, it walks to a guild banker and deposits them. If the bank refuses, it mails them to you.
4. The order list shows the delivered count while it runs, and the row ends `done` or `mailed`.

## Order types

| Order | What the bot does |
| :--- | :--- |
| Farm | Only farms: it takes the item from its bags or mailbox, then gathers a herb or ore node it can see, or fishes. For a skinning item, the mobs it fights while the order runs can fill it. It never crafts, never buys at a shop or the auction house and never asks another bot. Works in the area it is already in; it does not plan a trip to a distant zone. An item every shop sells without a stock limit is refused up front with `nosource`. |
| Craft | Crafts the item if it knows the recipe. It collects missing reagents from its bags and mailbox, takes a missing reagent from the guild bank when a banker is in reach (see [Guild bank access](#guild-bank-access)), crafts a missing intermediate, buys a missing reagent on the auction house, and only then gathers a reagent node in reach. With no recipe, it buys the item, then gathers or fishes for it. |

The addon preview checks the order before it is created: an item the bot cannot source, or a craft it cannot make, is refused there.

**Not on ForeverCore yet:** Buy orders (the server refuses them), enchant orders (refused), sub-orders to other guild bots, the order time limit, keep/restock orders and the materials-you-bring option. The last three are stored but do not change what the bot does.

## States

The order row shows a state and, for a refusal, a reason.

- The count is what reached the guild bank (or the giver by mail), not what the bot still carries. While an order runs, the carried figure shows items in the bot's bags and mailbox not delivered yet; once handed off (`done` or `mailed`) it drops to `0`, while a `cant` row keeps the last scanned figure.
- A finished order stays visible until you cancel it or give a new one.

| State | Meaning |
| :--- | :--- |
| `working` | The bot is crafting, gathering, fishing or buying. |
| `waiting` with reason `needitems` | Nothing else can be sourced: the bot needs the listed materials from you. It resumes when they arrive in its bags, mailbox or accessible guild bank. |
| `delivering` | Amount reached (or bags full): on the way to a guild banker or a mailbox. |
| `done` | Deposited in the guild bank. |
| `mailed` | The bank refused or could not be reached; items mailed to the giver. Reason `bankdenied` means the bank refused the deposit and the mail took the stock. |
| `noskill` | The item needs a profession the bot lacks, or its skill is too low. |
| `cant` | No reachable banker or mailbox, or no room in the bags (`bagsfull`). |

## Where the bot gets items

For the ordered item, the bot checks its own bags and mailbox first. A farm order then gathers a node in sight or fishes, and nothing else. A craft order takes a missing reagent from the guild bank first, then crafts what it can, buys a missing item or reagent on the auction house, and only gathers a node when buying is not possible. A material none of those can get goes on the order's [need list](#need-list) instead of ending the order; the bot keeps working the other materials until nothing but the list is left.

The guild bank serves a craft order's reagents, never the finished item: a farm or buy order does not take its own item out of the bank. The bot must stand near a guild banker (within 300 yards) for the bank step; it walks to one it can see. With [`AiPlayerbot.GuildOrderBankWithdraw`](../server/settings/guild-orders.md#aiplayerbotguildorderbankwithdraw) off, the bank is not read for reagents at all. A tab the bots' rank may not withdraw from, or a spent daily withdrawal allowance, is not retried every tick: the order keeps the bank off for ten minutes and works the other sources meanwhile.

Auction purchases spend guild gold first, up to the order's `gold=` cap, then the bot's own gold (also within that cap). The bot draws the guild gold at a guild banker near the auction house, in one visit per purchase; whatever it does not spend is paid back into the bank on its next banker visit. Bank gold is used only for an order that carries a `gold=` cap, that you gave while your guild rank could withdraw gold, and whose giver still holds that right: the officer-notes right that lets you give orders is not the same permission, and a demotion or leaving the guild stops the draw at the next banker visit. With [`AiPlayerbot.GuildOrderBankGold`](../server/settings/guild-orders.md#aiplayerbotguildorderbankgold) off, without a `gold=` cap, without that right, or when the bot rank may not withdraw guild gold, it uses its own gold only. Purchases also walk away from listings far above the item's usual price, so an order without a `gold=` cap cannot overpay.

When its bags are full and it has none of the ordered item, a farm order throws out grey or white junk to make room: grey before white, cheapest stack first, and never green or better items, quest items, tools, ammo, reagents a spell it knows uses, its hearthstone, keys or bags. With nothing it may throw out, the order stops at once as `cant` with reason `bagsfull` instead of idling at nodes it cannot loot. When it already carries some of the ordered item, a blocked node or skinnable corpse sends it to deliver what it has instead of waiting for the amount. With no banker or mailbox in reach it waits as `delivering` with reason `bagsfull` for one, rather than ending `cant`. If that room-making destroys an item on one of your own alts playing on its own, the alt tells you by whisper.

## Need list

When the bot and its other sources cannot get a material, that item goes on the order's need list right away. The order does not fail: it keeps working the other materials and the intermediates it can craft.

- The bot whispers you once when the list gains an item or asks for more: what it still needs and how many.
- Only when nothing but the listed items is missing does the order wait as `waiting` with reason `needitems`. The order row shows the item counts to bring.
- Bring them by trade, by mail, or by putting them in the guild bank. The list shrinks as they arrive in the bot's bags, its mailbox or an accessible guild bank; when the list empties the order resumes by itself.
- A parked order also re-checks its sources every ten minutes, so a restocked vendor or a new listing can resume it without you.
- The wait does not count as work: the bot is not idling at a farm spot, it is waiting on your delivery.

## Delivery

When the amount is reached, the bot walks to a guild banker within reach and deposits into the guild bank. The bank must be unlocked and have a tab the bots' rank may deposit into; otherwise, or when no banker is within reach, the bot mails the items to you from the nearest mailbox. A bank that refuses the deposit and a mail that then takes the stock end the order `mailed` with reason `bankdenied`, so one row tells you why it went by mail; a plain mailbox delivery is just `mailed`.

- The bank may get a few more than ordered: deposits move whole stacks.
- If neither a banker nor a mailbox can be reached, the order ends `cant`.

## Guild bank access

Every bot that joins a guild with at least one real player is moved to the guild's **bot rank** (the lowest by default), so all bots share one rank.

- **Your promotions stay:** promote or demote a bot in the normal guild window and it keeps that rank, also after a restart. A later rank change made in the addon moves every bot.
- **Tab 1 is the bots' tab:** at every world start the server grants the bot rank tab 1 (view and deposit, and the largest daily withdrawal allowance the field holds), without lowering a right or a positive limit you already set on that rank. The guild bank keeps its tab settings in memory from startup, so this shows from the next server restart (after the first update: the second restart). Until then the order header can already show tab 1 open because it reads the stored settings, while the bank itself still mails the delivery. The server reopens it at every start, so do not keep valuables in tab 1.
- **More tabs:** open any other tab to the bot rank in the guild bank window to let the bots use it too, for deposits and for an order's missing reagents.
- **Same rules as players:** the tab's permissions belong to the bot rank itself. The guild master always has full bank rights; other ranks keep whatever you set for them, so open the tab to those ranks too if their members should use it.
- **Guild gold:** orders with a `gold=` cap draw gold from the guild bank when [`AiPlayerbot.GuildOrderBankGold`](../server/settings/guild-orders.md#aiplayerbotguildorderbankgold) is on, the bot rank has the withdraw-gold right, and the order's giver had that right when giving it and still holds it. Auction purchases spend it before the bot's own gold; unspent gold is repaid at the next banker visit.

The addon shows the bot rank and the tabs it can reach in the order window's header. The header turns red when a bank tab is closed to the bots; open it (or pick a higher rank) before giving orders that need the bank. Guilds without an unlocked bank show no tabs.

The switch is [`TortoiseBots.World.GuildOrderBotRank`](../server/settings/guild-orders.md#tortoisebotsworldguildorderbotrank); with it off, every rank is left alone.

## Who may give orders

You must be a real player in the bot's guild, and your guild rank must be allowed to edit officer notes (set in the normal guild rank settings). Anyone else gets an error. Notes are only the permission check: orders are given in the addon, and anything written in officer notes is ignored.

## Known limitations

- A farm order works only nodes or water the bot can already see; move the bot near the herbs, ore or fishing spot first.
- A bot standing somewhere with no route to a banker or mailbox gives up that step; move it somewhere it can travel from.
- A shop or auction trip can still take the bot on a long walk.
- If a bot reports `bankdenied` even though the tab looks open, check the bot rank shown in the order header and the tab's daily withdrawal allowance for that rank. A refusal keeps the bank off that order for ten minutes; after that it tries once more, and a tab you open is picked up without a restart.
