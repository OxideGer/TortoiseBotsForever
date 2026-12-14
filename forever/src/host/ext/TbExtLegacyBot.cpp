// The bot window of the older panels: the list, one bot's details, gear and quests, the account's characters, and the window's
// orders for one bot (CMD). The reports read only; every order goes through the same rights check as `.bot`.
#include "host/TbCoreGlue.h"
#include "host/ext/TbExt.h"

#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1

#include "host/ext/TbExtBuildPure.h"
#include "host/ext/TbExtLegacy.h"
#include "host/ext/TbExtLegacyFinderPure.h"
#include "host/ext/TbExtLegacyOrdersPure.h"
#include "host/ext/TbExtRemote.h"
#include "host/ext/TbExtText.h"

#include "TbBotMgr.h"
#include "host/TbBackpackSlots.h"
#include "host/TbCharStore.h"
#include "host/TbHostObjectUse.h"
#include "host/TbOrdersApi.h"
#include "host/TbQuestHelpers.h"
#include "host/TbTalents.h"
#include "host/player/TbPlayerCmd.h"
#include "runtime/HireLifecycle.h"

#include "Bag.h"
#include "CharacterCache.h"
#include "Group.h"
#include "Item.h"
#include "ObjectAccessor.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "QuestDef.h"
#include "RestMgr.h"
#include "ScriptMgr.h"
#include "WorldSession.h"

#include "PlayerbotAIStorage.h"
#include "playerbot/AiFactory.h"

#include <algorithm>
#include <map>
#include <utility>

namespace TortoiseBots::ext::legacy
{
namespace
{
// What each bot was told to prefer; forgotten when it logs out, like the choice itself. World thread only.
std::map<ObjectGuid, std::map<std::string, std::string>> s_picks;

constexpr uint32 kFlagOffline = 1;       // ROSTER_REQ: list the ones that are logged out too

std::string Num(uint64 value) { return std::to_string(value); }
std::string Num(uint32 value) { return std::to_string(value); }
std::string Num(int32 value) { return std::to_string(value); }

std::string ClassWord(uint8 id)
{
    static constexpr char const* words[] = { "", "WARRIOR", "PALADIN", "HUNTER", "ROGUE", "PRIEST", "", "SHAMAN", "MAGE", "WARLOCK", "", "DRUID" };
    return id < std::size(words) && *words[id] ? words[id] : "UNKNOWN";
}

std::string RaceWord(uint8 id)
{
    static constexpr char const* words[] = { "", "HUMAN", "ORC", "DWARF", "NIGHTELF", "UNDEAD", "TAUREN", "GNOME", "TROLL", "GOBLIN", "BLOODELF", "DRAENEI" };
    return id < std::size(words) && *words[id] ? words[id] : "UNKNOWN";
}

std::string RoleWord(uint8 role)
{
    return role == kTank ? "TANK" : role == kHealer ? "HEALER" : role == kDamage ? "DPS" : "UNKNOWN";
}

struct SpecRow
{
    uint32 id;
    uint8 classId;
    int8 tab;
    uint8 role;
};

// The ids the client knows the specs by. A druid's second tree is both the bear's and the cat's.
constexpr SpecRow kSpecs[] = {
    { 71, CLASS_WARRIOR, 0, kDamage }, { 72, CLASS_WARRIOR, 1, kDamage }, { 73, CLASS_WARRIOR, 2, kTank },
    { 65, CLASS_PALADIN, 0, kHealer }, { 66, CLASS_PALADIN, 1, kTank }, { 70, CLASS_PALADIN, 2, kDamage },
    { 253, CLASS_HUNTER, 0, kDamage }, { 254, CLASS_HUNTER, 1, kDamage }, { 255, CLASS_HUNTER, 2, kDamage },
    { 259, CLASS_ROGUE, 0, kDamage }, { 260, CLASS_ROGUE, 1, kDamage }, { 261, CLASS_ROGUE, 2, kDamage },
    { 256, CLASS_PRIEST, 0, kHealer }, { 257, CLASS_PRIEST, 1, kHealer }, { 258, CLASS_PRIEST, 2, kDamage },
    { 262, CLASS_SHAMAN, 0, kDamage }, { 263, CLASS_SHAMAN, 1, kDamage }, { 264, CLASS_SHAMAN, 2, kHealer },
    { 62, CLASS_MAGE, 0, kDamage }, { 63, CLASS_MAGE, 1, kDamage }, { 64, CLASS_MAGE, 2, kDamage },
    { 265, CLASS_WARLOCK, 0, kDamage }, { 266, CLASS_WARLOCK, 1, kDamage }, { 267, CLASS_WARLOCK, 2, kDamage },
    { 102, CLASS_DRUID, 0, kDamage }, { 103, CLASS_DRUID, 1, kDamage }, { 104, CLASS_DRUID, 1, kTank }, { 105, CLASS_DRUID, 2, kHealer },
};

uint32 SpecOf(uint8 classId, int tab, uint8 role)
{
    uint32 found = 0;
    for (SpecRow const& row : kSpecs)
        if (row.classId == classId && row.tab == tab && (!found || row.role == role))
            found = row.id;
    return found;
}

uint32 SpecOf(Player* bot)
{
    return bot->GetLevel() < 10 ? 0 : SpecOf(bot->GetClass(), AiFactory::GetPlayerSpecTab(bot), RoleOf(bot));
}

// The bot this player may look at: his own, or one of his group.
Player* Shown(Player* player, Fields const& fields, uint32& low)
{
    if (fields.empty() || !Number(fields[0], 10, low))
        return nullptr;
    Player* bot = BotMgr::Instance().FindBot(ObjectGuid::Create<HighGuid::Player>(low));
    if (!bot || !bot->IsInWorld())
        return nullptr;
    Group const* group = player->GetGroup();
    return IsMine(player, bot->GetGUID()) || (group && group->IsMember(bot->GetGUID())) ? bot : nullptr;
}

void SendRoster(Player* player, uint32 seq, Fields const& fields)
{
    uint32 flags = 0;
    if (!fields.empty())
        Number(fields[0], 10, flags);
    Group const* group = player->GetGroup();
    Fields out(1);
    for (ObjectGuid const& guid : MyRoster(player))
    {
        CharacterCacheEntry const* entry = sCharacterCache->GetCharacterCacheByGuid(guid);
        Player* bot = BotMgr::Instance().FindBot(guid);
        bool const online = bot && bot->IsInWorld();
        if (!entry || (!online && !(flags & kFlagOffline)))
            continue;
        uint8 role = 0;
        uint32 spec = 0;
        if (online)
        {
            role = RoleOf(bot);
            spec = SpecOf(bot);
        }
        else
        {
            std::string const note = store::Get(player->GetGUID().GetCounter(), "role", Num(uint64(guid.GetCounter())));
            uint32 known = 0, tab = 0;
            if (std::size_t const colon = note.find(':'); colon != std::string::npos && Number(note.substr(0, colon), 10, known) &&
                Number(note.substr(colon + 1), 10, tab))
            {
                role = OneRole(uint8(known));
                spec = tab ? SpecOf(entry->Class, int(tab) - 1, role) : 0;
            }
        }
        uint32 const mana = online ? uint32(bot->GetMaxPower(POWER_MANA)) : 0;
        out.push_back(Num(uint64(guid.GetCounter())) + "," + entry->Name + "," + Num(uint32(entry->Level)) + "," + ClassWord(entry->Class) + "," +
            RaceWord(entry->Race) + "," + RoleWord(role) + "," + (online ? Num(uint32(bot->GetZoneId())) : std::string("-")) + "," +
            (online ? "1" : "0") + "," + Num(online ? uint32(bot->GetHealthPct()) : 0u) + "," +
            Num(mana ? uint32(100ull * uint32(bot->GetPower(POWER_MANA)) / mana) : 0u) + "," +
            (online && bot->GetMap() == player->GetMap() ? Num(uint32(bot->GetDistance(player))) : std::string("-1")) + ",-,-,0,-," +
            (bot ? "1" : "0") + "," + (IsSaved(player, guid) ? "1" : "0") + "," + (group && group->IsMember(guid) ? "1" : "0") + "," + Num(spec));
    }
    out[0] = Num(uint32(out.size() - 1));
    Answer(player, seq, "ROSTER_RESP", out);
}

void SendDetail(Player* player, uint32 seq, Fields const& fields)
{
    uint32 low = 0;
    Player* bot = Shown(player, fields, low);
    Fields out = { Num(low) };
    if (bot)
    {
        auto const add = [&out](char const* key, std::string const& value) { out.push_back(std::string(key) + "=" + value); };
        add("name", bot->GetName());
        add("level", Num(uint32(bot->GetLevel())));
        add("class", ClassWord(bot->GetClass()));
        add("race", RaceWord(bot->GetRace()));
        add("hp", Num(uint64(bot->GetHealth())));
        add("hp_max", Num(uint64(bot->GetMaxHealth())));
        add("mana", Num(int32(bot->GetPower(POWER_MANA))));
        add("mana_max", Num(int32(bot->GetMaxPower(POWER_MANA))));
        add("map", Num(uint32(bot->GetMapId())));
        add("pos_x", Num(int32(bot->GetPositionX())));
        add("pos_y", Num(int32(bot->GetPositionY())));
        add("pos_z", Num(int32(bot->GetPositionZ())));
        add("zone_id", Num(uint32(bot->GetZoneId())));
        add("area_id", Num(uint32(bot->GetAreaId())));
        add("indoors", bot->IsOutdoors() ? "0" : "1");
        add("role", RoleWord(RoleOf(bot)));
        add("spec_id", Num(SpecOf(bot)));
        add("xp", Num(uint32(bot->GetXP())));
        add("xp_for_level", Num(uint32(bot->GetXPForNextLevel())));
        add("rest_xp", Num(uint32(bot->GetRestMgr().GetRestBonus(REST_TYPE_XP))));
        add("last_rule", "-");
        add("intent_depth", "0");
    }
    Answer(player, seq, "BOT_DETAIL_RESP", out);
}

void SendGear(Player* player, uint32 seq, Fields const& fields)
{
    uint32 low = 0;
    Player* bot = Shown(player, fields, low);
    if (!bot)
        return Answer(player, seq, "GEAR_RESP", { Num(low) });
    auto const durability = [](Item const* item)
    {
        uint32 const most = *item->m_itemData->MaxDurability;
        return most ? 100 * uint32(*item->m_itemData->Durability) / most : 100;
    };
    auto const bonuses = [](Item const* item)
    {
        std::string out;
        for (int32 id : item->GetBonusListIDs())
            out += (out.empty() ? "" : ":") + std::to_string(id);
        return out;
    };
    uint32 levels = 0, worn = 0, free = 0;
    Fields rows;
    for (uint8 slot = EQUIPMENT_SLOT_START; slot < EQUIPMENT_SLOT_END; ++slot)
        if (Item const* item = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot))
        {
            if (slot != EQUIPMENT_SLOT_BODY && slot != EQUIPMENT_SLOT_TABARD)
            {
                levels += item->GetItemLevel(bot);
                ++worn;
            }
            rows.push_back("E," + Num(uint32(slot)) + "," + Num(item->GetEntry()) + "," + Num(uint32(item->GetItemLevel(bot))) + "," + Num(durability(item)) + "," +
                Num(uint32(item->GetEnchantmentId(PERM_ENCHANTMENT_SLOT))) + "," + bonuses(item) + "," + Num(uint32(item->GetQuality())));
        }
    auto const bagged = [&](uint32 bag, Item const* item)
    {
        if (!item)
            ++free;
        else
            rows.push_back("B," + Num(bag) + "," + Num(uint32(item->GetSlot())) + "," + Num(item->GetEntry()) + "," + Num(item->GetCount()) + "," +
                Num(uint32(item->GetQuality())) + "," + Num(uint32(item->GetItemLevel(bot))) + "," + Num(uint32(item->GetEnchantmentId(PERM_ENCHANTMENT_SLOT))) + "," +
                bonuses(item));
    };
    for (uint8 slot = INVENTORY_SLOT_ITEM_START; slot < BackpackSlotEnd(bot); ++slot)
        bagged(0, bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot));
    for (uint8 bag = INVENTORY_SLOT_BAG_START; bag < INVENTORY_SLOT_BAG_END; ++bag)
        if (Bag* container = bot->GetBagByPos(bag))
            for (uint32 slot = 0; slot < container->GetBagSize(); ++slot)
                bagged(uint32(bag - INVENTORY_SLOT_BAG_START) + 1, container->GetItemByPos(uint8(slot)));
    Fields out = { Num(low), Num(worn ? levels / worn : 0u), Num(uint64(bot->GetMoney())), Num(free) };
    out.insert(out.end(), rows.begin(), rows.end());
    Answer(player, seq, "GEAR_RESP", out);
}

void SendQuests(Player* player, uint32 seq, Fields const& fields)
{
    uint32 low = 0;
    Player* bot = Shown(player, fields, low);
    Fields out = { Num(low) };
    if (bot)
        for (QuestRow const& quest : ReadQuestLog(player, bot))
        {
            out.push_back("Q," + Num(quest.id) + "," + Num(quest.status) + "," + Num(quest.level) + "," + quest.title);
            for (QuestGoal const& goal : quest.goals)
                out.push_back("O," + Num(goal.id) + "," + Num(std::min(goal.have, goal.need)) + "," + Num(goal.need) + "," + goal.text);
        }
    Answer(player, seq, "QUESTS_RESP", out);
}

void SendAlts(Player* player, uint32 seq, Fields const&)
{
    Fields out(1);
    if (QueryResult rows = TbCharStore::Query("SELECT `guid` FROM `characters` WHERE `account` = " +
        std::to_string(player->GetSession()->GetAccountId()) + " AND `deleteDate` IS NULL ORDER BY `guid`"))
        do
        {
            ObjectGuid const guid = ObjectGuid::Create<HighGuid::Player>(rows->Fetch()[0].GetUInt64());
            CharacterCacheEntry const* entry = sCharacterCache->GetCharacterCacheByGuid(guid);
            if (!entry)
                continue;
            Player* online = ObjectAccessor::FindConnectedPlayer(guid);
            bool const bot = BotMgr::Instance().IsBot(guid);
            out.push_back(Num(uint64(guid.GetCounter())) + "," + entry->Name + "," + ClassWord(entry->Class) + "," + RaceWord(entry->Race) + "," +
                Num(uint32(entry->Level)) + "," + (online ? "1," : "0,") + (bot ? "1," : "0,") + (guid == player->GetGUID() ? "1," : "0,") + (bot ? "1" : "0"));
        } while (rows->NextRow());
    out[0] = Num(uint32(out.size() - 1));
    Answer(player, seq, "ALTS_RESP", out);
}

ObjectGuid Named(Fields const& fields, std::string& name)
{
    name = fields.empty() ? std::string() : fields[0];
    return !name.empty() && normalizePlayerName(name) ? sCharacterCache->GetCharacterGuidByName(name) : ObjectGuid::Empty;
}

void Summon(Player* player, uint32, Fields const& fields)
{
    std::string name;
    ObjectGuid const guid = Named(fields, name);
    bool const away = !BotMgr::Instance().IsBot(guid);
    std::string const error = guid.IsEmpty() ? Text(player, "there is no such character.", "diesen Charakter gibt es nicht.") : CallBot(player, guid);
    if (error.empty())
        Push(player, "good", Num(uint64(guid.GetCounter())), away ? "login_submitted" : "summoned", name);
    else
        Push(player, "warn", Num(uint64(guid.GetCounter())), "summon_failed", name + ": " + error);
}

void LogOut(Player* player, uint32, Fields const& fields)
{
    std::string name;
    ObjectGuid const guid = Named(fields, name);
    Player* bot = BotMgr::Instance().FindBot(guid);
    std::string const error = bot && IsMine(player, guid) ? SendAway(player, bot) :
        Text(player, "no bot of yours has that name.", "keiner Eurer Bots hei\xC3\x9Ft so.");
    Push(player, error.empty() ? "good" : "warn", Num(uint64(guid.GetCounter())), error.empty() ? "logged_out" : "logout_failed",
        error.empty() ? name : name + ": " + error);
}

// ---- the window's orders ----
void Whisper(Player* player, Player* bot, std::string const& english, std::string const& german)
{
    bot->Whisper(Text(player, english.c_str(), german.c_str()), LANG_UNIVERSAL, player);
}

// Runs a `.bot` line for the window: silent when it worked, the reason when not.
bool Ran(Player* player, std::string const& line)
{
    bool ok = true;
    for (std::string const& said : RunBotLine(player, line))
        if (said.find("refused") != std::string::npos)
        {
            player::Say(player, said);
            ok = false;
        }
    return ok;
}

void Equip(Player* player, Player* bot, uint32 entry)
{
    Item* item = nullptr;
    remote::ForEachBagSlot(bot, [&item, entry](Item* one) { if (one && one->GetEntry() == entry && !item) item = one; });
    if (!item)
        return Whisper(player, bot, "I do not carry that.", "Das habe ich nicht dabei.");
    uint16 dest = 0;
    InventoryResult const result = bot->IsInCombat() ? EQUIP_ERR_NOT_IN_COMBAT : bot->CanEquipItem(NULL_SLOT, dest, item, true);
    if (result != EQUIP_ERR_OK)
        return Whisper(player, bot, "I cannot wear that now.", "Das kann ich gerade nicht anlegen.");
    bot->SwapItem(item->GetPos(), dest);
}

void ShareQuest(Player* player, Player* bot, uint32 quest)
{
    if (!bot->GetGroup() || !bot->CanShareQuest(quest))
        return Whisper(player, bot, "I cannot share that quest.", "Diese Quest kann ich nicht teilen.");
    tbhost::quest::PushToParty(bot, quest);
}

void DropQuest(Player* player, Player* bot, uint32 quest)
{
    if (bot->FindQuestSlot(quest) >= MAX_QUEST_LOG_SIZE)
        return Whisper(player, bot, "I do not have that quest.", "Diese Quest habe ich nicht.");
    tbhost::quest::RemoveFromLog(bot, quest);
}

std::uint64_t Key(Player const* player) { return player->GetGUID().GetCounter(); }

std::vector<std::vector<build::Talent>> Tree(uint8 classId)
{
    std::vector<build::Talent> talents;
    for (talents::TreeTalent const& one : talents::TalentsOfClass(classId))
        talents.push_back({ one.node, one.tab, one.row, one.column, std::uint8_t(std::min<uint32>(one.maxRank, 9)) });
    return build::Sorted(talents);
}

void ForgetBuild(Player* player, Player* bot)
{
    talents::SetOwnBuild(bot->GetGUID().GetCounter(), {});
    store::Erase(Key(player), "build", Num(uint64(bot->GetGUID().GetCounter())));
}

bool SetSpec(Player* player, Player* bot, SpecRow const& spec)
{
    h3::RoleSpecWrite write;
    write.roleSet = true;
    write.role = spec.role;
    write.specTab = spec.tab;
    write.lasting = true;
    bool now = false;
    std::string code, detail;
    if (h3::RoleHeldByFeature(bot))
        detail = Text(player, "my role is fixed until the dungeon ends.", "meine Rolle steht bis zum Ende des Dungeons fest.");
    else if (h3::ApplyRoleSpec(bot, write, now, code, detail))
    {
        NoteRole(player, bot->GetGUID());
        return true;
    }
    player::Say(player, bot->GetName() + ": " + detail);
    return false;
}

void Learn(Player* player, Player* bot, std::string_view link)
{
    build::Points points;
    switch (build::ReadLink(link, bot->GetClass(), points))
    {
        case build::Read::OtherClass:
            return Whisper(player, bot, "That build is for another class.", "Diese Talente sind f\xC3\xBCr eine andere Klasse.");
        case build::Read::NoLink:
        case build::Read::Broken:
            return Whisper(player, bot, "I cannot read that link.", "Diesen Link kann ich nicht lesen.");
        case build::Read::Ok:
            break;
    }
    std::vector<uint32> const steps = build::Steps(points, Tree(bot->GetClass()));
    if (steps.empty())
        return Whisper(player, bot, "That build does not fit my talents.", "Diese Verteilung passt nicht zu meinen Talenten.");
    if (bot->GetLevel() < 10)
        return Whisper(player, bot, "I get talents from level 10 on.", "Talente bekomme ich ab Stufe 10.");
    if (bot->IsInCombat())
        return Whisper(player, bot, "Not while I am in combat.", "Nicht, w\xC3\xA4hrend ich im Kampf bin.");
    int const main = build::MainTab(points);
    uint8 const role = RoleOf(bot);
    SpecRow const* spec = nullptr;
    for (SpecRow const& row : kSpecs)
        if (row.classId == bot->GetClass() && row.tab == main && (!spec || row.role == role))
            spec = &row;
    talents::SetOwnBuild(bot->GetGUID().GetCounter(), steps);
    if (spec && !SetSpec(player, bot, *spec))
        return talents::SetOwnBuild(bot->GetGUID().GetCounter(), {});
    store::Set(Key(player), "build", Num(uint64(bot->GetGUID().GetCounter())), build::WriteDigits(points));
    talents::TalentsReport const report = talents::Apply(bot, true);
    if (!report.respecced)
        return Whisper(player, bot, "I could not learn that build.", "Ich konnte diese Talente nicht lernen.");
    Whisper(player, bot, "Done: " + std::to_string(report.spent) + " talent points.", "Fertig: " + std::to_string(report.spent) + " Talentpunkte.");
}

void TalentLink(Player* player, Player* bot)
{
    std::vector<std::vector<build::Talent>> const tree = Tree(bot->GetClass());
    build::Points points(tree.size());
    for (talents::SpentTalent const& one : talents::ReadSpentTalents(bot))
        for (std::size_t tab = 0; tab < tree.size(); ++tab)
            for (std::size_t i = 0; i < tree[tab].size(); ++i)
                if (tree[tab][i].node == one.node)
                {
                    if (points[tab].size() <= i)
                        points[tab].resize(i + 1);
                    points[tab][i] = std::uint8_t(std::min<uint32>(one.rank, 9));
                }
    if (build::WriteDigits(points).empty())
        return Whisper(player, bot, "I have no talents yet.", "Ich habe noch keine Talente.");
    bot->Whisper(build::WriteLink(bot->GetClass(), points), LANG_UNIVERSAL, player);
}

// The panels name a totem by one word, the totem orders by its spell.
std::string TotemName(std::string const& element, std::string const& word)
{
    static constexpr std::pair<std::string_view, std::string_view> names[] = {
        { "earth strength", "strength of earth" }, { "fire frost", "frost resistance" }, { "water mana", "mana spring" }, { "water healing", "healing stream" },
        { "water poison", "poison cleansing" }, { "water disease", "disease cleansing" }, { "water fire", "fire resistance" }, { "air grace", "grace of air" },
        { "air nature", "nature resistance" } };
    for (auto const& [key, name] : names)
        if (key == element + " " + word)
            return std::string(name);
    return word;
}

constexpr std::string_view kTotemSlots[] = { "earth", "fire", "water", "air" };
constexpr std::string_view kBlessed[] = { "warrior", "paladin", "hunter", "rogue", "priest", "shaman", "mage", "warlock", "druid" };

bool Prefer(Player* player, Player* bot, std::string const& kind, std::string const& word)
{
    std::string const name = bot->GetName();
    if (kind == "aura" || kind == "aspect")
        return Ran(player, "choice " + name + " " + kind + " " + word);
    if (kind == "demon")
        return Ran(player, "choice " + name + " pet " + word);
    if (kind == "blessing")
    {
        for (std::string_view target : kBlessed)
            if (!Ran(player, "blessing " + name + " " + std::string(target) + " " + word))
                return false;
        return true;
    }
    for (std::string_view slot : kTotemSlots)
        if (kind == slot)
            return Ran(player, "totem " + name + " " + kind + " " + TotemName(kind, word));
    Whisper(player, bot, "I know no such choice.", "Diese Auswahl kenne ich nicht.");
    return false;
}

std::vector<std::string> PreferKinds(uint8 classId)
{
    switch (classId)
    {
        case CLASS_PALADIN: return { "blessing", "aura" };
        case CLASS_SHAMAN: return { "earth", "fire", "water", "air" };
        case CLASS_HUNTER: return { "aspect" };
        case CLASS_WARLOCK: return { "demon" };
        default: return {};
    }
}

void PreferOrder(Player* player, Player* bot, std::string const& rest)
{
    std::map<std::string, std::string>& picks = s_picks[bot->GetGUID()];
    if (rest.empty())
    {
        std::string said;
        for (auto const& [kind, word] : picks)
            said += (said.empty() ? "" : ", ") + kind + " " + word;
        if (said.empty())
            return Whisper(player, bot, "I choose for myself.", "Ich w\xC3\xA4hle selbst.");
        bot->Whisper(said, LANG_UNIVERSAL, player);
        return;
    }
    if (rest == "clear")
    {
        for (std::string const& kind : PreferKinds(bot->GetClass()))
            Prefer(player, bot, kind, "auto");
        picks.clear();
        return;
    }
    std::size_t const space = rest.find(' ');
    std::string const kind = rest.substr(0, space);
    std::string const word = space == std::string::npos ? std::string("auto") : rest.substr(space + 1);
    std::vector<std::string> const kinds = PreferKinds(bot->GetClass());
    if (std::find(kinds.begin(), kinds.end(), kind) == kinds.end())
        return Whisper(player, bot, "That is nothing for my class.", "Das ist nichts f\xC3\xBCr meine Klasse.");
    if (!Prefer(player, bot, kind, word))
        return;
    if (word == "auto")
        picks.erase(kind);
    else
        picks[kind] = word;
}

void Portal(Player* player, Player* bot, std::string const& city)
{
    static constexpr std::pair<std::string_view, uint32> cities[] = { { "stormwind", 10059 }, { "ironforge", 11416 }, { "darnassus", 11419 },
        { "orgrimmar", 11417 }, { "undercity", 11418 }, { "thunderbluff", 11420 }, { "thunder bluff", 11420 } };
    for (auto const& [word, spell] : cities)
        if (word == city)
        {
            Ran(player, "service " + bot->GetName() + " portal " + std::to_string(spell));
            return;
        }
    Whisper(player, bot, "I know no portal there.", "Dorthin kenne ich kein Portal.");
}

bool MayOwn(Player* player, Player* bot)
{
    return IsMine(player, bot->GetGUID()) || player::CallerOwnerOrHirerVerdict(player, bot) == player::Verdict::Allowed;
}

// The words that belong to the bot window alone. False: none of them.
bool OwnWord(Player* player, Player* bot, std::string const& plain)
{
    std::string const line = LowerAscii(plain);
    auto const behind = [&line](std::string_view head, std::string& rest)
    {
        if (line.substr(0, head.size()) != head || (line.size() > head.size() && line[head.size()] != ' '))
            return false;
        rest = line.size() > head.size() ? line.substr(head.size() + 1) : std::string();
        return true;
    };
    std::string rest;
    uint32 number = 0;
    auto const allowed = [player, bot]
    {
        if (MayOwn(player, bot))
            return true;
        player::Say(player, bot->GetName() + ": " + Text(player, "that bot is not yours.", "dieser Bot geh\xC3\xB6rt Euch nicht."));
        return false;
    };
    if (behind("equip", rest) && Number(rest, 10, number))
    {
        if (allowed())
            Equip(player, bot, number);
    }
    else if (behind("share quest", rest) && Number(rest, 10, number))
    {
        if (allowed())
            ShareQuest(player, bot, number);
    }
    else if (behind("drop quest", rest) && Number(rest, 10, number))
    {
        if (allowed())
            DropQuest(player, bot, number);
    }
    else if (behind("setrole", rest))
    {
        if (allowed() && Ran(player, "role " + bot->GetName() + " " + rest))
        {
            ForgetBuild(player, bot);
            talents::Apply(bot, true);
            NoteRole(player, bot->GetGUID());
        }
    }
    else if (behind("setspec", rest) && Number(rest, 10, number))
    {
        for (SpecRow const& row : kSpecs)
            if (row.id == number && row.classId == bot->GetClass() && allowed())
            {
                ForgetBuild(player, bot);
                if (SetSpec(player, bot, row))
                    talents::Apply(bot, true);
            }
    }
    else if (behind("talents", rest))
    {
        if (!allowed())
            return true;
        if (rest == "link")
            TalentLink(player, bot);
        else if (rest == "apply")
        {
            ForgetBuild(player, bot);
            Ran(player, "talents " + bot->GetName() + " reset");
        }
        else if (rest.find(build::kCalculator) != std::string::npos)
            Learn(player, bot, rest);
        else
            return false;
    }
    else if (behind("prefer", rest))
    {
        if (allowed())
            PreferOrder(player, bot, rest);
    }
    else if (behind("portal", rest) && !rest.empty())
        Portal(player, bot, rest);
    else
        return false;
    return true;
}

std::vector<Player*> Addressed(Player* player, std::string const& who)
{
    std::string const word = LowerAscii(who);
    std::vector<Player*> const group = GroupBots(player);
    if (word == "all" || word == "squad")
        return group;
    std::vector<Player*> out;
    uint8 const role = RoleOfWord(word.ends_with('s') && word != "dps" ? std::string_view(word).substr(0, word.size() - 1) : std::string_view(word));
    for (Player* bot : group)
        if ((role && RoleOf(bot) == role) || LowerAscii(ClassWord(bot->GetClass())) == word)
            out.push_back(bot);
    if (out.empty() && !role)
        if (std::string name = who; normalizePlayerName(name))
            if (Player* bot = BotMgr::Instance().FindBot(sCharacterCache->GetCharacterGuidByName(name)))
                out.push_back(bot);
    return out;
}

class tortoisebots_ext_legacy_bot : public PlayerScript
{
public:
    tortoisebots_ext_legacy_bot() : PlayerScript("tortoisebots_ext_legacy_bot") { }

    void OnLogout(Player* player) override { s_picks.erase(player->GetGUID()); }
};

void Command(Player* player, uint32, Fields const& fields)
{
    if (fields.size() < 2 || fields[1].empty())
        return;
    std::string line;
    for (std::size_t i = 1; i < fields.size(); ++i)
        line += (line.empty() ? "" : " ") + fields[i];
    std::vector<Player*> const bots = Addressed(player, fields[0]);
    if (bots.empty())
        return Push(player, "warn", "0", "not_found", fields[0]);
    for (Player* bot : bots)
        if (bot->IsInWorld() && !OrderBotLine(player, bot, line))
            Push(player, "warn", Num(uint64(bot->GetGUID().GetCounter())), "bad_verb", line);
}
}

bool OrderBotLine(Player* player, Player* bot, std::string_view text)
{
    std::string const line = Tidy(text);
    return OwnWord(player, bot, line) || OrderBot(player, bot, line) || tbhost::objuse::HandleChat(bot, player, false, line);
}

// `.bot` and other commands never come here. A word the engine knows as well keeps its meaning there unless the panels mean more
// by it, so only the player who may order the bot is heard.
bool HearWhisper(Player* player, Player* bot, std::string_view text)
{
    if (player::CallerVerdict(player, bot, player::Tier::Tactical) != player::Verdict::Allowed)
        return false;
    std::string const line = Tidy(text);
    return OwnWord(player, bot, line) || OrderBot(player, bot, line);
}

void RestoreBuild(Player* player, ObjectGuid const& guid)
{
    CharacterCacheEntry const* entry = sCharacterCache->GetCharacterCacheByGuid(guid);
    build::Points points;
    if (entry && build::ReadDigits(store::Get(Key(player), "build", Num(uint64(guid.GetCounter()))), points) == build::Read::Ok)
        talents::SetOwnBuild(guid.GetCounter(), build::Steps(points, Tree(entry->Class)));
}

void AddBotPages()
{
    new tortoisebots_ext_legacy_bot();
    Register("ROSTER_REQ", &SendRoster);
    Register("BOT_DETAIL_REQ", &SendDetail);
    Register("GEAR_REQ", &SendGear);
    Register("QUESTS_REQ", &SendQuests);
    Register("ALTS_REQ", &SendAlts);
    Register("SUMMON", &Summon);
    Register("LOGOUT_REQ", &LogOut);
    Register("CMD", &Command);
}
}

#endif
