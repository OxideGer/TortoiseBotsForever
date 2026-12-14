// `remote <bot> camp|cast|kit`: the camp spells a bot knows or carries a kit for, placed where the bot stands through the core's own
// casts; `remote <bot> equip|enchant`: the bot's gear in the do-not-trade slot of a trade window, for the caller to enchant.
#include "host/ext/TbExtRemote.h"

#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1

#include "playerbot/playerbot.h"
#include "playerbot/PlayerbotAI.h"

#include "host/TbAddonChannel.h"
#include "host/TbAddonTrade.h"

#include "DB2Structure.h"
#include "ObjectAccessor.h"
#include "Spell.h"
#include "SpellHistory.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "TradeData.h"
#include "TradePackets.h"
#include "WorldPacket.h"
#include "WorldSession.h"

#include <algorithm>

namespace TortoiseBots::ext::remote
{
namespace
{
constexpr std::uint32_t kCastGraceMs = 500;
constexpr std::uint32_t kMaxEngineHoldMs = 15000;

std::uint32_t CampSpellOf(Item const* item)
{
    for (ItemEffectEntry const* effect : item->GetEffects())
        if (effect->TriggerType == ITEM_SPELLTRIGGER_ON_USE && effect->SpellID > 0 && IsCampSpell(std::uint32_t(effect->SpellID)))
            return std::uint32_t(effect->SpellID);
    return 0;
}

bool ReadyToCast(Request const& r)
{
    if (!RequireActive(r))
        return false;
    if (r.bot->IsInCombat())
        return Fail(r, "combat", "The bot is in combat.", "Der Bot ist im Kampf.");
    if (r.bot->IsNonMeleeSpellCast(false))
        return Fail(r, "busy", "The bot is casting.", "Der Bot wirkt gerade einen Zauber.");
    if (r.bot->IsMounted())
        r.bot->Dismount();
    r.bot->StopMoving();
    r.bot->SetStandState(UNIT_STAND_STATE_STAND);
    return true;
}

// The engine would walk the bot after its master in the middle of the cast.
void HoldEngine(Player* bot, SpellInfo const* spell)
{
    if (PlayerbotAI* ai = PlayerbotAIStorage::Instance().GetAI(bot))
        ai->SetActionDuration(uint32(std::min<std::uint32_t>(std::uint32_t(spell->CalcCastTime()) + kCastGraceMs,
            kMaxEngineHoldMs)));
}

void FailCast(Request const& r, SpellCastResult result)
{
    switch (result)
    {
        case SPELL_FAILED_REQUIRES_SPELL_FOCUS:
            Fail(r, "no-campfire", "The bot must stand at a campfire.", "Der Bot muss an einem Lagerfeuer stehen.");
            return;
        case SPELL_FAILED_REAGENTS:
            Fail(r, "no-reagents", "The bot lacks the materials.", "Dem Bot fehlt das Material.");
            return;
        case SPELL_FAILED_TOTEMS:
        case SPELL_FAILED_TOTEM_CATEGORY:
            Fail(r, "no-tool", "The bot lacks the tool.", "Dem Bot fehlt das Werkzeug.");
            return;
        case SPELL_FAILED_NOT_READY:
            Fail(r, "cooldown", "That is not ready yet.", "Das ist noch nicht bereit.");
            return;
        case SPELL_FAILED_TOO_MANY_OF_ITEM:
            Fail(r, "camp-full", "This campfire holds no more.", "An diesem Lagerfeuer ist kein Platz mehr.");
            return;
        default:
            Fail(r, "refused", "It cannot be placed there.", "Das kann dort nicht aufgebaut werden.");
            return;
    }
}

// An enchant trade waiting for the caller's window to open: the add-on gets its answer once the item lies in the slot.
struct PendingEnchant
{
    ObjectGuid caller;
    ObjectGuid bot;
    SlotRef item;
    std::uint64_t openedMs = 0;      // 0 until the caller's client has taken the window
    std::uint64_t deadlineMs = 0;    // inside the panel's own wait
};

constexpr std::uint64_t kEnchantWaitMs = 6000;
constexpr std::uint64_t kWindowSettleMs = 600;

std::vector<PendingEnchant>& Pending()
{
    static std::vector<PendingEnchant> pending;
    return pending;
}

// True when the request is answered.
bool Advance(PendingEnchant& wait, std::uint64_t now)
{
    Player* caller = ObjectAccessor::FindPlayer(wait.caller);
    Player* bot = ObjectAccessor::FindPlayer(wait.bot);
    if (!caller || !bot || !bot->GetSession())
        return true;
    Request r;
    r.caller = caller;
    r.bot = bot;
    r.verb = "remote";
    r.name = addon::Safe(bot->GetName());

    TradeData* trade = bot->GetTrader() == caller ? bot->GetTradeData() : nullptr;
    if (!trade || now >= wait.deadlineMs)
    {
        Fail(r, "no-trade", "The trade window did not open.", "Das Handelsfenster ging nicht auf.");
        return true;
    }
    if (trade->IsAwaitingProposerBusy())
        return false;
    if (!wait.openedMs)
        wait.openedMs = now;
    if (now - wait.openedMs < kWindowSettleMs)
        return false;
    Item* item = RequireItem(r, wait.item);
    if (!item)
        return true;
    WorldPackets::Trade::SetTradeItem packet{ WorldPacket(CMSG_SET_TRADE_ITEM) };
    packet.TradeSlot = std::uint8_t(TRADE_SLOT_NONTRADED);
    packet.PackSlot = wait.item.bag;
    packet.ItemSlotInPack = wait.item.slot;
    bot->GetSession()->HandleSetTradeItemOpcode(packet);
    trade = bot->GetTradeData();
    if (!trade || trade->GetItem(TRADE_SLOT_NONTRADED) != item)
        Fail(r, "refused", "The trade window refused that item.", "Das Handelsfenster nimmt den Gegenstand nicht an.");
    else
        Done(r);
    return true;
}
}

void HandleCamp(Request const& r)
{
    std::size_t rows = 0;
    for (std::uint32_t spell : kCampSpells)
        if (r.bot->HasSpell(spell))
        {
            Send(r, Row(r.name, "camp", spell, 0, "cast " + std::to_string(spell)));
            ++rows;
        }
    ForEachBagSlot(r.bot, [&](Item* item)
    {
        std::uint32_t const spell = item ? CampSpellOf(item) : 0;
        if (!spell)
            return;
        SlotRef const at = RefOf(item);
        Send(r, Row(r.name, "camp", spell, item->GetEntry(), "kit " + std::to_string(spell) + " " + std::to_string(at.guid) + " " +
            std::to_string(at.bag) + " " + std::to_string(at.slot)));
        ++rows;
    });
    Send(r, End(r.name, "camp", rows));
}

void HandleCast(Request const& r)
{
    std::uint32_t spell = 0;
    if (r.words.size() != 2 || !ParseNumber32(r.words[1], spell) || !IsCampSpell(spell))
    {
        Fail(r, "usage", "Usage: remote <bot> cast <camp spell>", "Aufruf: remote <Bot> cast <Lagerzauber>");
        return;
    }
    GuardScope guard(r);
    if (!Admitted(r, guard))
        return;
    SpellInfo const* info = sSpellMgr->GetSpellInfo(spell, DIFFICULTY_NONE);
    if (!info || !r.bot->HasSpell(spell))
    {
        Fail(r, "not-learned", "The bot does not know that.", "Der Bot beherrscht das nicht.");
        return;
    }
    if (!ReadyToCast(r))
        return;
    SpellCastResult const result = r.bot->CastSpell(r.bot, spell, false);
    if (result != SPELL_CAST_OK)
    {
        FailCast(r, result);
        return;
    }
    HoldEngine(r.bot, info);
    guard.Keep();
    Done(r);
}

void HandleKit(Request const& r)
{
    std::uint32_t spell = 0;
    SlotRef at;
    if (r.words.size() != 5 || !ParseNumber32(r.words[1], spell) || !IsCampSpell(spell) || !ParseSlotRef(r.words, 2, at))
    {
        Fail(r, "usage", "Usage: remote <bot> kit <camp spell> <guid> <bag> <slot>",
            "Aufruf: remote <Bot> kit <Lagerzauber> <guid> <Tasche> <Platz>");
        return;
    }
    GuardScope guard(r);
    if (!Admitted(r, guard))
        return;
    SpellInfo const* info = sSpellMgr->GetSpellInfo(spell, DIFFICULTY_NONE);
    Item* item = info && InBags(r.bot, at.bag, at.slot) ? RequireItem(r, at) : nullptr;
    if (!item)
    {
        if (!info || !InBags(r.bot, at.bag, at.slot))
            Fail(r, "invalid", "That is not a camp kit in the bags.", "Das ist kein Bausatz in den Taschen.");
        return;
    }
    if (CampSpellOf(item) != spell)
    {
        Fail(r, "invalid", "That is not a camp kit in the bags.", "Das ist kein Bausatz in den Taschen.");
        return;
    }
    if (r.bot->CanUseItem(item) != EQUIP_ERR_OK)
    {
        Fail(r, "cannot-use", "The bot cannot use that yet.", "Der Bot kann das noch nicht benutzen.");
        return;
    }
    if (r.bot->GetSpellHistory()->HasCooldown(spell, item->GetEntry()))
    {
        FailCast(r, SPELL_FAILED_NOT_READY);
        return;
    }
    if (!ReadyToCast(r))
        return;

    // The core answers an item's cast with a packet only, so the cast is read off the bot. The item may be gone afterwards.
    std::uint32_t const entry = item->GetEntry();
    std::uint32_t const before = r.bot->GetItemCount(entry, false);
    SpellCastTargets targets;
    targets.SetUnitTarget(r.bot);
    r.bot->CastItemUseSpell(item, spell, targets, ObjectGuid::Empty, { 0, 0, 0 });
    bool const started = r.bot->GetItemCount(entry, false) < before || r.bot->GetCurrentSpell(CURRENT_GENERIC_SPELL) ||
        r.bot->GetSpellHistory()->HasCooldown(spell, entry);
    if (!started)
    {
        Fail(r, "refused", "It cannot be placed there: check the campfire, the place and the materials.",
            "Das geht dort nicht: Achte auf Lagerfeuer, Standort und Material.");
        return;
    }
    HoldEngine(r.bot, info);
    guard.Keep();
    Done(r);
}

void HandleEquip(Request const& r)
{
    std::size_t rows = 0;
    for (std::uint8_t slot = EQUIPMENT_SLOT_START; slot < EQUIPMENT_SLOT_END; ++slot)
    {
        Item const* item = r.bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot);
        ItemTemplate const* proto = item ? item->GetTemplate() : nullptr;
        if (!proto || (proto->GetClass() != ITEM_CLASS_WEAPON && proto->GetClass() != ITEM_CLASS_ARMOR))
            continue;
        Send(r, Row(r.name, "equip", item->GetEntry(), slot,
            "enchant " + std::to_string(item->GetGUID().GetCounter()) + " 255 " + std::to_string(slot)));
        ++rows;
    }
    Send(r, End(r.name, "equip", rows));
}

void HandleEnchant(Request const& r)
{
    SlotRef at;
    if (r.words.size() != 4 || !ParseSlotRef(r.words, 1, at))
    {
        Fail(r, "usage", "Usage: remote <bot> enchant <guid> <bag> <slot>", "Aufruf: remote <Bot> enchant <guid> <Tasche> <Platz>");
        return;
    }
    if (!RequireActive(r))
        return;
    if (!InBags(r.bot, at.bag, at.slot) && !(at.bag == INVENTORY_SLOT_BAG_0 && at.slot < EQUIPMENT_SLOT_END))
    {
        Fail(r, "invalid", "Only gear and items in the bags can be offered.", "Es gehen nur Dinge aus den Taschen und angelegte Teile.");
        return;
    }
    // A window is open already: the waiting request answers, a second one would put another item in the same slot.
    if (std::any_of(Pending().begin(), Pending().end(), [&](PendingEnchant const& p) { return p.bot == r.bot->GetGUID(); }))
    {
        Fail(r, "busy", "The trade window is just opening.", "Das Handelsfenster geht gerade auf.");
        return;
    }
    if (!RequireItem(r, at))
        return;
    if (TradeData* trade = r.bot->GetTrader() == r.caller ? r.bot->GetTradeData() : nullptr;
        trade && trade->GetItem(TRADE_SLOT_NONTRADED))
    {
        Fail(r, "trade-full", "An item already lies in that trade slot.", "In diesem Handelsplatz liegt schon etwas.");
        return;
    }
    std::string code, detail, with;
    if (!trade::Request(r.caller, r.bot, code, detail, with))
    {
        Fail(r, code, "The trade could not be opened: stand next to the bot, out of combat.",
            "Der Handel ging nicht auf: Stell dich neben den Bot, ohne Kampf.");
        return;
    }
    PendingEnchant wait;
    wait.caller = r.caller->GetGUID();
    wait.bot = r.bot->GetGUID();
    wait.item = at;
    wait.deadlineMs = NowMs() + kEnchantWaitMs;
    Pending().push_back(wait);
}

void TickEnchants()
{
    if (Pending().empty())
        return;
    std::uint64_t const now = NowMs();
    std::erase_if(Pending(), [now](PendingEnchant& wait) { return Advance(wait, now); });
}
}

#endif
