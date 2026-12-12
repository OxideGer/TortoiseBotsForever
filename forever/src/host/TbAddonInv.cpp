// The `inv`/`inventory` and `item` addon verbs (TBF #134 pieces P134-A/P134-B):
// TB's `.bot inv` snapshot (TortoiseBots/commands/Inventory.cpp:158-228) and
// `.bot item <bot> equip|unequip|give` server-side moves (:353-600) over the
// TBM channel, with TB's TBM:INV_* and ACTION_ACK/ERR lines (BotPanel.lua).
// Permission is the player tier Owner per target bot
// (host/player/TbPlayerAuthPure.h, COMMON-134: Owner for moves on own bots,
// GM all). `give` moves the item into the owner's bags directly while no
// trade window is involved: TB's give goes through the trade window
// (Inventory.cpp:560-600, "pending" reply, addon retries on TRADE_SHOW),
// which headless bots cannot see; the direct move is Forever's acceptance
// path and i-trade owns the real trade window (`item <bot> trade`).
#include "runtime/ClaimLifecycle.h"
#include "host/TbCoreGlue.h"
#include "host/TbBackpackSlots.h"
#include "host/TbAddonInv.h"
#include "host/TbAddonInvPure.h"

#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1

#include "host/TbAddonChannel.h"
#include "host/TbAddonTrade.h"
#include "host/TbHostTown.h"
#include "DB2Stores.h"
#include "GameObject.h"
#include "Mail.h"
#include "MailPackets.h"
#include "SpellPackets.h"
#include "SpellMgr.h"
#include "SpellInfo.h"
#include "TradeData.h"
#include "TradePackets.h"
#include <ctime>
#include <set>
#include "host/TbHostBank.h"
#include "host/TbHostGuildOrders.h"
#include "runtime/HireLifecycle.h"
#include "playerbot/strategy/actions/ServiceNpcsInReach.h"
#include "playerbot/strategy/actions/LootRollAction.h"
#include "Config.h"
#include "Creature.h"
#include "ObjectMgr.h"
#include "Util.h"
#include "host/cmd/TbCmdBinding.h"
#include "host/player/TbPlayerAuthPure.h"
#include "host/run/TbRunHooks.h"
#include "TbBotMgr.h"
#include "runtime/PlayerbotAIStorage.h"
#include "playerbot/PlayerbotAI.h"
#include "playerbot/strategy/AiObjectContext.h"
#include "playerbot/strategy/Value.h"
#include "playerbot/strategy/actions/EquipAction.h"
#include "playerbot/strategy/values/ItemUsageValue.h"

#include "Bag.h"
#include "BattlenetAccountMgr.h"
#include "CharacterCache.h"
#include "Group.h"
#include "Item.h"
#include "ItemTemplate.h"
#include "ObjectAccessor.h"
#include "Player.h"
#include "RBAC.h"
#include "WorldSession.h"

#include <cstdint>
#include <string>
#include <string_view>

namespace TortoiseBots
{
namespace inv
{
namespace
{
std::uint32_t InvBnet(Player* requester)
{
    WorldSession* session = requester ? requester->GetSession() : nullptr;
    if (!session)
        return 0;
    std::uint32_t const bnet = session->GetBattlenetAccountId();
    if (!bnet || Battlenet::AccountMgr::GetIdByGameAccount(session->GetAccountId()) != bnet)
        return 0;
    return bnet;
}

player::BotFacts InvFacts(Player* requester, Player* bot, std::uint32_t bnet)
{
    player::BotFacts facts;
    if (!bot)
        return facts;
    ObjectGuid const guid = bot->GetGUID();
    facts.isBot = BotMgr::Instance().IsBot(guid);
    std::uint32_t const gameAccount = sCharacterCache->GetCharacterAccountIdByGuid(guid);
    if (bnet && gameAccount && Battlenet::AccountMgr::GetIdByGameAccount(gameAccount) == bnet)
        facts.account = bnet;
    facts.master = BotMgr::Instance().MasterOf(guid).GetCounter();
    facts.commandedByCaller = requester && cmd::IsCommandedBy(requester, bot);
    if (Group* group = bot->GetGroup())
    {
        ObjectGuid const leader = group->GetLeaderGUID();
        facts.groupLeader = leader.GetCounter();
        facts.leaderIsBot = BotMgr::Instance().IsBot(leader);
    }
    facts.inRun = run::BotInRunningRun(bot);
    facts.guildControl = ClaimLifecycle::Instance().MayControl(std::uint32_t(bot->GetGUID().GetCounter()), requester);
    return facts;
}

bool OwnerAllowed(player::Caller const& caller, std::uint32_t bnet, Player* requester, Player* bot)
{
    return bot && bot != requester && bot->IsInWorld() &&
        player::Decide(caller, InvFacts(requester, bot, bnet), player::Tier::Owner) ==
            player::Verdict::Allowed;
}

std::string LowerName(std::string_view name)
{
    std::string out;
    for (char c : name)
        out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    return out;
}

PlayerbotAI* AiOf(Player* bot)
{
    return bot ? PlayerbotAIStorage::Instance().GetAI(bot) : nullptr;
}

Player* FindOwnedBot(Player* requester, std::string const& wanted)
{
    if (!requester)
        return nullptr;
    player::Caller caller;
    caller.gm = requester->GetSession() && requester->GetSession()->HasPermission(rbac::RBAC_PERM_COMMAND_GM);
    caller.account = InvBnet(requester);
    caller.guid = requester->GetGUID().GetCounter();
    for (ObjectGuid const& guid : BotMgr::Instance().BotGuids())
    {
        Player* bot = ObjectAccessor::FindPlayer(guid);
        if (!bot || LowerName(bot->GetName()) != wanted)
            continue;
        if (!OwnerAllowed(caller, caller.account, requester, bot))
            continue;
        return bot;
    }
    return nullptr;
}

// TB's InventoryItemFlags (Inventory.cpp:130-156): e/u/b from the live item.
std::string LiveFlags(PlayerbotAI* ai, Player* bot, Player* requester, Item* item)
{
    bool equippable = false;
    bool upgrade = false;
    ItemTemplate const* proto = item ? item->GetTemplate() : nullptr;
    if (proto && proto->GetInventoryType() != INVTYPE_NON_EQUIP && bot->CanUseItem(proto) == EQUIP_ERR_OK)
    {
        equippable = true;
        if (ai && ai->GetAiObjectContext())
        {
            ai::Value<ai::ItemUsage>* value = ai->GetAiObjectContext()->GetValue<ai::ItemUsage>(
                "item usage", ai::ItemQualifier(item).GetQualifier());
            upgrade = value && value->Get() == ai::ItemUsage::ITEM_USAGE_EQUIP;
        }
    }
    return InvFlags(equippable, upgrade, item && !item->CanBeTraded(false, true));
}
} // namespace

static void SendSnapshot(Player* requester, Player* bot, bool withGuid)
{
    if (!requester || !bot)
        return;
    PlayerbotAI* ai = AiOf(bot);
    std::string const name = addon::Safe(bot->GetName());
    addon::Send(requester, FormatInvBegin(name, bot->GetMoney()));
    for (uint8 slot = EQUIPMENT_SLOT_START; slot < EQUIPMENT_SLOT_END; ++slot)
    {
        Item* item = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot);
        if (!item)
            continue;
        addon::Send(requester,
            FormatInvEq(slot, item->GetEntry(), std::uint32_t(item->m_itemData->Durability),
                std::uint32_t(item->m_itemData->MaxDurability)));
    }
    for (uint8 bagSlot = INVENTORY_SLOT_BAG_START; bagSlot < INVENTORY_SLOT_BAG_END; ++bagSlot)
    {
        Item* bagItem = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, bagSlot);
        Bag* bag = bagItem ? bagItem->ToBag() : nullptr;
        if (!bag)
            continue;
        addon::Send(requester, FormatInvEqBag(bagSlot, bag->GetEntry(), bag->GetBagSize()));
    }
    std::uint32_t free = 0;
    std::uint32_t total = 0;
    auto emit = [&](std::uint32_t bag, std::uint32_t slot, Item* item)
    {
        ++total;
        if (!item)
        {
            ++free;
            return;
        }
        std::string line = FormatInvItem(bag, slot, item->GetEntry(), item->GetCount(), LiveFlags(ai, bot, requester, item));
        if (withGuid)
            line += "|" + std::to_string(item->GetGUID().GetCounter());
        addon::Send(requester, line);
    };
    for (uint8 slot = INVENTORY_SLOT_ITEM_START; slot < TortoiseBots::BackpackSlotEnd(bot); ++slot)
        emit(INVENTORY_SLOT_BAG_0, slot, bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot));
    for (uint8 bagSlot = INVENTORY_SLOT_BAG_START; bagSlot < INVENTORY_SLOT_BAG_END; ++bagSlot)
    {
        Item* bagItem = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, bagSlot);
        Bag* bag = bagItem ? bagItem->ToBag() : nullptr;
        if (!bag)
            continue;
        for (std::uint32_t slot = 0; slot < bag->GetBagSize(); ++slot)
            emit(bagSlot, slot, bag->GetItemByPos(slot));
    }
    addon::Send(requester, FormatInvEnd(name, free, total));
}

void SendInventorySnapshot(Player* requester, Player* bot)
{
    SendSnapshot(requester, bot, false);
}

void HandleInvVerb(Player* requester, std::string_view args)
{
    InvRequest parsed = ParseInvRequest(args);
    if (!parsed.ok)
    {
        addon::Err(requester, "inv", parsed.error, parsed.message);
        return;
    }
    Player* bot = FindOwnedBot(requester, parsed.bot);
    if (!bot)
    {
        addon::Err(requester, "inv", "no-bot", "Unknown or uncontrollable bot name.");
        return;
    }
    SendInventorySnapshot(requester, bot);
}

void HandleItemVerb(Player* requester, std::string_view args)
{
    ItemRequest parsed = ParseItemRequest(args);
    if (!parsed.ok)
    {
        addon::Err(requester, parsed.intent, parsed.error, parsed.message);
        return;
    }
    if (!requester)
        return;
    // `trade` is the trade-window piece's (i-trade): it re-resolves the bot by
    // live name and drives the real window. A false return means it declined
    // (lost session), so the verb still answers.
    if (parsed.op == ItemRequest::Op::Trade)
    {
        Player* bot = FindOwnedBot(requester, parsed.bot);
        if (!bot)
        {
            addon::Err(requester, parsed.intent, "no-bot", "Unknown or uncontrollable bot name.");
            return;
        }
        if (!trade::HandleItemTrade(requester, bot->GetName()))
            addon::Err(requester, parsed.intent, "unsupported", "Trade is not available right now.");
        return;
    }
    Player* bot = FindOwnedBot(requester, parsed.bot);
    if (!bot)
    {
        addon::Err(requester, parsed.intent, "no-bot", "Unknown or uncontrollable bot name.");
        return;
    }
    PlayerbotAI* ai = AiOf(bot);
    if (!ai)
    {
        addon::Err(requester, parsed.intent, "no-bot", "Unknown or uncontrollable bot name.");
        return;
    }
    if (!bot->IsAlive())
    {
        addon::Err(requester, parsed.intent, "dead", "The bot must be alive.");
        return;
    }
    std::string const scope = ItemScope(addon::Safe(bot->GetName()));

    std::uint8_t const bag = static_cast<std::uint8_t>(parsed.bag);
    std::uint8_t const slot = static_cast<std::uint8_t>(parsed.slot);
    bool const equipped = Player::IsEquipmentPos(bag, slot);
    if (!equipped && !Player::IsInventoryPos(bag, slot))
    {
        addon::Err(requester, parsed.intent, "invalid", "Only carried items can be ordered.");
        return;
    }
    Item* item = bot->GetItemByPos(bag, slot);
    if (!item)
    {
        addon::Err(requester, parsed.intent, "no-item", "That item is no longer there; refresh the bag view.");
        SendInventorySnapshot(requester, bot);
        return;
    }
    std::uint32_t const itemId = item->GetEntry();

    if (parsed.op == ItemRequest::Op::Equip)
    {
        ItemTemplate const* proto = item->GetTemplate();
        if (parsed.hasTargetSlot)
        {
            std::uint8_t const targetSlot = parsed.targetSlot;
            std::string_view slotErr;
            std::uint32_t const invType = proto ? proto->GetInventoryType() : INVTYPE_NON_EQUIP;
            if (!ValidateEquipTargetSlot(invType, targetSlot, bot->CanDualWield(), slotErr))
            {
                addon::Err(requester, parsed.intent, "cannot-equip", std::string(slotErr));
                return;
            }
            std::uint16_t dest = 0;
            if (bot->CanEquipItem(targetSlot, dest, item, true) != EQUIP_ERR_OK || (dest & 0xFF) != targetSlot)
            {
                addon::Err(requester, parsed.intent, "cannot-equip", "The bot cannot equip this item there.");
                return;
            }
            bot->SwapItem(item->GetPos(), (std::uint16_t(INVENTORY_SLOT_BAG_0) << 8) | targetSlot);
            if (bot->GetItemByPos(INVENTORY_SLOT_BAG_0, targetSlot) != item)
                addon::Err(requester, parsed.intent, "failed", "The equip was refused (combat, level, or skill).");
            else
            {
                ai::EquipAction::PinPlayerEquippedItemIfClaimed(ai, requester, item);
                addon::Ack(requester, parsed.intent, scope, 1, std::to_string(itemId));
            }
            SendInventorySnapshot(requester, bot);
            return;
        }
        if (equipped || !proto || proto->GetInventoryType() == INVTYPE_NON_EQUIP ||
            bot->CanUseItem(proto) != EQUIP_ERR_OK)
        {
            addon::Err(requester, parsed.intent, "cannot-equip", "The bot cannot equip this item.");
            return;
        }
        ai::EquipAction::EquipItem(ai, requester, item, true);
        bool const done = proto->GetInventoryType() == INVTYPE_AMMO
            ? bot->GetAmmoId() == itemId
            : item->GetBagSlot() == INVENTORY_SLOT_BAG_0 && item->GetSlot() < INVENTORY_SLOT_ITEM_START;
        if (!done)
            addon::Err(requester, parsed.intent, "failed", "The equip was refused (combat, level, or skill).");
        else
        {
            ai::EquipAction::PinPlayerEquippedItemIfClaimed(ai, requester, item);
            addon::Ack(requester, parsed.intent, scope, 1, std::to_string(itemId));
        }
        SendInventorySnapshot(requester, bot);
        return;
    }

    if (parsed.op == ItemRequest::Op::Unequip)
    {
        if (!equipped)
        {
            addon::Err(requester, parsed.intent, "not-equipped", "That item is not equipped.");
            return;
        }
        std::uint16_t const pos = item->GetPos();
        if (bot->CanUnequipItem(pos, false) != EQUIP_ERR_OK)
        {
            addon::Err(requester, parsed.intent, "failed", "The item cannot be removed right now.");
            SendInventorySnapshot(requester, bot);
            return;
        }
        ItemPosCountVec dest;
        if (bot->CanStoreItem(NULL_BAG, NULL_SLOT, dest, item, false) != EQUIP_ERR_OK)
        {
            addon::Err(requester, parsed.intent, "failed", "No free bag space for it.");
            SendInventorySnapshot(requester, bot);
            return;
        }
        bot->RemoveItem(bag, slot, true);
        bot->StoreItem(dest, item, true);
        if (bot->GetItemByPos(bag, slot) == item)
            addon::Err(requester, parsed.intent, "failed", "The item cannot be removed right now.");
        else
        {
            if (ai && ai->GetAiObjectContext())
            {
                ai::Value<ai::ItemUsage>* value = ai->GetAiObjectContext()->GetValue<ai::ItemUsage>(
                    "item usage", ai::ItemQualifier(item).GetQualifier());
                if (value)
                    value->Reset();
            }
            addon::Ack(requester, parsed.intent, scope, 1, std::to_string(itemId));
        }
        SendInventorySnapshot(requester, bot);
        return;
    }

    if (equipped)
    {
        addon::Err(requester, parsed.intent, "equipped", "Unequip the item first.");
        return;
    }
    // TB's give rides an open trade window (i-trade answers there, no snapshot:
    // nothing moved yet). With no window open the direct move below is the path.
    if (bot->GetTrader() == requester)
    {
        trade::PlaceItemInOpenTrade(requester, bot, item, bag, slot);
        return;
    }
    if (item->IsInTrade())
    {
        addon::Err(requester, parsed.intent, "busy", "That item is in a trade window.");
        return;
    }
    if (!item->CanBeTraded(false, true))
    {
        addon::Err(requester, parsed.intent, "no-trade", "This item cannot be traded (soulbound or quest item).");
        return;
    }
    ItemPosCountVec dest;
    if (requester->CanStoreItem(NULL_BAG, NULL_SLOT, dest, item, false) != EQUIP_ERR_OK)
    {
        addon::Err(requester, parsed.intent, "failed", "You have no bag space for it.");
        return;
    }
    // An item leaving one inventory for another must exit with
    // MoveItemFromInventory and enter with MoveItemToInventory (the core's
    // own trade: TradeHandler.cpp:505,509 then :154,174). RemoveItem alone
    // leaves the item queued on the bot and in the world, so the bot's next
    // save reports it at the owner's slot and the delete lands in-world.
    // `in_characterInventoryDB` is true: SetState keeps a never-saved (NEW)
    // item NEW and flips a saved one to CHANGED, both queueing on the owner.
    ObjectGuid const movedGuid = item->GetGUID();
    bot->MoveItemFromInventory(bag, slot, true);
    requester->MoveItemToInventory(dest, item, true, true);
    // A merge into an equal stack on the requester deletes `item`
    // (Item.cpp SetState), so only the guid is touched from here on.
    if (bot->GetItemByGuid(movedGuid))
    {
        addon::Err(requester, parsed.intent, "failed", "The give was refused.");
        SendInventorySnapshot(requester, bot);
        return;
    }
    bot->SaveToDB();
    requester->SaveToDB();
    addon::Ack(requester, parsed.intent, scope, 1, std::to_string(itemId));
    SendInventorySnapshot(requester, bot);
}

// For callers with an already authenticated requester, including every
// secondary bot considered by a camp supply plan.
static bool RemoteOwned(Player* requester, Player* bot)
{
    if (!bot || !bot->GetSession() || bot == requester || !bot->IsInWorld())
        return false;
    ObjectGuid const guid = bot->GetGUID();
    if (!BotMgr::Instance().IsBot(guid) || BotMgr::Instance().LogoutRequested(guid) ||
        HireLifecycle::Instance().HireEnded(guid))
        return false;
    ObjectGuid const owner = requester->GetGUID();
    ObjectGuid const master = BotMgr::Instance().MasterOf(guid);
    bool const hired = HireLifecycle::Instance().IsHired(guid);
    uint32 const account = sCharacterCache->GetCharacterAccountIdByGuid(guid);
    uint32 const bnet = hired ? 0 : InvBnet(requester);
    bool const ownAccount = account && (account == requester->GetSession()->GetAccountId() ||
        (bnet && Battlenet::AccountMgr::GetIdByGameAccount(account) == bnet));
    bool const otherMaster = !master.IsEmpty() && master != owner;
    bool const ownHire = HireLifecycle::Instance().GetMaster(guid) == owner && !otherMaster &&
        !HireLifecycle::Instance().IsDismissalPending(guid);
    return CanManageRemote(hired, ownHire, ownAccount, otherMaster);
}

static bool RemoteBusy(Player* bot)
{
    return !bot->IsAlive() || bot->IsInCombat() || bot->IsBeingTeleported() || bot->IsInFlight() ||
        bot->GetTradeData() || run::BotInRunningRun(bot);
}

static Player* RemoteTarget(Player* requester, std::string name, std::string_view verb, bool write)
{
    if (!requester || !requester->IsInWorld() || !requester->GetSession() || requester->GetSession()->IsBot() ||
        BotMgr::Instance().IsBot(requester->GetGUID()))
        return nullptr;
    if (!sConfigMgr->GetBoolDefault("TortoiseBots.Remote.Enable", false))
    {
        addon::Err(requester, verb, "disabled", "Remote management is disabled.");
        return nullptr;
    }
    if (name.empty() || !normalizePlayerName(name))
    {
        addon::Err(requester, verb, "invalid", verb == "prep" ? "Usage: prep <bot> [repair]" :
            verb == "remote" ? "Usage: remote <bot> mail|supply|camp|equip" :
            verb == "bank" ? "Usage: bank <bot> [deposit|withdraw <guid> <bag> <slot>]" :
            "Usage: bag <bot> [move|split|merge <guid> <bag> <slot> <newBag> <newSlot> [count|targetGuid]]");
        return nullptr;
    }
    ObjectGuid const guid = sCharacterCache->GetCharacterGuidByName(name);
    Player* bot = guid.IsEmpty() ? nullptr : BotMgr::Instance().FindBot(guid);
    if (!RemoteOwned(requester, bot))
    {
        addon::Err(requester, verb, "no-bot", "Choose an online hire or alt of your own.");
        return nullptr;
    }
    if (write && RemoteBusy(bot))
    {
        addon::Err(requester, verb, "busy", "The bot cannot do that right now.");
        return nullptr;
    }
    return bot;
}

static bool CarriedSlot(Player* bot, uint16 pos)
{
    uint8 const bag = uint8(pos >> 8), slot = uint8(pos & 255);
    return bot->IsValidPos(pos, true) && ((bag == INVENTORY_SLOT_BAG_0 &&
        slot >= INVENTORY_SLOT_ITEM_START && slot < BackpackSlotEnd(bot)) ||
        (bag >= INVENTORY_SLOT_BAG_START && bag < INVENTORY_SLOT_BAG_END));
}

static bool CharacterBankSlot(Player* bot, uint16 pos)
{
    uint8 const bag = uint8(pos >> 8);
    return bag >= BANK_SLOT_BAG_START && bag < BANK_SLOT_BAG_END && bot->IsValidPos(pos, true);
}

static bool CurrentItem(Player* bot, Item* item, uint64 guid)
{
    return item && item->GetGUID().GetCounter() == guid && item->GetOwnerGUID() == bot->GetGUID() &&
        !item->IsInTrade() && bot->GetLootGUID() != item->GetGUID();
}

static void HandleBag(Player* requester, std::string_view args)
{
    BagRequest const req = ParseBag(args);
    Player* bot = RemoteTarget(requester, req.bot, "bag", req.guid != 0);
    if (!bot)
        return;
    if (!req.guid)
    {
        SendSnapshot(requester, bot, true);
        return;
    }
    uint16 const src = uint16((req.fromBag << 8) | req.fromSlot);
    uint16 const dst = uint16((req.toBag << 8) | req.toSlot);
    Item* item = CarriedSlot(bot, src) ? bot->GetItemByPos(src) : nullptr;
    if (!CurrentItem(bot, item, req.guid) || req.count >= item->GetCount() || !CarriedSlot(bot, dst))
    {
        addon::Err(requester, "bag", "invalid", "Refresh the item and choose a valid bag slot.");
        return;
    }
    Item* target = bot->GetItemByPos(dst);
    uint32 const entry = item->GetEntry();
    uint32 expected = req.count ? req.count : item->GetCount();
    if (req.targetGuid)
    {
        // SwapItem falls back to swapping two stacks if the merge is impossible.
        // Require a complete one-slot merge before giving the core that request.
        ItemPosCountVec plan;
        if (!CurrentItem(bot, target, req.targetGuid) || target->GetEntry() != entry ||
            !FitsMerge(item->GetCount(), target->GetCount(), target->GetMaxStackCount()) ||
            bot->CanStoreItem(uint8(req.toBag), uint8(req.toSlot), plan, item, false) != EQUIP_ERR_OK ||
            plan.size() != 1 || plan.front().pos != dst || plan.front().count != item->GetCount())
        {
            addon::Err(requester, "bag", "invalid", "Choose two matching stacks that fit in one slot.");
            return;
        }
        expected += target->GetCount();
    }
    else if (target)
    {
        addon::Err(requester, "bag", "occupied", "Choose an empty bag slot.");
        return;
    }
    if (req.count)
        bot->SplitItem(src, dst, req.count);
    else
        bot->SwapItem(src, dst);
    Item* moved = bot->GetItemByPos(dst);
    if (!moved || moved->GetEntry() != entry || moved->GetCount() != expected ||
        (!req.count && (bot->GetItemByPos(src) || moved->GetGUID().GetCounter() != (req.targetGuid ? req.targetGuid : req.guid))))
    {
        addon::Err(requester, "bag", "failed", "The move was refused.");
        return;
    }
    bot->SaveToDB();
    addon::Ack(requester, "bag", ItemScope(addon::Safe(bot->GetName())), 1, std::to_string(entry));
    SendSnapshot(requester, bot, true);
}

static void SendBank(Player* requester, Player* bot)
{
    std::string const name = addon::Safe(bot->GetName());
    addon::Send(requester, "TBM:BANK_BEGIN|" + name);
    uint32 free = 0, total = 0;
    for (uint8 bag = BANK_SLOT_BAG_START; bag < BANK_SLOT_BAG_END; ++bag)
    {
        Bag* tab = bot->GetBagByPos(bag);
        if (!tab)
            continue;
        total += tab->GetBagSize();
        for (uint32 slot = 0; slot < tab->GetBagSize(); ++slot)
        {
            if (Item* item = tab->GetItemByPos(slot))
                addon::Send(requester, BankItemLine(bag, slot, item->GetEntry(), item->GetCount(), item->GetGUID().GetCounter()));
            else
                ++free;
        }
    }
    addon::Send(requester, "TBM:BANK_END|" + name + "|" + std::to_string(free) + "|" + std::to_string(total));
}

static void HandleBank(Player* requester, std::string_view args)
{
    BankRequest const req = ParseBank(args);
    Player* bot = RemoteTarget(requester, req.bot, "bank", true);
    if (!bot)
        return;
    Creature* banker = nullptr;
    for (Creature* candidate : ai::ServiceCreaturesInReach(bot))
    {
        banker = tbhost::town::NpcIfCanInteract(bot, candidate->GetGUID(), UNIT_NPC_FLAG_BANKER);
        if (banker)
            break;
    }
    if (!banker)
    {
        addon::Err(requester, "bank", "no-banker", "The bot needs a banker within reach.");
        return;
    }
    if (!req.guid)
    {
        SendBank(requester, bot);
        return;
    }
    uint16 const src = uint16((req.bag << 8) | req.slot);
    bool const valid = req.deposit ? CarriedSlot(bot, src) : CharacterBankSlot(bot, src);
    Item* item = valid ? bot->GetItemByPos(src) : nullptr;
    if (!CurrentItem(bot, item, req.guid))
    {
        addon::Err(requester, "bank", "invalid", "Refresh the item and try again.");
        return;
    }
    uint32 const entry = item->GetEntry(), count = item->GetCount();
    if (req.deposit && tbhost::guild_orders::IsItemReservedForOrder(bot, entry))
    {
        addon::Err(requester, "bank", "reserved", "A guild order needs this item.");
        return;
    }
    if (req.deposit && !tbhost::bank::EnsureCharacterBankTab(bot, banker))
    {
        addon::Err(requester, "bank", "no-tab", "No character bank tab is available.");
        return;
    }
    ItemPosCountVec dest;
    InventoryResult const result = req.deposit ? bot->CanBankItem(NULL_BAG, NULL_SLOT, dest, item, false) :
        bot->CanStoreItem(NULL_BAG, NULL_SLOT, dest, item, false);
    if (result != EQUIP_ERR_OK || dest.empty() || !std::all_of(dest.begin(), dest.end(), [&](ItemPosCount const& part)
        { return req.deposit ? CharacterBankSlot(bot, part.pos) : CarriedSlot(bot, part.pos); }))
    {
        addon::Err(requester, "bank", "no-room", "No suitable space for this stack.");
        return;
    }
    // The core may consume the source object while merging into an existing stack.
    bot->RemoveItem(uint8(req.bag), uint8(req.slot), true);
    if (req.deposit)
    {
        bot->ItemRemovedQuestCheck(entry, count);
        bot->BankItem(dest, item, true);
    }
    else
    {
        bot->StoreItem(dest, item, true);
        bot->ItemAddedQuestCheck(entry, count);
    }
    bot->SaveToDB();
    addon::Ack(requester, "bank", ItemScope(addon::Safe(bot->GetName())), count, std::to_string(entry));
    SendBank(requester, bot);
    SendSnapshot(requester, bot, true);
}

static void HandlePrep(Player* requester, std::string_view args)
{
    PrepRequest const request = ParsePrep(args);
    Player* bot = RemoteTarget(requester, request.bot, "prep", request.repair);
    if (!bot)
        return;
    uint32 spent = 0;
    if (request.repair)
    {
        Creature* vendor = nullptr;
        for (Creature* candidate : ai::ServiceCreaturesInReach(bot))
        {
            vendor = tbhost::town::NpcIfCanInteract(bot, candidate->GetGUID(), UNIT_NPC_FLAG_REPAIR);
            if (vendor)
                break;
        }
        if (!vendor)
        {
            addon::Err(requester, "prep", "no-repair", "The bot needs a repair vendor within reach.");
            return;
        }
        spent = tbhost::town::RepairAll(bot, vendor, bot->GetReputationPriceDiscount(vendor));
    }
    uint32 worst = 100;
    for (uint8 slot = EQUIPMENT_SLOT_START; slot < EQUIPMENT_SLOT_END; ++slot)
    {
        Item* item = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot);
        if (!item || !*item->m_itemData->MaxDurability)
            continue;
        uint32 const pct = 100u * *item->m_itemData->Durability / *item->m_itemData->MaxDurability;
        if (pct < worst)
            worst = pct;
    }
    Supplies supplies;
    bot->ForEachItem(ItemSearchLocation::Inventory, [&](Item* item)
    {
        ItemTemplate const* proto = item->GetTemplate();
        if (proto && CarriedSlot(bot, item->GetPos()))
        {
            uint32 const count = item->GetCount();
            if (ai::ItemUsageValue::IsHpFoodOrDrink(proto)) supplies.food += count;
            if (ai::ItemUsageValue::IsManaFoodOrDrink(proto)) supplies.drink += count;
            if (ai::ItemUsageValue::IsBandage(proto)) supplies.bandages += count;
            if (ai::ItemUsageValue::IsHealingPotion(proto)) supplies.healing += count;
            if (ai::ItemUsageValue::IsManaPotion(proto)) supplies.mana += count;
        }
        return ItemSearchCallbackResult::Continue;
    });
    std::string const name = addon::Safe(bot->GetName());
    addon::Send(requester, supplies.Line(name));
    addon::Send(requester, PrepLine(name, worst, ai::FreePlainBagSlots(bot), spent));
}

#include "host/TbAddonRemote.inl"

void RegisterAddonVerbsInv()
{
    addon::RegisterVerb("remote", &HandleRemote);
    addon::RegisterVerb("prep", &HandlePrep);
    addon::RegisterVerb("bag", &HandleBag);
    addon::RegisterVerb("bank", &HandleBank);
    addon::RegisterVerb("inv", &HandleInvVerb);
    addon::RegisterVerb("inventory", &HandleInvVerb);
    addon::RegisterVerb("item", &HandleItemVerb);
    // BotPanel shows the bag button once the server answers with this.
    addon::AdvertiseCap("inventory");
}

} // namespace inv
} // namespace TortoiseBots

#else // no engine: the verbs are unknown and the channel answers it so

void TortoiseBots::inv::RegisterAddonVerbsInv()
{
}

void TortoiseBots::inv::SendInventorySnapshot(Player*, Player*)
{
}

void TortoiseBots::inv::HandleItemVerb(Player*, std::string_view)
{
}

#endif
