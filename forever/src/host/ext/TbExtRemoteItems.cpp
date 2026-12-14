// `prep` (supplies, durability, repair at a vendor), `bag` (move, split, merge) and `bank` (deposit, withdraw).
#include "host/ext/TbExtRemote.h"

#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1

#include "host/TbAddonInvPure.h"
#include "host/TbHostBank.h"
#include "host/TbHostGuildOrders.h"
#include "host/TbHostTown.h"

#include "DB2Structure.h"
#include "SpellInfo.h"
#include "SpellMgr.h"

#include <algorithm>

namespace TortoiseBots::ext::remote
{
namespace
{
// ---- prep ----

struct Stock
{
    std::uint32_t food = 0, drink = 0, bandages = 0, healing = 0, mana = 0;
};

// Only what the bot can use now counts: a potion above its level does not prepare it.
void Count(Player* bot, Item const* item, Stock& stock)
{
    ItemTemplate const* proto = item->GetTemplate();
    if (!proto || proto->GetClass() != ITEM_CLASS_CONSUMABLE || bot->CanUseItem(proto) != EQUIP_ERR_OK)
        return;
    for (ItemEffectEntry const* effect : proto->Effects)
    {
        SpellInfo const* spell = effect && effect->TriggerType == ITEM_SPELLTRIGGER_ON_USE && effect->SpellID > 0
            ? sSpellMgr->GetSpellInfo(std::uint32_t(effect->SpellID), DIFFICULTY_NONE) : nullptr;
        if (!spell)
            continue;
        SpellSpecificType const kind = spell->GetSpellSpecific();
        bool const food = kind == SPELL_SPECIFIC_FOOD || kind == SPELL_SPECIFIC_FOOD_AND_DRINK;
        bool const drink = kind == SPELL_SPECIFIC_DRINK || kind == SPELL_SPECIFIC_FOOD_AND_DRINK;
        bool const bandage = proto->GetSubClass() == ITEM_SUBCLASS_BANDAGE || spell->Mechanic == MECHANIC_BANDAGE;
        bool heals = false, restores = false;
        if (!food && !drink && !bandage)
            for (SpellEffectInfo const& part : spell->GetEffects())
            {
                heals = heals || part.IsEffect(SPELL_EFFECT_HEAL);
                restores = restores || (part.IsEffect(SPELL_EFFECT_ENERGIZE) && part.MiscValue == POWER_MANA);
            }
        std::uint32_t const count = item->GetCount();
        stock.food += food ? count : 0;
        stock.drink += drink ? count : 0;
        stock.bandages += bandage && !food && !drink ? count : 0;
        stock.healing += heals ? count : 0;
        stock.mana += restores ? count : 0;
        if (food || drink || bandage || heals || restores)
            return;
    }
}

// What the core's repair-all covers: worn pieces, the bags themselves and everything in them.
std::uint64_t RepairCost(Player* bot, float discount)
{
    std::uint64_t cost = 0;
    for (std::uint8_t slot = EQUIPMENT_SLOT_START; slot < INVENTORY_SLOT_ITEM_START; ++slot)
        if (Item* item = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot))
            cost += item->CalculateDurabilityRepairCost(discount);
    ForEachBagSlot(bot, [&](Item* item) { cost += item ? item->CalculateDurabilityRepairCost(discount) : 0; });
    return cost;
}

std::uint32_t LowestDurability(Player* bot)
{
    std::uint32_t lowest = 100;
    for (std::uint8_t slot = EQUIPMENT_SLOT_START; slot < EQUIPMENT_SLOT_END; ++slot)
        if (Item* item = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot))
            if (std::uint32_t const max = *item->m_itemData->MaxDurability)
                lowest = std::min<std::uint32_t>(lowest, std::uint32_t(*item->m_itemData->Durability) * 100 / max);
    return lowest;
}

void SendPrep(Request const& r, std::uint64_t cost)
{
    Stock stock;
    std::uint32_t freeSlots = 0;
    ForEachBagSlot(r.bot, [&](Item* item)
    {
        if (item)
            Count(r.bot, item, stock);
        else
            ++freeSlots;
    });
    std::uint32_t const lowest = LowestDurability(r.bot);
    Send(r, SuppliesRow(r.name, stock.food, stock.drink, stock.bandages, stock.healing, stock.mana));
    Send(r, PrepRow(r.name, lowest, freeSlots, cost, PrepReady(r.bot->IsAlive(), lowest, freeSlots)));
}

bool Repair(Request const& r, std::uint64_t& spent)
{
    if (!RequireActive(r))
        return false;
    std::vector<Creature*> const smiths = NpcsInReach(r.bot, UNIT_NPC_FLAG_REPAIR);
    if (smiths.empty())
        return Fail(r, "no-vendor", "No repair vendor is next to the bot.", "Beim Bot steht kein Schmied.");
    float const discount = r.bot->GetReputationPriceDiscount(smiths.front());
    std::uint64_t const cost = RepairCost(r.bot, discount);
    if (!cost)
        return true;
    // The core skips the whole repair without a word when the purse is short.
    if (!r.bot->HasEnoughMoney(cost))
        return Fail(r, "no-money", "The bot cannot pay for the repair.", "Der Bot kann die Reparatur nicht bezahlen.");
    std::uint64_t const before = r.bot->GetMoney();
    r.bot->DurabilityRepairAll(true, discount, false);
    spent = before > r.bot->GetMoney() ? before - r.bot->GetMoney() : 0;
    tbhost::town::LogErrand("remote-repair", r.bot, smiths.front(), before, r.bot->GetMoney());
    return true;
}

// ---- bags ----

void SendBags(Request const& r)
{
    Send(r, inv::FormatInvBegin(r.name, r.bot->GetMoney()));
    for (std::uint8_t slot = INVENTORY_SLOT_BAG_START; slot < INVENTORY_SLOT_BAG_END; ++slot)
        if (Bag* bag = r.bot->GetBagByPos(slot))
            Send(r, inv::FormatInvEqBag(slot, bag->GetEntry(), bag->GetBagSize()));
    std::uint32_t total = 0, freeSlots = 0;
    ForEachBagSlot(r.bot, [&](Item* item)
    {
        ++total;
        if (!item)
        {
            ++freeSlots;
            return;
        }
        ItemTemplate const* proto = item->GetTemplate();
        bool const equippable =
            proto && proto->GetInventoryType() != INVTYPE_NON_EQUIP && r.bot->CanUseItem(proto) == EQUIP_ERR_OK;
        Send(r, BagRow(RefOf(item), item->GetEntry(), item->GetCount(),
            inv::InvFlags(equippable, false, !item->CanBeTraded(false, true))));
    });
    Send(r, inv::FormatInvEnd(r.name, freeSlots, total));
}

bool Rearrange(Request const& r, BagOrder const& order)
{
    if (!RequireActive(r))
        return false;
    if (!InBags(r.bot, order.from.bag, order.from.slot) || !InBags(r.bot, order.to.bag, order.to.slot))
        return Fail(r, "invalid", "Only places in the bot's bags can be used.", "Es gehen nur Orte in den Taschen des Bots.");
    Item* item = RequireItem(r, order.from);
    if (!item)
        return false;

    Item* target = r.bot->GetItemByPos(order.to.bag, order.to.slot);
    bool done = false;
    if (order.op == BagOrder::Op::Merge)
    {
        if (!RequireItem(r, order.to))
            return false;
        // The core would swap two stacks it cannot merge.
        if (target->GetEntry() != item->GetEntry() || target->GetCount() >= target->GetMaxStackCount())
            return Fail(r, "invalid", "Those stacks cannot be merged.", "Diese Stapel passen nicht zusammen.");
        ObjectGuid const kept = target->GetGUID();
        std::uint32_t const before = target->GetCount();
        r.bot->SwapItem(order.from.Pos(), order.to.Pos());
        Item* after = r.bot->GetItemByPos(order.to.bag, order.to.slot);
        done = after && after->GetGUID() == kept && after->GetCount() > before;
    }
    else if (target)
        return Fail(r, "occupied", "The destination is no longer empty. Refresh the view.",
            "Das Ziel ist nicht mehr leer. Aktualisiere die Ansicht.");
    else if (order.op == BagOrder::Op::Split)
    {
        if (order.count >= item->GetCount())
            return Fail(r, "invalid", "Choose a smaller quantity.", "Nimm eine kleinere Menge.");
        r.bot->SplitItem(order.from.Pos(), order.to.Pos(), order.count);
        Item* part = r.bot->GetItemByPos(order.to.bag, order.to.slot);
        done = part && part->GetCount() == order.count;
    }
    else
    {
        ObjectGuid const moved = item->GetGUID();
        r.bot->SwapItem(order.from.Pos(), order.to.Pos());
        Item* after = r.bot->GetItemByPos(order.to.bag, order.to.slot);
        done = after && after->GetGUID() == moved;
    }
    return done ? true : Fail(r, "refused", "The bag refused that item.", "Die Tasche nimmt den Gegenstand nicht an.");
}

// ---- bank ----

bool RequireBanker(Request const& r)
{
    std::vector<Creature*> const bankers = NpcsInReach(r.bot, UNIT_NPC_FLAG_BANKER);
    if (bankers.empty())
        return Fail(r, "no-banker", "No banker is next to the bot.", "Beim Bot steht kein Bankier.");
    if (!tbhost::bank::EnsureCharacterBankTab(r.bot, bankers.front()))
        return Fail(r, "no-tab", "The bot has no bank space.", "Der Bot hat kein Bankfach.");
    return true;
}

void SendBank(Request const& r)
{
    Send(r, Join("BANK_BEGIN", { r.name }));
    std::uint32_t total = 0, freeSlots = 0;
    for (std::uint8_t tab = BANK_SLOT_BAG_START; tab < BANK_SLOT_BAG_END; ++tab)
    {
        Bag* bag = r.bot->GetBagByPos(tab);
        if (!bag)
            continue;
        for (std::uint32_t slot = 0; slot < bag->GetBagSize(); ++slot)
        {
            ++total;
            if (Item* item = bag->GetItemByPos(std::uint8_t(slot)))
                Send(r, BankRow(RefOf(item), item->GetEntry(), item->GetCount()));
            else
                ++freeSlots;
        }
    }
    Send(r, BankEnd(r.name, freeSlots, total));
}

bool Deposit(Request const& r, SlotRef const& at)
{
    if (!InBags(r.bot, at.bag, at.slot))
        return Fail(r, "invalid", "Only items in the bags can be deposited.", "Einlagern geht nur aus den Taschen.");
    Item* item = RequireItem(r, at);
    if (!item)
        return false;
    if (tbhost::guild_orders::IsItemReservedForOrder(r.bot, item->GetEntry()))
        return Fail(r, "reserved", "The bot needs that for a guild order.", "Der Bot braucht das in einem Gildenauftrag.");
    ItemPosCountVec dest;
    if (r.bot->CanBankItem(NULL_BAG, NULL_SLOT, dest, item, false) != EQUIP_ERR_OK)
        return Fail(r, "bank-full", "The bank has no room for it.", "In der Bank ist kein Platz.");
    std::uint32_t const entry = item->GetEntry();
    std::uint32_t const count = item->GetCount();
    r.bot->RemoveItem(at.bag, at.slot, true);
    r.bot->ItemRemovedQuestCheck(entry, count);
    r.bot->BankItem(dest, item, true);
    return true;
}

bool Withdraw(Request const& r, SlotRef const& at)
{
    if (at.bag == INVENTORY_SLOT_BAG_0 || !Player::IsBankPos(at.bag, at.slot))
        return Fail(r, "invalid", "That is not a bank slot.", "Das ist kein Platz in der Bank.");
    Item* item = RequireItem(r, at);
    if (!item)
        return false;
    ItemPosCountVec dest;
    if (r.bot->CanStoreItem(NULL_BAG, NULL_SLOT, dest, item, false) != EQUIP_ERR_OK)
        return Fail(r, "bags-full", "The bags have no room for it.", "In den Taschen ist kein Platz.");
    std::uint32_t const entry = item->GetEntry();
    std::uint32_t const count = item->GetCount();
    r.bot->RemoveItem(at.bag, at.slot, true);
    if (r.bot->StoreItem(dest, item, true))
        r.bot->ItemAddedQuestCheck(entry, count);
    return true;
}
}

void HandlePrep(Request const& r)
{
    if (r.words.empty())
    {
        SendPrep(r, RepairCost(r.bot, 1.0f));
        return;
    }
    if (r.words.size() != 1 || r.words[0] != "repair")
    {
        Fail(r, "usage", "Usage: prep <bot> [repair]", "Aufruf: prep <Bot> [repair]");
        return;
    }
    GuardScope guard(r);
    std::uint64_t spent = 0;
    if (!Admitted(r, guard) || !Repair(r, spent))
        return;
    if (spent)
        guard.Keep();
    SendPrep(r, spent);
}

void HandleBag(Request const& r)
{
    BagOrder const order = ParseBag(r.words);
    if (order.op == BagOrder::Op::List)
    {
        SendBags(r);
        return;
    }
    if (order.op == BagOrder::Op::Invalid)
    {
        Fail(r, "usage", "Usage: bag <bot> [move|split|merge ...]", "Aufruf: bag <Bot> [move|split|merge ...]");
        return;
    }
    GuardScope guard(r);
    if (!Admitted(r, guard) || !Rearrange(r, order))
        return;
    guard.Keep();
    Done(r);
}

void HandleBank(Request const& r)
{
    SlotRef at;
    bool const deposit = !r.words.empty() && r.words[0] == "deposit";
    if (!r.words.empty() && ((!deposit && r.words[0] != "withdraw") || r.words.size() != 4 || !ParseSlotRef(r.words, 1, at)))
    {
        Fail(r, "usage", "Usage: bank <bot> [deposit|withdraw <guid> <bag> <slot>]",
            "Aufruf: bank <Bot> [deposit|withdraw <guid> <Tasche> <Platz>]");
        return;
    }
    if (!RequireActive(r) || !RequireBanker(r))
        return;
    if (r.words.empty())
    {
        SendBank(r);
        return;
    }
    GuardScope guard(r);
    if (!Admitted(r, guard) || !(deposit ? Deposit(r, at) : Withdraw(r, at)))
        return;
    guard.Keep();
    Done(r);
}
}

#endif
