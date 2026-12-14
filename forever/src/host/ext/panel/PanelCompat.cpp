// See PanelCompat.h.
#include "host/TbCoreGlue.h"

#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1

#include "AddonRemote.h"
#include "PanelCompat.h"
#include "RemoteCamp.h"
#include "RemoteSupply.h"

#include "host/ext/TbExt.h"
#include "host/ext/TbExtLegacy.h"
#include "host/ext/TbExtRemote.h"
#include "host/ext/TbExtText.h"

#include "TbBotMgr.h"
#include "host/TbAddonTrade.h"
#include "host/TbHostProfession.h"
#include "host/TbHostTown.h"
#include "host/player/TbPlayerCmd.h"
#include "host/player/TbPlayerCommander.h"

#include "Bag.h"
#include "CharacterCache.h"
#include "Creature.h"
#include "DB2Stores.h"
#include "DatabaseEnv.h"
#include "GameTime.h"
#include "Item.h"
#include "Mail.h"
#include "MotionMaster.h"
#include "ObjectAccessor.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "ScriptMgr.h"
#include "Spell.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "TradeData.h"
#include "TradePackets.h"
#include "WorldPacket.h"
#include "WorldSession.h"

#include "PlayerbotAIStorage.h"
#include "playerbot/PlayerbotAI.h"
#include "playerbot/RandomItemMgr.h"

#include <algorithm>
#include <unordered_map>
#include <utility>

namespace tb = ::TortoiseBots;

namespace Playerbot::V2
{
namespace
{
std::unordered_map<ObjectGuid, uint32>& Holds()
{
    static std::unordered_map<ObjectGuid, uint32> holds;
    return holds;
}

ObjectGuid GuidOf(BotId id)
{
    return ObjectGuid::Create<HighGuid::Player>(id);
}

::PlayerbotAI* EngineOf(Player* bot)
{
    return bot ? PlayerbotAIStorage::Instance().GetAI(bot) : nullptr;
}

void Stand(Player* bot)
{
    bot->StopMoving();
    bot->GetMotionMaster()->Clear();
    bot->GetMotionMaster()->MoveIdle();
    bot->SetStandState(UNIT_STAND_STATE_STAND);
}

// An item waiting for the player's client to take the trade window.
struct Offer
{
    ObjectGuid bot, owner, item;
    bool show = false;
    uint32 until = 0;
    uint32 opened = 0;
};
std::vector<Offer> s_offers;

struct CraftJob
{
    ObjectGuid bot, requester;
    uint32 spell = 0, item = 0, before = 0, want = 0;
};
std::vector<CraftJob> s_crafts;

// True when the offer is settled, for better or worse.
bool Place(Offer& offer, uint32 now)
{
    Player* bot = ObjectAccessor::FindPlayer(offer.bot);
    Player* owner = ObjectAccessor::FindPlayer(offer.owner);
    if (!bot || !owner || int32(now - offer.until) >= 0)
        return true;
    TradeData* trade = bot->GetTrader() == owner ? bot->GetTradeData() : nullptr;
    if (!trade)
        return true;
    if (trade->IsAwaitingProposerBusy())
        return false;
    if (!offer.opened)
        offer.opened = now;
    if (now - offer.opened < 600)
        return false;
    Item* item = bot->GetItemByGuid(offer.item);
    if (!item)
        return true;
    uint8 slot = offer.show ? uint8(TRADE_SLOT_NONTRADED) : 0;
    while (!offer.show && slot < TRADE_SLOT_TRADED_COUNT && trade->GetItem(TradeSlots(slot)))
        ++slot;
    if (!offer.show && slot >= TRADE_SLOT_TRADED_COUNT)
        return true;
    WorldPackets::Trade::SetTradeItem packet{ WorldPacket(CMSG_SET_TRADE_ITEM) };
    packet.TradeSlot = slot;
    packet.PackSlot = item->GetBagSlot();
    packet.ItemSlotInPack = item->GetSlot();
    bot->GetSession()->HandleSetTradeItemOpcode(packet);
    return true;
}

// Mails what a craft order made. What is bound stays with the bot.
uint32 MailMade(Player* bot, ObjectGuid const& to, uint32 entry, uint32 count)
{
    std::vector<Item*> stacks;
    tb::ext::remote::ForEachBagSlot(bot, [&](Item* item)
    {
        if (item && item->GetEntry() == entry && !item->IsInTrade() && item->CanBeTraded(true) && item->GetCount() <= count && stacks.size() < MAX_MAIL_ITEMS)
        {
            stacks.push_back(item);
            count -= item->GetCount();
        }
    });
    if (stacks.empty())
        return 0;
    uint32 sent = 0;
    CharacterDatabaseTransaction trans = CharacterDatabase.BeginTransaction();
    MailDraft draft(sObjectMgr->GetItemTemplate(entry)->GetName(LOCALE_enUS), bot->GetName());
    for (Item* item : stacks)
    {
        sent += item->GetCount();
        bot->MoveItemFromInventory(item->GetBagSlot(), item->GetSlot(), true);
        item->DeleteFromInventoryDB(trans);
        item->SaveToDB(trans);
        draft.AddItem(item);
    }
    bot->SaveInventoryAndGoldToDB(trans);
    draft.SendMailTo(trans, MailReceiver(ObjectAccessor::FindConnectedPlayer(to), to.GetCounter()), MailSender(bot));
    CharacterDatabase.CommitTransaction(trans);
    return sent;
}

bool Finish(CraftJob const& job)
{
    Player* bot = ObjectAccessor::FindPlayer(job.bot);
    if (!bot)
        return true;
    if (tbhost::prof::HasActiveErrand(bot) || bot->IsNonMeleeSpellCast(false))
        return false;
    uint32 const have = bot->GetItemCount(job.item, false);
    uint32 const made = have > job.before ? have - job.before : 0;
    Player* requester = ObjectAccessor::FindConnectedPlayer(job.requester);
    uint32 const sent = made ? MailMade(bot, job.requester, job.item, made) : 0;
    if (!requester)
        return true;
    if (!made)
        bot->Whisper(tb::ext::Text(requester, "I could not make it: look at the materials and my bags.",
            "Das hat nicht geklappt: Schau nach dem Material und meinen Taschen."), LANG_UNIVERSAL, requester);
    else if (!sent)
        bot->Whisper(tb::ext::Text(requester, "Done. It cannot be mailed, so I keep it.", "Fertig. Das l\xC3\xA4sst sich nicht verschicken, ich behalte es."),
            LANG_UNIVERSAL, requester);
    else
        bot->Whisper(tb::ext::Text(requester, "Done, it is in the mail: ", "Fertig, es ist in der Post: ") + std::to_string(sent) + "x " +
            std::string(sObjectMgr->GetItemTemplate(job.item)->GetName(requester->GetSession()->GetSessionDbLocaleIndex())), LANG_UNIVERSAL, requester);
    return true;
}
}

bool IsHeld(ObjectGuid const& bot)
{
    auto const it = Holds().find(bot);
    return it != Holds().end() && int32(it->second - GameTime::GetGameTimeMS()) > 0;
}

void Hold(ObjectGuid const& bot, uint32 untilMs)
{
    Holds()[bot] = untilMs;
}

void LetGo(ObjectGuid const& bot)
{
    if (!Holds().erase(bot))
        return;
    if (Player* live = ObjectAccessor::FindPlayer(bot); live && live->FindMap())
        Stand(live);
}

void BotAI::enter_manual(OwnerCommand, ObjectGuid const&, uint32 nowMs, uint32 forMs)
{
    Hold(GuidOf(id), nowMs + forMs);
    if (Player* bot = ObjectAccessor::FindPlayer(GuidOf(id)); bot && bot->FindMap())
        Stand(bot);
}

void BotAI::exit_manual()
{
    LetGo(GuidOf(id));
}

void BotAI::set_gather_ordered(bool on)
{
    if (::PlayerbotAI* ai = EngineOf(ObjectAccessor::FindPlayer(GuidOf(id))))
        ai->ChangeStrategy(on ? "+gather" : "-gather", BotState::BOT_STATE_NON_COMBAT);
}

namespace Services
{
bool Sessions::IsHeadless(ObjectGuid const& guid) const
{
    return tb::BotMgr::Instance().IsBot(guid);
}

BotAI* Bots::ai(BotId id) const
{
    static BotAI handle;
    handle.id = id;
    return &handle;
}

bool HasIntents(BotId id)
{
    return IsHeld(GuidOf(id));
}

bool Commands(Player* player, ObjectGuid const& guid)
{
    // The own companions, hired ones too, in the world or not: the bot windows list the same.
    if (tb::ext::legacy::IsMine(player, guid))
        return true;
    Player* bot = ObjectAccessor::FindConnectedPlayer(guid);
    if (!bot || !tb::BotMgr::Instance().IsBot(guid))
        return false;
    // A GameMaster may order every bot; their windows still list only the ones that are theirs or in their group.
    if (player->GetGroup() && player->GetGroup() == bot->GetGroup())
        return tb::player::CallerVerdict(player, bot, tb::player::Tier::Owner) == tb::player::Verdict::Allowed;
    tb::BotMgr const& bots = tb::BotMgr::Instance();
    return bots.MasterOf(guid) == player->GetGUID() && !bots.IsPoolBot(guid);
}
}

// ---- errands ----
bool Push(Player* bot, MoveToIntent const& what)
{
    if (bot->GetMotionMaster()->GetCurrentMovementGeneratorType() == POINT_MOTION_TYPE)
        return true;
    if (bot->IsSitState())
        bot->SetStandState(UNIT_STAND_STATE_STAND);
    bot->GetMotionMaster()->MovePoint(0, what.x, what.y, what.z);
    return true;
}

bool Push(Player* bot, DismountIntent const&)
{
    if (bot->IsMounted())
        bot->Dismount();
    bot->RemoveAurasByType(SPELL_AURA_MOUNTED);
    return true;
}

bool Push(Player* bot, UseItemByEntryIntent const& what)
{
    Stand(bot);
    Item* item = bot->GetItemByEntry(what.entry);
    if (!item)
        return false;
    for (ItemEffectEntry const* effect : item->GetEffects())
        if (effect->TriggerType == ITEM_SPELLTRIGGER_ON_USE && effect->SpellID > 0)
        {
            SpellCastTargets targets;
            targets.SetUnitTarget(bot);
            bot->CastItemUseSpell(item, effect->SpellID, targets, ObjectGuid::Empty, { 0, 0, 0 });
            return true;
        }
    return false;
}

bool Push(Player* bot, CastSpellIntent const& what)
{
    Stand(bot);
    return bot->CastSpell(bot, what.spell, false) == SPELL_CAST_OK;
}

bool Push(Player* bot, RepairAllIntent const& what)
{
    Creature* vendor = ObjectAccessor::GetCreature(*bot, what.vendor);
    if (!vendor)
        return false;
    tbhost::town::RepairAll(bot, vendor, bot->GetReputationPriceDiscount(vendor));
    return true;
}

bool Push(Player* bot, VendorBuyByEntryIntent const& what)
{
    Creature* vendor = ObjectAccessor::GetCreature(*bot, what.vendor);
    if (!vendor)
        return false;
    namespace remote = tb::ext::remote;
    for (remote::VendorOffer const& offer : remote::OffersOf(bot, vendor))
    {
        if (offer.item != what.item)
            continue;
        uint32 const bundle = std::max<uint32>(1, offer.bundle);
        uint32 count = (what.count + bundle - 1) / bundle * bundle;
        if (offer.limited)
            count = std::min(count, offer.stock / bundle * bundle);
        while (count && !remote::CanCarry(bot, offer.item, count))
            count -= bundle;
        if (!count)
            return false;
        return remote::Buy(bot, offer, count, bot->GetItemCount(offer.item, false) + count,
            remote::Charge(bot, vendor, remote::ListPrice(offer.basePrice, offer.bundle, count))).ok;
    }
    return false;
}

// ---- crafting ----
namespace
{
std::unordered_map<uint32, RecipeMeta> const& Recipes()
{
    static std::unordered_map<uint32, RecipeMeta> const index = []
    {
        std::unordered_map<uint32, RecipeMeta> out;
        for (SkillLineAbilityEntry const* row : sSkillLineAbilityStore)
        {
            SkillLineEntry const* line = row->Spell > 0 ? sSkillLineStore.LookupEntry(row->SkillLine) : nullptr;
            if (!line || (line->CategoryID != SKILL_CATEGORY_PROFESSION && line->CategoryID != SKILL_CATEGORY_SECONDARY))
                continue;
            out.try_emplace(uint32(row->Spell), RecipeMeta{ uint32(row->SkillLine), row->MinSkillLineRank, row->TrivialSkillLineRankLow,
                row->TrivialSkillLineRankHigh });
        }
        return out;
    }();
    return index;
}
}

RecipeMeta const* FindRecipeMeta(uint32 spell)
{
    auto const it = Recipes().find(spell);
    return it == Recipes().end() ? nullptr : &it->second;
}

// The client's own thresholds: yellow from the low rank on, green from halfway, grey from the high one.
RecipeColor ResolveRecipeColor(uint32 spell, uint32 skill)
{
    RecipeMeta const* meta = FindRecipeMeta(spell);
    if (!meta || int32(skill) < meta->min_rank)
        return RecipeColor::Unknown;
    if (int32(skill) >= meta->trivial_high)
        return RecipeColor::Gray;
    if (int32(skill) >= (meta->trivial_low + meta->trivial_high) / 2)
        return RecipeColor::Green;
    return int32(skill) >= meta->trivial_low ? RecipeColor::Yellow : RecipeColor::Orange;
}

namespace PlayerCraft
{
int Match(Request const& request, std::vector<Option> const& options, uint32 /*level*/)
{
    for (std::size_t i = 0; i < options.size(); ++i)
        if (options[i].item == request.item_entry)
            return int(i);
    return -1;
}
}

namespace PlayerCraftOrders
{
std::vector<PlayerCraft::Option> KnownOptions(Player const* bot)
{
    std::vector<PlayerCraft::Option> out;
    for (auto const& [id, known] : bot->GetSpellMap())
    {
        if (known.state == PLAYERSPELL_REMOVED || known.disabled || !FindRecipeMeta(id))
            continue;
        SpellInfo const* info = sSpellMgr->GetSpellInfo(id, DIFFICULTY_NONE);
        if (!info)
            continue;
        for (SpellEffectInfo const& effect : info->GetEffects())
            if (effect.Effect == SPELL_EFFECT_CREATE_ITEM && effect.ItemType && sObjectMgr->GetItemTemplate(effect.ItemType))
            {
                out.push_back({ id, effect.ItemType, uint32(std::max<int32>(1, int32(effect.CalcValue()))) });
                break;
            }
    }
    std::sort(out.begin(), out.end(), [](auto const& a, auto const& b) { return std::pair(a.item, a.spell) < std::pair(b.item, b.spell); });
    return out;
}

uint32 CastsNow(Player const* bot, uint32 spell)
{
    SpellInfo const* info = sSpellMgr->GetSpellInfo(spell, DIFFICULTY_NONE);
    if (!info)
        return 0;
    uint32 casts = 1000;
    for (std::size_t i = 0; i < info->Reagent.size(); ++i)
        if (info->Reagent[i] > 0 && info->ReagentCount[i] > 0)
            casts = std::min(casts, bot->GetItemCount(uint32(info->Reagent[i]), false) / uint32(info->ReagentCount[i]));
    return casts;
}

// `craft |hitem:<entry>|h[]|h x<count>`, the one form the window sends.
void Order(Player* requester, Player* bot, std::string const& text)
{
    std::size_t const item = text.find("item:"), times = text.rfind(" x");
    uint32 const entry = item == std::string::npos ? 0 : uint32(std::strtoul(text.c_str() + item + 5, nullptr, 10));
    uint32 const count = times == std::string::npos ? 1 : std::clamp<uint32>(uint32(std::strtoul(text.c_str() + times + 2, nullptr, 10)), 1, MaxItems());
    auto const say = [&](char const* english, char const* german) { bot->Whisper(tb::ext::Text(requester, english, german), LANG_UNIVERSAL, requester); };
    if (KeepsItsThings(requester, bot))
        return say("I keep my own belongings.", "Meine Sachen gebe ich nicht her.");
    PlayerCraft::Option const* pick = nullptr;
    std::vector<PlayerCraft::Option> const options = KnownOptions(bot);
    for (PlayerCraft::Option const& option : options)
        if (option.item == entry && (!pick || CastsNow(bot, option.spell) > CastsNow(bot, pick->spell)))
            pick = &option;
    if (!pick)
        return say("I have no recipe for that.", "Daf\xC3\xBCr habe ich kein Rezept.");
    if (PendingFor(bot->GetGUID().GetCounter()) || tbhost::prof::HasActiveErrand(bot))
        return say("I am still working on something else.", "Ich arbeite noch an etwas anderem.");
    uint32 const casts = std::min((count + pick->yield - 1) / pick->yield, CastsNow(bot, pick->spell));
    if (!casts)
        return say("I lack the materials for that.", "Daf\xC3\xBCr fehlt mir Material.");
    uint32 const before = bot->GetItemCount(entry, false);
    std::string state, detail;
    if (!tbhost::prof::StartCraft(bot, pick->spell, casts, 0, state, detail))
        return say("I cannot make that here: I need the right tool and place.", "Das geht hier nicht: Ich brauche das richtige Werkzeug und den passenden Ort.");
    s_crafts.push_back({ bot->GetGUID(), requester->GetGUID(), pick->spell, entry, before, count });
    say("I am on it. The result comes by mail.", "Ich mache mich daran. Das Ergebnis kommt per Post.");
}

uint32 Pending()
{
    return uint32(s_crafts.size());
}

uint32 PendingFor(uint64 bot)
{
    return uint32(std::count_if(s_crafts.begin(), s_crafts.end(), [bot](CraftJob const& job) { return job.bot.GetCounter() == bot; }));
}
}

// ---- gear and trades ----
int32 Gear::ScoreItemForBot(ItemTemplate const* proto, Player* bot)
{
    return proto ? int32(sRandomItemMgr.GetLiveStatWeight(bot, proto->GetId())) : 0;
}

bool KeepsItsThings(Player* player, Player* bot)
{
    return tb::ext::remote::PurseRestricted(player, bot);
}

bool HandOver(Player* from, Player* to, Item* item)
{
    ItemPosCountVec dest;
    if (to->CanStoreItem(NULL_BAG, NULL_SLOT, dest, item, false) != EQUIP_ERR_OK)
        return false;
    from->MoveItemFromInventory(item->GetBagSlot(), item->GetSlot(), true);
    to->MoveItemToInventory(dest, item, true, true);
    // Both sides in one transaction: the item is never in neither bag after a crash.
    CharacterDatabaseTransaction trans = CharacterDatabase.BeginTransaction();
    from->SaveInventoryAndGoldToDB(trans);
    to->SaveInventoryAndGoldToDB(trans);
    CharacterDatabase.CommitTransaction(trans);
    return true;
}

namespace TradeShop
{
bool OfferItem(Player* bot, Player* owner, Item* item, bool show)
{
    std::string code, detail;
    if (!tb::trade::OpenWindow(owner, bot, code, detail))
        return false;
    Offer offer;
    offer.bot = bot->GetGUID();
    offer.owner = owner->GetGUID();
    offer.item = item->GetGUID();
    offer.show = show;
    offer.until = GameTime::GetGameTimeMS() + 10000;
    s_offers.push_back(offer);
    return true;
}

EnchantStart BeginEnchant(Player* bot, Player* owner, Item* item)
{
    uint32 const kind = item->GetTemplate()->GetClass();
    if (kind != ITEM_CLASS_WEAPON && kind != ITEM_CLASS_ARMOR)
        return EnchantStart::BadPiece;
    if (bot->GetTradeData())
        return EnchantStart::BotTrading;
    if (owner->GetTradeData())
        return EnchantStart::OwnerTrading;
    if (owner->GetMap() != bot->GetMap() || !bot->IsWithinDistInMap(owner, TRADE_DISTANCE - 1.0f))
        return EnchantStart::TooFar;
    return OfferItem(bot, owner, item, true) ? EnchantStart::Ok : EnchantStart::Failed;
}

bool IsForLater(Player* bot, ItemTemplate const* proto)
{
    return (proto->GetAllowableClass() & bot->GetClassMask()) && proto->GetAllowableRace().HasRace(bot->GetRace()) &&
        proto->GetBaseRequiredLevel() > int32(bot->GetLevel());
}
}

void TickPanel(uint32 nowMs)
{
    RemoteCamp::Tick(nowMs);
    RemoteSupply::Tick(nowMs);
    std::erase_if(s_offers, [nowMs](Offer& offer) { return Place(offer, nowMs); });
    std::erase_if(s_crafts, [](CraftJob const& job) { return Finish(job); });
    std::erase_if(Holds(), [nowMs](auto const& hold) { return int32(hold.second - nowMs) <= 0; });
}

namespace
{
// The windows' requests, in the order the panel's files use them.
constexpr std::string_view kTypes[] = { "INV_REQ", "INV_ACT", "EQUIP_REQ", "EQUIP_CMP", "PROF_REQ", "MAT_FIND", "CRAFT_PLAN", "CRAFT_ORDER",
    "CAMP_REQ", "CAMP_ACT", "SUPPLY_PLAN", "SUPPLY_RUN", "SUPPLY_CANCEL", "PREP_REQ", "PREP_RUN", "PREP_CANCEL" };

void Send(WorldSession* session, uint32_t seq, std::string_view type, std::vector<std::string> const& fields)
{
    if (Player* player = session->GetPlayer())
        tb::ext::legacy::Answer(player, seq, type, fields);
}

void Event(WorldSession* session, std::string_view severity, std::string_view guid, std::string_view event, std::string_view detail)
{
    if (Player* player = session->GetPlayer())
        tb::ext::legacy::Push(player, severity, std::string(guid), event, detail);
}

// Answer() escapes every field itself.
std::string Plain(std::string_view text) { return std::string(text); }

template <std::size_t I>
void Take(Player* player, std::uint32_t seq, tb::ext::legacy::Fields const& fields)
{
    AddonRemote::Wire const wire{ &Send, &Plain, &Event };
    AddonRemote::Dispatch(player->GetSession(), seq, std::string(kTypes[I]), fields, wire);
}

template <std::size_t... I>
void RegisterTypes(std::index_sequence<I...>)
{
    (tb::ext::legacy::Register(kTypes[I], &Take<I>), ...);
}

class tortoisebots_ext_panel_world : public WorldScript
{
public:
    tortoisebots_ext_panel_world() : WorldScript("tortoisebots_ext_panel_world") { }

    void OnUpdate(uint32 diff) override
    {
        _wait += diff;
        if (_wait < 1000)
            return;
        _wait = 0;
        TickPanel(GameTime::GetGameTimeMS());
    }

private:
    uint32 _wait = 0;
};

class tortoisebots_ext_panel_player : public PlayerScript
{
public:
    tortoisebots_ext_panel_player() : PlayerScript("tortoisebots_ext_panel_player") { }

    void OnLogout(Player* player) override
    {
        if (player->GetSession() && !tb::BotMgr::Instance().IsBot(player->GetGUID()))
            AddonRemote::OnSessionLogout(player->GetSession()->GetAccountId());
    }
};
}
}

namespace TortoiseBots::ext::legacy
{
void AddWindowScripts()
{
    Playerbot::V2::RegisterTypes(std::make_index_sequence<std::size(Playerbot::V2::kTypes)>{});
    new Playerbot::V2::tortoisebots_ext_panel_world();
    new Playerbot::V2::tortoisebots_ext_panel_player();
}
}

// ---- food, drink, potions and bandages by level ----
namespace Playerbot::Classic
{
namespace
{
constexpr SupplyRank kFood[] = { { 4540, 1 }, { 4541, 5 }, { 4542, 15 }, { 4544, 25 }, { 4601, 35 }, { 8950, 45 } };
constexpr SupplyRank kWater[] = { { 159, 1 }, { 1179, 5 }, { 1205, 15 }, { 1708, 25 }, { 1645, 35 }, { 8766, 45 } };
constexpr SupplyRank kHealing[] = { { 118, 1 }, { 858, 3 }, { 929, 12 }, { 1710, 21 }, { 3928, 35 }, { 13446, 45 } };
constexpr SupplyRank kMana[] = { { 2455, 5 }, { 3385, 14 }, { 3827, 22 }, { 6149, 31 }, { 13443, 41 }, { 13444, 49 } };
constexpr SupplyRank kBandage[] = { { 1251, 1 }, { 2581, 8 }, { 3530, 14 }, { 3531, 20 }, { 6450, 26 }, { 6451, 32 }, { 8544, 38 },
    { 8545, 44 }, { 14529, 50 }, { 14530, 56 } };
constexpr SupplyFamily kFamilies[] = {
    { "Food", kFood, false },
    { "Water", kWater, true },
    { "Healing Potion", kHealing, false },
    { "Mana Potion", kMana, true },
    { "Bandage", kBandage, false },
};
}

SupplyFamily const* FindSupplyFamily(std::string_view name)
{
    for (SupplyFamily const& family : kFamilies)
        if (family.name == name)
            return &family;
    return nullptr;
}

bool SupplyFamilyForClass(SupplyFamily const& family, uint8 cls)
{
    return !family.mana || (cls != CLASS_WARRIOR && cls != CLASS_ROGUE);
}
}

#endif
