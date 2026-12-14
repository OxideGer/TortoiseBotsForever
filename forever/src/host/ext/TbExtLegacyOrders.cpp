// The group orders of the older panels (TbExtLegacyOrdersPure.h has the words), run through the orders this server already has.
// What had no counterpart lives here: the stance, the icon assignments, the spacing and the conjuring of water and food.
#include "host/TbCoreGlue.h"
#include "host/ext/TbExt.h"

#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1

#include "host/TbHostObjectUse.h"
#include "host/ext/TbExtLegacy.h"
#include "host/ext/TbExtLegacyOrdersPure.h"
#include "host/ext/TbExtRemote.h"
#include "host/ext/TbExtText.h"

#include "TbBotMgr.h"
#include "host/TbAddonActions.h"
#include "host/TbAddonTrade.h"
#include "host/TbCc.h"
#include "host/TbH3.h"
#include "host/TbIgnore.h"
#include "host/TbOrdersApi.h"
#include "host/TbValueHelpers.h"
#include "host/chat/TbChatIn.h"
#include "host/cmd/TbCmdBinding.h"
#include "host/cmd/TbPlace.h"
#include "host/player/TbPlayerCmd.h"
#include "host/player/TbPlayerCommander.h"

#include "Bag.h"
#include "CellImpl.h"
#include "Chat.h"
#include "Creature.h"
#include "GridNotifiersImpl.h"
#include "Group.h"
#include "Item.h"
#include "ObjectAccessor.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "ScriptMgr.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "TradeData.h"
#include "WorldSession.h"

#include "PlayerbotAIStorage.h"
#include "playerbot/PlayerbotAI.h"
#include "playerbot/policy/combat/CcPermissionPolicy.h"
#include "playerbot/policy/item/ConjuredTradePolicy.h"
#include "playerbot/strategy/AiObjectContext.h"
#include "playerbot/strategy/Event.h"

#include <algorithm>
#include <list>
#include <map>
#include <set>
#include <unordered_map>

namespace TortoiseBots::ext::legacy
{
namespace
{
constexpr uint32 kTickMs = 1000;
constexpr float kAggressiveYards = 10.0f;
constexpr uint32 kConjureMs = 180000;

struct Assignment
{
    ObjectGuid bot;
    std::string role;
    ObjectGuid applied;        // cc: the unit the order went out for
};

struct Leader
{
    std::string stance = "defensive";
    std::map<int, Assignment> icons;
};

struct Conjure
{
    ObjectGuid bot, player;
    bool water = true;
    uint32 item = 0, want = 0, leftMs = kConjureMs;
    bool trading = false;
};

// World thread only, like everything here.
std::unordered_map<ObjectGuid, Leader> s_leaders;
std::vector<Conjure> s_conjures;

PlayerbotAI* AiOf(Player* bot)
{
    return bot ? PlayerbotAIStorage::Instance().GetAI(bot) : nullptr;
}

void Say(Player* player, char const* english, char const* german)
{
    player::Say(player, Text(player, english, german));
}

std::string ErrorOf(std::string const& line)
{
    if (!line.starts_with("TBM:ACTION_ERR|"))
        return {};
    return line.substr(line.rfind('|') + 1);
}

// Silence for what worked, the reason once for what did not.
void Report(Player* player, std::map<std::string, std::string> const& failed, std::size_t asked)
{
    std::map<std::string, std::string> byReason;
    for (auto const& [bot, why] : failed)
        byReason[why] += (byReason[why].empty() ? "" : ", ") + bot;
    bool const everyone = asked > 1 && failed.size() == asked && byReason.size() == 1;
    std::size_t lines = 0;
    for (auto const& [why, bots] : byReason)
    {
        if (++lines > 3)
            break;
        player::Say(player, "TortoiseBots: " + (everyone ? why : bots + ": " + why));
    }
}

void Each(Player* player, std::vector<Player*> const& bots, std::string const& action)
{
    std::map<std::string, std::string> failed;
    for (Player* bot : bots)
    {
        std::vector<std::string> lines;
        action::RunForPlayer(player, action, bot->GetName(), lines);
        for (std::string const& line : lines)
            if (std::string const why = ErrorOf(line); !why.empty())
                failed[bot->GetName()] = why;
    }
    Report(player, failed, bots.size());
}

// "nc +a,-b;co +c"
void Strategies(std::vector<Player*> const& bots, std::string_view changes)
{
    for (Player* bot : bots)
    {
        PlayerbotAI* ai = AiOf(bot);
        if (!ai)
            continue;
        std::string_view rest = changes;
        while (rest.size() > 3)
        {
            std::size_t const end = std::min(rest.find(';'), rest.size());
            std::string_view const one = rest.substr(0, end);
            ai->ChangeStrategy(std::string(one.substr(3)), one.starts_with("co") ? BotState::BOT_STATE_COMBAT : BotState::BOT_STATE_NON_COMBAT);
            rest.remove_prefix(std::min(end + 1, rest.size()));
        }
    }
}

void Tell(Player* player, std::vector<Player*> const& bots, std::string const& text)
{
    for (Player* bot : bots)
        chatin::Hear(bot, player, chatin::KindWhisper, text);
}

void SetFloat(Player* bot, char const* key, char const* qualifier, float value)
{
    PlayerbotAI* ai = AiOf(bot);
    if (!ai || !ai->GetAiObjectContext())
        return;
    auto* slot = qualifier ? ai->GetAiObjectContext()->GetValue<float>(key, std::string(qualifier)) : ai->GetAiObjectContext()->GetValue<float>(key);
    if (slot)
        slot->Set(value);
}

bool Refused(std::string const& line)
{
    return line.find("refused") != std::string::npos;
}

// The placement commands speak to the player's bound party; the binding is made here as a started run makes it. Placing needs no
// tank, so without exactly one the first bot of the party that can be bound leads the binding.
bool BindForPlacing(Player* player)
{
    ObjectGuid lead;
    std::vector<ObjectGuid> members;
    if (cmd::ResolveBinding(player->GetGUID(), lead, members) && !lead.IsEmpty())
        return true;
    player::cmdr::Outcome outcome = player::cmdr::BindOwnParty(player, {});
    if (Group* group = player->GetGroup(); group && !outcome.ok)
        for (Group::MemberSlot const& slot : group->GetMemberSlots())
            if (Player* bot = ObjectAccessor::FindPlayer(slot.guid); bot && BotMgr::Instance().IsBot(slot.guid))
                if (outcome = player::cmdr::BindOwnParty(player, bot->GetName()); outcome.ok)
                    break;
    if (!outcome.ok)
        player::Say(player, outcome.message);
    return outcome.ok;
}

// The placement commands answer in records for an add-on; the older panels have no reader for them, so the player gets one sentence.
class PlaceAnswer final : public ChatHandler
{
public:
    explicit PlaceAnswer(WorldSession* session) : ChatHandler(session) { }
    using ChatHandler::SendSysMessage;
    void SendSysMessage(std::string_view text, bool /*escapeCharacters*/ = false) override { lines.emplace_back(text); }

    std::vector<std::string> lines;
};

void Place(Player* player, std::string const& text)
{
    if (!BindForPlacing(player))
        return;
    PlaceAnswer answer(player->GetSession());
    if (!place::Handle(&answer, h3::Split(text)))
        return;
    PlaceResult const result = ReadPlaceAnswer(answer.lines);
    std::string const count = std::to_string(result.done) + " ";
    if (!result.error.empty())
        player::Say(player, result.error);
    else if (result.rally)
        Say(player, "Your rally point is here.", "Euer Sammelpunkt ist hier.");
    else if (result.released)
        player::Say(player, count + Text(player, "of your bots may move again.", "Eurer Bots bewegen sich wieder frei."));
    else if (result.done || result.refused)
    {
        std::string said = count + Text(player, "of your bots take their places.", "Eurer Bots nehmen ihre Pl\xC3\xA4tze ein.");
        if (result.refused)
            said += " " + std::to_string(result.refused) + " " + Text(player, "cannot reach theirs.", "kommen an ihren nicht heran.");
        player::Say(player, said);
    }
}

void Run(Player* player, std::string const& what)
{
    if (what != "on")
    {
        player::Dispatch(player, "run " + what);
        return;
    }
    // "Lead on" also picks a paused lead up again.
    std::vector<std::string> const lines = RunBotLine(player, "run resume");
    if (!lines.empty() && !Refused(lines.front()))
        player::Say(player, lines.front());
    else
        player::Dispatch(player, "run start");
}

void Ignore(Player* player)
{
    Unit* target = player->GetSelectedUnit();
    if (!target || !target->IsCreature() || !target->IsAlive() || !player->IsValidAttackTarget(target))
    {
        Say(player, "Select the living enemy your bots shall leave alone.", "W\xC3\xA4hlt den lebenden Gegner aus, den Eure Bots in Ruhe lassen sollen.");
        return;
    }
    std::string const name = target->GetName();
    switch (i13::Toggle(player->GetGUID(), target->GetGUID(), name))
    {
        case 1:
            player::Say(player, Text(player, "Your bots leave this enemy alone: ", "Eure Bots lassen diesen Gegner in Ruhe: ") + name);
            break;
        case 0:
            player::Say(player, Text(player, "Your bots may attack this enemy again: ", "Eure Bots d\xC3\xBCrfen diesen Gegner wieder angreifen: ") + name);
            break;
        default:
            Say(player, "The ignore list is full.", "Die Ignorierliste ist voll.");
            break;
    }
}

void Cc(Player* player, std::vector<Player*> const& bots, std::string const& arg)
{
    CcOrder const order = ReadCc(arg);
    std::uint32_t const kinds = order.kind.empty() ? ai::CcPermissions::kAll : ai::CcPermissions::KindFromWord(order.kind);
    if (!order.ok || !kinds)
        return;
    // The permission belongs to the commander and a class: the entry of every class here changes, and the one for all of them.
    std::set<std::pair<uint32, uint8>> entries;
    for (Player* bot : bots)
    {
        uint32 const owner = h8::CcOwnerOf(bot, player);
        entries.insert({ owner, uint8(0) });
        entries.insert({ owner, uint8(bot->GetClass()) });
    }
    for (auto const& [owner, cls] : entries)
    {
        uint32 const now = h8::CcDeniedForOwner(owner, cls);
        h8::CcSetDenied(owner, cls, order.allow ? (now & ~kinds) : (now | kinds));
    }
    for (Player* bot : bots)
        h8::CcSyncBot(bot);
}

void MainTank(Player* player, std::string const& name)
{
    Group* group = player->GetGroup();
    Unit* selected = player->GetSelectedUnit();
    Player* tank = name.empty() ? (selected ? selected->ToPlayer() : nullptr) : ObjectAccessor::FindConnectedPlayerByName(name);
    if (!group || !tank || !group->IsMember(tank->GetGUID()))
    {
        Say(player, "Select the group member who shall be main tank.", "W\xC3\xA4hlt das Gruppenmitglied aus, das Haupttank sein soll.");
        return;
    }
    if (!group->isRaidGroup())
    {
        Say(player, "Only a raid has main tanks.", "Haupttanks gibt es nur im Schlachtzug.");
        return;
    }
    if (!group->IsLeader(player->GetGUID()) && !group->IsAssistant(player->GetGUID()))
    {
        Say(player, "Only the raid leader or an assistant can do that.", "Das kann nur der Schlachtzugsleiter oder ein Assistent.");
        return;
    }
    group->RemoveUniqueGroupMemberFlag(MEMBER_FLAG_MAINTANK);
    group->SetGroupMemberFlag(tank->GetGUID(), true, MEMBER_FLAG_MAINTANK);
}

void ClearTanks(Player* player)
{
    Group* group = player->GetGroup();
    if (group && group->isRaidGroup() && (group->IsLeader(player->GetGUID()) || group->IsAssistant(player->GetGUID())))
        group->RemoveUniqueGroupMemberFlag(MEMBER_FLAG_MAINTANK);
}

void Unassign(Player* player, int icon)
{
    auto const leader = s_leaders.find(player->GetGUID());
    if (leader == s_leaders.end())
        return;
    auto const it = leader->second.icons.find(icon);
    if (it == leader->second.icons.end())
        return;
    if (Player* bot = BotMgr::Instance().FindBot(it->second.bot))
        RunBotLine(player, it->second.role == "cc" ? "cc clear " + bot->GetName() : "focus " + bot->GetName() + " clear");
    leader->second.icons.erase(it);
}

void Assign(Player* player, std::vector<Player*> const& bots, std::string const& arg)
{
    AssignOrder const order = ReadAssign(arg);
    auto const bot = std::find_if(bots.begin(), bots.end(), [&order](Player* one) { return LowerAscii(one->GetName()) == LowerAscii(order.name); });
    if (order.icon < 0 || bot == bots.end())
    {
        Say(player, "Select one of the bots in your group first.", "W\xC3\xA4hlt zuerst einen Bot aus Eurer Gruppe aus.");
        return;
    }
    if (order.role == "cc" && order.icon == 7)
    {
        Say(player, "The skull is the mark to kill; take another icon for crowd control.",
            "Der Totenkopf markiert das Ziel zum T\xC3\xB6ten; nehmt f\xC3\xBCr Kontrolleffekte ein anderes Symbol.");
        return;
    }
    Unassign(player, order.icon);
    s_leaders[player->GetGUID()].icons[order.icon] = { (*bot)->GetGUID(), order.role, ObjectGuid::Empty };
    if (order.role != "cc")      // a crowd control waits for its unit (Keep)
        for (std::string const& line : RunBotLine(player, "focus " + (*bot)->GetName() + " " + std::string(kIcons[order.icon])))
            if (Refused(line))
                player::Say(player, line);
}

void AssignList(Player* player)
{
    auto const leader = s_leaders.find(player->GetGUID());
    bool any = false;
    if (leader != s_leaders.end())
        for (auto const& [icon, entry] : leader->second.icons)
            if (Player* bot = BotMgr::Instance().FindBot(entry.bot))
            {
                player::Say(player, std::string(kIcons[icon]) + ": " + bot->GetName() + " (" + entry.role + ")");
                any = true;
            }
    if (!any)
        Say(player, "No raid icon is assigned.", "Es ist kein Symbol zugewiesen.");
}

std::string ItemName(Player* player, uint32 entry)
{
    ItemTemplate const* proto = sObjectMgr->GetItemTemplate(entry);
    return proto ? std::string(proto->GetName(player->GetSession()->GetSessionDbLocaleIndex())) : std::to_string(entry);
}

void GearText(Player* player, std::vector<Player*> const& bots)
{
    for (Player* bot : bots)
    {
        std::string line;
        for (uint8 slot = EQUIPMENT_SLOT_START; slot < EQUIPMENT_SLOT_END; ++slot)
        {
            Item* item = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot);
            if (!item || slot == EQUIPMENT_SLOT_BODY || slot == EQUIPMENT_SLOT_TABARD)
                continue;
            std::string const name = ItemName(player, item->GetEntry());
            if (line.size() + name.size() > 220)
            {
                bot->Whisper(line, LANG_UNIVERSAL, player);
                line.clear();
            }
            line += (line.empty() ? "" : ", ") + name;
        }
        bot->Whisper(line.empty() ? Text(player, "I wear nothing.", "Ich trage nichts.") : line, LANG_UNIVERSAL, player);
    }
}

// What a vendor's item is for: food, drink, potion, bandage or nothing of these.
std::string_view ShopKind(ItemTemplate const& proto)
{
    if (proto.GetClass() != ITEM_CLASS_CONSUMABLE)
        return {};
    if (proto.GetSubClass() == ITEM_SUBCLASS_POTION)
        return "potion";
    if (proto.GetSubClass() == ITEM_SUBCLASS_BANDAGE)
        return "bandage";
    for (ItemEffectEntry const* effect : proto.Effects)
    {
        SpellInfo const* spell = effect->SpellID > 0 ? sSpellMgr->GetSpellInfo(effect->SpellID, DIFFICULTY_NONE) : nullptr;
        if (!spell || !spell->HasAuraInterruptFlag(SpellAuraInterruptFlags::Standing))
            continue;
        for (SpellEffectInfo const& part : spell->GetEffects())
        {
            if (part.ApplyAuraName == SPELL_AURA_MOD_REGEN)
                return "food";
            if (part.ApplyAuraName == SPELL_AURA_MOD_POWER_REGEN)
                return "drink";
        }
    }
    return {};
}

// The best food and drink, potion or bandage of the selected vendor the bot can use and pay for.
void Shop(Player* player, std::vector<Player*> const& bots, std::string const& what)
{
    Unit* selected = player->GetSelectedUnit();
    Creature* vendor = selected ? selected->ToCreature() : nullptr;
    if (!vendor || !vendor->IsVendor())
    {
        Say(player, "Select the vendor first.", "W\xC3\xA4hlt zuerst den H\xC3\xA4ndler aus.");
        return;
    }
    for (Player* bot : bots)
    {
        if (!bot->IsWithinDistInMap(vendor, INTERACTION_DISTANCE * 2))
        {
            player::Say(player, bot->GetName() + ": " + Text(player, "too far from the vendor.", "zu weit vom H\xC3\xA4ndler entfernt."));
            continue;
        }
        std::map<std::string_view, std::pair<remote::VendorOffer, int32>> best;
        for (remote::VendorOffer const& offer : remote::OffersOf(bot, vendor))
        {
            ItemTemplate const* proto = sObjectMgr->GetItemTemplate(offer.item);
            std::string_view const kind = proto ? ShopKind(*proto) : std::string_view{};
            bool const wanted = kind == "drink" ? what == "food" && bot->GetMaxPower(POWER_MANA) > 0 : kind == what;
            if (kind.empty() || !wanted || bot->CanUseItem(proto) != EQUIP_ERR_OK)
                continue;
            int32 const level = int32(proto->GetBaseRequiredLevel());
            auto const it = best.find(kind);
            if (it == best.end() || level > it->second.second)
                best[kind] = { offer, level };
        }
        std::string said;
        for (auto const& [kind, pick] : best)
        {
            remote::VendorOffer const& offer = pick.first;
            uint32 const have = bot->GetItemCount(offer.item, false);
            uint32 const goal = kind == "potion" ? 5 : 20;
            uint32 const bundle = std::max<uint32>(1, offer.bundle);
            uint32 const count = have >= goal ? 0 : (goal - have + bundle - 1) / bundle * bundle;
            std::string const name = ItemName(player, offer.item);
            std::string note = name + " x" + std::to_string(have);
            if (count)
            {
                uint64 const price = remote::Charge(bot, vendor, remote::ListPrice(offer.basePrice, offer.bundle, count));
                remote::BuyResult const result = remote::Buy(bot, offer, count, have + count, price);
                note = result.ok ? name + " +" + std::to_string(result.got) : name + ": " + Text(player, result.english.c_str(), result.german.c_str());
            }
            said += (said.empty() ? "" : ", ") + note;
        }
        player::Say(player, bot->GetName() + ": " + (said.empty() ? Text(player, "the vendor has nothing of that.", "der H\xC3\xA4ndler hat nichts davon.") : said));
    }
}

// The highest rank of Conjure Water or Conjure Food the bot knows. By id: the client data may carry no English names.
ai::ConjuredRankRow const* ConjureSpell(Player* bot, bool water)
{
    ai::ConjuredRankRow const* best = nullptr;
    auto const pick = [bot, &best](auto const& ranks)
    {
        for (ai::ConjuredRankRow const& row : ranks)
            if (bot->HasSpell(row.spellId))
                best = &row;
    };
    water ? pick(ai::kConjureWaterRanks) : pick(ai::kConjureFoodRanks);
    return best;
}

void StartConjure(Player* player, std::vector<Player*> const& bots, std::string const& arg)
{
    bool const water = arg.starts_with("water");
    uint32 count = 0;
    if (!Number(arg.substr(arg.find(' ') + 1), 10, count) || !count || count > 80)
        count = 20;
    for (Player* bot : bots)
    {
        ai::ConjuredRankRow const* spell = ConjureSpell(bot, water);
        uint32 const item = spell ? spell->itemId : 0;
        if (!item)
        {
            if (bots.size() == 1)
                player::Say(player, bot->GetName() + ": " + Text(player, "cannot conjure that.", "kann das nicht herbeizaubern."));
            continue;
        }
        std::erase_if(s_conjures, [bot](Conjure const& one) { return one.bot == bot->GetGUID(); });
        s_conjures.push_back({ bot->GetGUID(), player->GetGUID(), water, item, count });
    }
}

// Conjures until there is enough, opens the trade window and puts the stacks in. True when the job is over.
bool Step(Conjure& job, uint32 diff)
{
    Player* bot = BotMgr::Instance().FindBot(job.bot);
    Player* player = ObjectAccessor::FindConnectedPlayer(job.player);
    if (!bot || !player || !bot->IsInWorld() || !player->IsInWorld() || !bot->IsAlive() || job.leftMs <= diff)
        return true;
    job.leftMs -= diff;
    if (bot->IsInCombat() || bot->IsNonMeleeSpellCast(false) || bot->isMoving())
        return false;
    if (!job.trading && bot->GetItemCount(job.item, false) < job.want)
    {
        ai::ConjuredRankRow const* spell = ConjureSpell(bot, job.water);
        if (!spell)
            return true;
        bot->CastSpell(bot, spell->spellId, false);
        return false;
    }
    if (!job.trading)
    {
        if (bot->GetMapId() != player->GetMapId() || bot->GetDistance(player) > INTERACTION_DISTANCE || bot->GetTradeData() || player->GetTradeData())
            return false;
        std::string code, detail, name;
        job.trading = trade::Request(player, bot, code, detail, name);
        return false;
    }
    TradeData* trade = bot->GetTradeData();
    if (!trade || trade->GetTrader() != player)
        return true;
    uint8 free = 0;
    uint32 left = job.want;
    auto const offer = [&](Item* item)
    {
        if (!item || item->GetEntry() != job.item || !left || free >= TRADE_SLOT_TRADED_COUNT || item->IsInTrade())
            return;
        trade->SetItem(TradeSlots(free++), item);
        left -= std::min(left, item->GetCount());
    };
    for (uint8 slot = INVENTORY_SLOT_ITEM_START; slot < INVENTORY_SLOT_ITEM_START + bot->GetInventorySlotCount(); ++slot)
        offer(bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot));
    for (uint8 bag = INVENTORY_SLOT_BAG_START; bag < INVENTORY_SLOT_BAG_END; ++bag)
        if (Bag* container = bot->GetBagByPos(bag))
            for (uint32 slot = 0; slot < container->GetBagSize(); ++slot)
                offer(container->GetItemByPos(uint8(slot)));
    return true;
}

// The nearest living enemy that would fight the group anyway.
Unit* EnemyNear(Player* player)
{
    std::list<Unit*> found;
    Trinity::AnyUnfriendlyUnitInObjectRangeCheck check(player, player, kAggressiveYards);
    Trinity::UnitListSearcher searcher(player, found, check);
    Cell::VisitAllObjects(player, searcher, kAggressiveYards);
    Unit* best = nullptr;
    for (Unit* unit : found)
        if (unit->IsCreature() && unit->IsAlive() && !unit->IsCritter() && unit->IsHostileTo(player) && player->IsValidAttackTarget(unit) &&
            player->IsWithinLOSInMap(unit) && (!best || player->GetDistance(unit) < player->GetDistance(best)))
            best = unit;
    return best;
}

void SetPassive(Player* bot, bool on)
{
    PlayerbotAI* ai = AiOf(bot);
    if (!ai || ai->HasStrategy("passive", BotState::BOT_STATE_NON_COMBAT) == on)
        return;
    char const* const change = on ? "+passive" : "-passive";
    ai->ChangeStrategy(change, BotState::BOT_STATE_COMBAT);
    ai->ChangeStrategy(change, BotState::BOT_STATE_NON_COMBAT);
}

void SetStance(Player* player, std::vector<Player*> const& bots, std::string const& stance)
{
    s_leaders[player->GetGUID()].stance = stance;
    for (Player* bot : bots)
        SetPassive(bot, stance == "passive" && bot->getAttackers().empty());
}

void Keep(Player* player, Leader& leader)
{
    std::vector<Player*> const bots = GroupBots(player);
    if (leader.stance == "passive")
    {
        for (Player* bot : bots)      // a passive bot still defends itself
            SetPassive(bot, bot->getAttackers().empty());
    }
    else if (leader.stance == "aggressive" && player->IsAlive() && !player->IsMounted() && !player->IsInFlight())
    {
        if (Unit* enemy = EnemyNear(player))
            for (Player* bot : bots)
                if (bot->IsAlive() && !bot->IsInCombat() && bot->IsWithinDistInMap(player, 60.0f) && !i13::IsIgnored(bot, enemy->GetGUID()))
                {
                    h3::OrderSpec spec;
                    spec.verb = "attack";
                    spec.unit = enemy->GetGUID();
                    std::string code, detail;
                    uint32 seq = 0;
                    h3::QueueOrder(bot, spec, code, detail, seq);
                }
    }
    Group* group = player->GetGroup();
    for (auto& [icon, entry] : leader.icons)
    {
        if (entry.role != "cc" || !group)
            continue;
        ObjectGuid const unit = group->GetTargetIcon(uint8(icon));
        if (unit == entry.applied)
            continue;
        Player* bot = BotMgr::Instance().FindBot(entry.bot);
        if (!unit.IsEmpty() && bot && group->IsMember(bot->GetGUID()))
            RunBotLine(player, "cc " + std::string(kIcons[icon]) + " " + bot->GetName());
        entry.applied = unit;
    }
}

class tortoisebots_ext_legacy_orders : public WorldScript
{
public:
    tortoisebots_ext_legacy_orders() : WorldScript("tortoisebots_ext_legacy_orders") { }

    void OnUpdate(uint32 diff) override
    {
        _wait += diff;
        if (_wait < kTickMs)
            return;
        uint32 const passed = _wait;
        _wait = 0;
        for (auto it = s_leaders.begin(); it != s_leaders.end();)
        {
            Player* player = ObjectAccessor::FindConnectedPlayer(it->first);
            if (!player)
            {
                it = s_leaders.erase(it);
                continue;
            }
            if (player->IsInWorld())
                Keep(player, it->second);
            ++it;
        }
        std::erase_if(s_conjures, [passed](Conjure& job) { return Step(job, passed); });
    }

private:
    uint32 _wait = 0;
};

// Orders that need no bot by name. False: the order is for bots.
bool CarryForGroup(Player* player, Order const& order)
{
    switch (order.what)
    {
        case Do::Place:
            Place(player, order.arg);
            return true;
        case Do::Run:
            Run(player, order.arg);
            return true;
        case Do::Ignore:
            Ignore(player);
            return true;
        case Do::IgnoreClear:
            i13::Clear(player->GetGUID());
            Say(player, "Your bots attack every enemy again.", "Eure Bots greifen wieder jeden Gegner an.");
            return true;
        case Do::MainTank:
            MainTank(player, order.arg);
            return true;
        case Do::ClearTanks:
            ClearTanks(player);
            return true;
        case Do::AssignList:
            AssignList(player);
            return true;
        case Do::AssignClear:
            for (int icon = 0; icon < int(kIcons.size()); ++icon)
                Unassign(player, icon);
            return true;
        case Do::Gear:
            HandleGearChoice(player, order.arg);
            return true;
        case Do::Tactics:
            HandleTactics(player, order.arg);
            return true;
        case Do::GatherAll:      // whispered to one bot, meant for the group
            Strategies(GroupBots(player), order.arg == "on" ? "nc +gather" : "nc -gather");
            return true;
        default:
            return false;
    }
}

void EngineAction(Player* player, Player* bot, std::string const& action)
{
    if (PlayerbotAI* ai = AiOf(bot))
        ai->DoSpecificAction(action, ai::Event(action, std::string(), player), true);
}

// One order for these bots. False: no order of the panels.
bool Carry(Player* player, std::vector<Player*> const& bots, Order const& order, bool one)
{
    if (order.what == Do::None)
        return false;
    if (CarryForGroup(player, order))
        return true;
    if (bots.empty())
    {
        Say(player, "None of your bots is in your group.", "Keiner Eurer Bots ist in Eurer Gruppe.");
        return true;
    }
    switch (order.what)
    {
        case Do::Target:
            if (one)
                Each(player, bots, order.arg);
            else
            {
                std::vector<std::string> lines;
                action::RunForPlayer(player, order.arg, {}, lines);
                for (std::string const& line : lines)
                    if (std::string const why = ErrorOf(line); !why.empty())
                        player::Say(player, "TortoiseBots: " + why);
            }
            break;
        case Do::Each:
            Each(player, bots, order.arg);
            break;
        case Do::Strategy:
            Strategies(bots, order.arg);
            break;
        case Do::Engine:
            for (Player* bot : bots)
                EngineAction(player, bot, order.arg);
            break;
        case Do::Share:
            for (Player* bot : bots)
                EngineAction(player, bot, "auto share quest");
            break;
        case Do::Tell:
            Tell(player, bots, order.arg);
            break;
        case Do::Object:
            // An object of the world first; a bot that finds none uses the item of that name.
            for (Player* bot : bots)
                if (!tbhost::objuse::HandleChat(bot, player, bots.size() > 1, order.arg))
                    Tell(player, { bot }, order.arg);
            break;
        case Do::CraftList:
            Tell(player, bots, "craft ?");
            break;
        case Do::HealMe:
            Tell(player, bots, order.arg == "on" ? "focus heal +" + player->GetName() : std::string("focus heal none"));
            break;
        case Do::Summon:
            for (Player* bot : bots)
                for (std::string const& line : RunBotLine(player, "summon " + bot->GetName()))
                    if (Refused(line))
                        player::Say(player, line);
            break;
        case Do::Stance:
            SetStance(player, bots, order.arg);
            break;
        case Do::Spacing:
            if (float const yards = SpacingYards(order.arg); yards > 0.0f)
                for (Player* bot : bots)
                    SetFloat(bot, "spread distance", nullptr, yards);
            break;
        case Do::Distance:
            if (uint32 yards = 0; Number(order.arg, 10, yards))
                for (Player* bot : bots)
                    for (char const* kind : { "follow", "followraid" })
                        SetFloat(bot, "range", kind, float(std::clamp<uint32>(yards, 1, 30)));
            break;
        case Do::Formation:
            if (std::string_view const name = FormationName(order.arg); !name.empty())
                for (Player* bot : bots)
                    if (PlayerbotAI* ai = AiOf(bot))
                        ai->DoSpecificAction("formation", ai::Event("formation", std::string(name), player), true);
            break;
        case Do::Cc:
            Cc(player, bots, order.arg);
            break;
        case Do::Assign:
            Assign(player, bots, order.arg);
            break;
        case Do::GearText:
            GearText(player, bots);
            break;
        case Do::Mount:
            for (Player* bot : bots)
            {
                EngineAction(player, bot, "mount");
                if (one && !bot->IsMounted() && !bot->IsNonMeleeSpellCast(false))
                    player::Say(player, bot->GetName() + ": " + Text(player, "cannot mount here.", "kann hier nicht aufsitzen."));
            }
            break;
        case Do::Dismount:
            for (Player* bot : bots)
                if (PlayerbotAI* ai = AiOf(bot); ai && bot->IsMounted())
                    ai->Unmount();
            break;
        case Do::Sit:
        case Do::Stand:
            for (Player* bot : bots)
                if (bot->IsAlive() && !bot->IsInCombat() && !bot->IsMounted())
                    bot->SetStandState(order.what == Do::Sit ? UNIT_STAND_STATE_SIT : UNIT_STAND_STATE_STAND);
            break;
        case Do::Conjure:
            StartConjure(player, bots, order.arg);
            break;
        case Do::Shop:
            Shop(player, bots, order.arg);
            break;
        default:
            return false;
    }
    return true;
}

bool Takes(Player* player, Player* bot)
{
    return player::CallerVerdict(player, bot, player::Tier::Tactical) != player::Verdict::NotYours;
}
}

std::vector<Player*> GroupBots(Player* player)
{
    std::vector<Player*> out;
    Group* group = player ? player->GetGroup() : nullptr;
    if (!group)
        return out;
    for (GroupReference const& ref : group->GetMembers())
        if (Player* bot = ref.GetSource(); bot && bot != player && bot->IsInWorld() && BotMgr::Instance().IsBot(bot->GetGUID()) && Takes(player, bot))
            out.push_back(bot);
    return out;
}

void HandleOrder(Player* player, std::string_view text)
{
    // A whole `.bot ...` line, as the panels send it where the chat box is locked.
    if (text.starts_with(".bot "))
    {
        player::Dispatch(player, text.substr(5));
        return;
    }
    std::string line(text);
    StripAll(line);
    Carry(player, GroupBots(player), ReadOrder(line), false);
}

bool HandlePartyLine(Player* player, std::string_view text)
{
    std::string line(text);
    bool const toAll = StripAll(line);
    Order const order = ReadOrder(line);
    if (!PartyLineIsOurs(order, toAll))
        return false;
    std::vector<Player*> const bots = GroupBots(player);
    return !bots.empty() && Carry(player, bots, order, false);
}

bool OrderBot(Player* player, Player* bot, std::string_view text)
{
    Order const order = ReadOrder(text);
    return order.what != Do::None && Takes(player, bot) && Carry(player, { bot }, order, true);
}

void AddOrderScripts()
{
    new tortoisebots_ext_legacy_orders();
}
}

#endif
