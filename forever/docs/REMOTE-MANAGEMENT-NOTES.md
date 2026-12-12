# Remote management over TBM

The server switch is `TortoiseBots.Remote.Enable`. The default is off.
With it enabled, a human player can manage their own online alts and active hires.
The same eligibility check applies to each companion in a material plan.
Other masters, pending dismissal, logout, and ended hires exclude a bot.
Writes also require the bot to be alive, outside combat and an active dungeon
run, free of trade, and neither flying nor teleporting.

## Requests

| Request | Behaviour |
|---|---|
| `bag <bot>` | Read carried stacks and item GUIDs. Move, split and merge require the original GUID and positions. |
| `bank <bot>` | Read the character bank near a banker. Deposit and withdraw move one full stack. |
| `prep <bot>` | Check durability, space and consumables. Append `repair` for a paid repair at an accessible repair NPC. |
| `remote <bot> mail` | Read delivered gold and attachments at an accessible mailbox. Exclude COD and mail contents. |
| `remote <bot> equip` | List equipment. An enchant request opens trade with the requester and uses the non-traded slot. |
| `remote <bot> camp` | List active camp spells and carried kits. Cast or use a kit at the bot's location. A kit acknowledgement means the use request was queued. |
| `remote <bot> plan <spell> <sets>` | Plan one to three sets of a learned camp spell. Report materials, tools, stock and eligible purchase offers. |
| `remote <bot> route [entry]` | Locate the nearest matching vendor for each provision or learned camp reagent. An optional item ID narrows the search. |
| `remote <bot> supply` | List bundles available for purchase within interaction range. |

Remote lists use `REMOTE_ROW` records with bot, operation, entry, amount and
row-specific data. `REMOTE_END` includes the bot, operation and row count.
Keep item and character GUIDs as strings across the wire. Mutations use
`ACTION_ACK` or `ACTION_ERR`.

## Vendor guidance and confirmation

1. Request `route`. The search is limited to visible, living, non-hostile
   vendors in the bot's phase within 150 yards. The server checks availability,
   vendor conditions and bundle stock. Offers with extended costs are excluded.
2. Read `guide <yards> <north> <east> <map> <x> <y> <vendor name>`.
   Signed offsets are relative to the bot. Negative values mean south or west.
   The map coordinates are in tenths of a percent. Ignore both when map ID
   is zero. Distance is straight-line distance, with no path guarantee.
3. Bring the bot within interaction range and request `supply` again.
   The guide cannot initiate a purchase. It does not move, recall or teleport
   bots, start downtime, sell items or spend money.
4. Show the buyer, bundle quantity and undiscounted price before sending
   a purchase. Cancelling discards the pending action locally. No server job
   exists to cancel. A submitted purchase is synchronous and cannot be undone.
   Refresh after failure instead of retrying automatically.

## Shared supplies

The caster's stock is combined with transferable stock held by eligible
companions currently under the requester's control. Reserved items do not
count. `REMOTE_SOURCE` identifies the holders. `REMOTE_QUOTE` identifies
the first eligible buyer with a vendor in reach, preferring the caster.
The quote covers the shortfall in whole bundles, up to 200 units per request.
The server recomputes eligibility, current stock, price, buyer capacity
and vendor availability before placing the order through the core.
Items stay in the buyer's bags. Use ordinary trade or mail for handover.

## Verification

For a live check, take an eligible bot near a vendor but outside interaction
range. Compare its position, inventory and gold before and after guidance
and cancellation. All three should be unchanged. Approach the vendor, select
a bundle and confirm once. Check the actual inventory increase and discounted
price. Repeat with changed stock, a dismissed helper and an unrelated player's
bot. Each stale or unauthorized request must fail without a second purchase.
