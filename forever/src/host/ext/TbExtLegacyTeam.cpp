// The companions a player keeps, as the older panels handle them: added by class, sent away and called again, saved as a group,
// deleted for good. The hire itself and the rule that a kept companion logs out instead of being deleted are the module's
// (host/hire); the saved list, the roles and the gear choice live in `tb_panel_store`.
#include "host/TbCoreGlue.h"
#include "host/ext/TbExt.h"

#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1

#include "host/ext/TbExtLegacy.h"
#include "host/ext/TbExtLegacyOrdersPure.h"
#include "host/ext/TbExtText.h"

#include "TbBotMgr.h"
#include "host/TbCharStore.h"
#include "host/TbOrdersApi.h"
#include "host/hire/TbHire.h"
#include "host/hire/TbHireProvision.h"
#include "host/hire/TbHireProvisionPure.h"
#include "host/player/TbPlayerCmd.h"
#include "runtime/HireLifecycle.h"

#include "CharacterCache.h"
#include "Group.h"
#include "Log.h"
#include "ObjectAccessor.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "ScriptMgr.h"
#include "WorldSession.h"

#include "PlayerbotAIStorage.h"

#include <algorithm>
#include <deque>
#include <set>
#include <tuple>
#include <unordered_map>

namespace TortoiseBots::ext::legacy
{
namespace store
{
namespace
{
using Key = std::tuple<std::uint64_t, std::string, std::string>;
std::map<Key, std::string> s_rows;      // world thread only
bool s_table = false;

bool Word(std::string_view text, std::size_t most)
{
    if (text.size() > most)
        return false;
    for (char c : text)
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == ' ' || c == ',' || c == ':' || c == '.' ||
            c == '-'))
            return false;
    return true;
}
}

void Load()
{
    std::set<std::string> const columns = { "owner", "kind", "name", "value" };
    if (!TbCharStore::HasColumns("tb_panel_store", columns))
        TbCharStore::Execute("CREATE TABLE IF NOT EXISTS `tb_panel_store` (`owner` bigint unsigned NOT NULL, "
            "`kind` varchar(12) CHARACTER SET ascii COLLATE ascii_bin NOT NULL, `name` varchar(32) CHARACTER SET ascii COLLATE ascii_bin NOT NULL, "
            "`value` varchar(120) CHARACTER SET ascii COLLATE ascii_bin NOT NULL DEFAULT '', PRIMARY KEY (`owner`, `kind`, `name`)) "
            "ENGINE=InnoDB DEFAULT CHARSET=utf8mb4");
    s_table = TbCharStore::HasColumns("tb_panel_store", columns);
    if (!s_table)
    {
        TC_LOG_ERROR("tortoisebots", "TortoiseBots: tb_panel_store is missing; saved companions and boss plans last until the next restart "
            "(apply forever/sql/characters/2026_12_14_00_tb_panel_store.sql)");
        return;
    }
    if (QueryResult rows = TbCharStore::Query("SELECT `owner`, `kind`, `name`, `value` FROM `tb_panel_store`"))
    {
        do
        {
            Field* fields = rows->Fetch();
            s_rows[{ fields[0].GetUInt64(), fields[1].GetString(), fields[2].GetString() }] = fields[3].GetString();
        } while (rows->NextRow());
    }
}

std::map<std::string, std::string> All(std::uint64_t owner, std::string_view kind)
{
    std::map<std::string, std::string> out;
    for (auto it = s_rows.lower_bound({ owner, std::string(kind), std::string() });
        it != s_rows.end() && std::get<0>(it->first) == owner && std::get<1>(it->first) == kind; ++it)
        out[std::get<2>(it->first)] = it->second;
    return out;
}

std::string Get(std::uint64_t owner, std::string_view kind, std::string_view name)
{
    auto const it = s_rows.find({ owner, std::string(kind), std::string(name) });
    return it == s_rows.end() ? std::string() : it->second;
}

void Set(std::uint64_t owner, std::string_view kind, std::string_view name, std::string_view value)
{
    if (!Word(kind, 12) || !Word(name, 32) || !Word(value, 120))
        return;
    std::string& row = s_rows[{ owner, std::string(kind), std::string(name) }];
    if (row == value && !row.empty())
        return;
    row = value;
    if (s_table)
        TbCharStore::ExecuteAsync("REPLACE INTO `tb_panel_store` (`owner`, `kind`, `name`, `value`) VALUES (" + std::to_string(owner) + ", '" +
            std::string(kind) + "', '" + std::string(name) + "', '" + std::string(value) + "')");
}

void Erase(std::uint64_t owner, std::string_view kind, std::string_view name)
{
    if (s_rows.erase({ owner, std::string(kind), std::string(name) }) && s_table)
        TbCharStore::ExecuteAsync("DELETE FROM `tb_panel_store` WHERE `owner` = " + std::to_string(owner) + " AND `kind` = '" + std::string(kind) +
            "' AND `name` = '" + std::string(name) + "'");
}
}

namespace
{
constexpr std::size_t kMaxKept = 80;          // of one character
constexpr uint32 kArriveMs = 90000;
constexpr uint32 kCallEveryMs = 300;

struct Arrival
{
    ObjectGuid bot, master;
    uint8 subgroup = 0;         // raid group + 1; 0 = none noted
    uint32 leftMs = kArriveMs;
};

struct Call
{
    ObjectGuid bot, master;
};

// World thread only.
std::vector<Arrival> s_arrivals;
std::deque<Call> s_calls;

std::uint64_t Key(Player const* player) { return player->GetGUID().GetCounter(); }
std::string Key(ObjectGuid const& guid) { return std::to_string(guid.GetCounter()); }

void Say(Player* player, std::string const& english, std::string const& german)
{
    player::Say(player, Text(player, english.c_str(), german.c_str()));
}

std::string NameOf(ObjectGuid const& guid)
{
    std::string name;
    sCharacterCache->GetCharacterNameByGuid(guid, name);
    return name;
}

ObjectGuid GuidOf(std::string name)
{
    return normalizePlayerName(name) ? sCharacterCache->GetCharacterGuidByName(name) : ObjectGuid::Empty;
}

bool OwnCharacter(Player const* player, ObjectGuid const& guid)
{
    return guid != player->GetGUID() && sCharacterCache->GetCharacterAccountIdByGuid(guid) == player->GetSession()->GetAccountId();
}

bool InMyGroup(Player const* player, ObjectGuid const& guid)
{
    Group const* group = player->GetGroup();
    return group && group->IsMember(guid);
}

void RestoreRole(Player* player, ObjectGuid const& guid)
{
    std::string const note = store::Get(Key(player), "role", Key(guid));
    std::size_t const colon = note.find(':');
    uint32 role = 0, tab = 0;
    if (colon == std::string::npos || !Number(note.substr(0, colon), 10, role) || !Number(note.substr(colon + 1), 10, tab))
        return;
    PlayerbotAIStorage& storage = PlayerbotAIStorage::Instance();
    if (role == 1 || role == 2 || role == 4)
    {
        storage.SetPlayerForcedRole(guid, uint8(role));
        storage.SetPlayerLastingRole(guid, uint8(role));
    }
    if (tab >= 1 && tab <= 3)
        storage.SetPlayerForcedSpecTab(guid, int8(tab - 1));
}

// A companion the hire rules would delete stays from now on.
void Keep(Player* player, ObjectGuid const& guid)
{
    if (HireLifecycle::Instance().GetMaster(guid) == player->GetGUID())
        HireLifecycle::Instance().SetKept(guid, true);
    NoteRole(player, guid);
}

bool MayRaid(Player* player)
{
    Group const* group = player->GetGroup();
    return BotMgr::Instance().RaidsEnabled() && (!group || group->IsLeader(player->GetGUID()));
}

std::vector<ObjectGuid> Matching(Player* player, std::string const& who)
{
    std::vector<ObjectGuid> out;
    if (who == "all")
    {
        for (Player* bot : MyBots(player))
            if (InMyGroup(player, bot->GetGUID()))
                out.push_back(bot->GetGUID());
    }
    else if (ObjectGuid const guid = GuidOf(who); !guid.IsEmpty() && IsMine(player, guid))
        out.push_back(guid);
    return out;
}

void NoneCalled(Player* player, std::string const& who)
{
    Say(player, "No companion of yours is called " + who + ".", "Keiner Eurer Begleiter hei\xC3\x9Ft " + who + ".");
}

void Save(Player* player, std::string const& who)
{
    bool const all = who == "all";
    std::vector<ObjectGuid> const bots = Matching(player, who);
    if (bots.empty())
    {
        if (all)
            Say(player, "None of your companions is with you.", "Keiner Eurer Begleiter ist bei Euch.");
        else
            NoneCalled(player, who);
        return;
    }
    if (all)     // the list is the group as it stands now
        for (auto const& [name, value] : store::All(Key(player), "saved"))
            store::Erase(Key(player), "saved", name);
    Group* group = player->GetGroup();
    std::string names;
    for (ObjectGuid const& guid : bots)
    {
        Keep(player, guid);
        uint32 const sub = group && group->isRaidGroup() && group->IsMember(guid) ? uint32(group->GetMemberGroup(guid)) + 1 : 0;
        store::Set(Key(player), "saved", Key(guid), std::to_string(sub));
        names += (names.empty() ? "" : ", ") + NameOf(guid);
    }
    std::string const count = std::to_string(bots.size());
    Say(player, "Saved (" + count + "): " + names, "Gespeichert (" + count + "): " + names);
}

void Unsave(Player* player, std::string const& who)
{
    uint32 removed = 0;
    ObjectGuid const one = who == "all" ? ObjectGuid::Empty : GuidOf(who);
    for (auto const& [name, value] : store::All(Key(player), "saved"))
        if (who == "all" || (!one.IsEmpty() && name == Key(one)))
        {
            store::Erase(Key(player), "saved", name);
            ++removed;
        }
    Say(player, "Taken off your saved list: " + std::to_string(removed), "Von Eurer Liste genommen: " + std::to_string(removed));
}

void Dismiss(Player* player, std::string const& who)
{
    std::vector<Player*> bots;
    if (who == "all")
    {
        bots = MyBots(player);
        for (Player* bot : GroupBots(player))
            if (std::find(bots.begin(), bots.end(), bot) == bots.end())
                bots.push_back(bot);
        std::erase_if(s_calls, [player](Call const& call) { return call.master == player->GetGUID(); });
    }
    else if (Player* bot = BotMgr::Instance().FindBot(GuidOf(who)); bot && (IsMine(player, bot->GetGUID()) ||
        player::CallerOwnerOrHirerVerdict(player, bot) == player::Verdict::Allowed))
        bots.push_back(bot);
    if (bots.empty() && who != "all")
        return NoneCalled(player, who);
    uint32 done = 0;
    for (Player* bot : bots)
        if (SendAway(player, bot).empty())
            ++done;
    Say(player, "Dismissed: " + std::to_string(done), "Entlassen: " + std::to_string(done));
}

void Delete(Player* player, std::string const& who)
{
    if (who.empty() || who == "all")
        return Say(player, "One name at a time, please.", "Bitte immer nur einen Namen angeben.");
    ObjectGuid const guid = GuidOf(who);
    if (guid.IsEmpty() || !IsMine(player, guid))
        return NoneCalled(player, who);
    HireLifecycle& hires = HireLifecycle::Instance();
    std::string const name = NameOf(guid);
    if (hires.GetMaster(guid) != player->GetGUID() && !hires.IsKept(guid))
        return Say(player, name + " is no companion you added: it is never deleted here.",
            name + " ist kein von Euch geholter Begleiter und wird hier nie gel\xC3\xB6scht.");
    for (char const* kind : { "saved", "role", "build" })
        store::Erase(Key(player), kind, Key(guid));
    bool const live = hires.IsHired(guid);
    hires.SetKept(guid, false);
    if (live)
        hires.DismissNow(guid, "deleted by its owner");
    Say(player, name + " is leaving and will be deleted.", name + " geht und wird gel\xC3\xB6scht.");
}

void List(Player* player)
{
    std::vector<ObjectGuid> const bots = MyRoster(player);
    Say(player, "Your companions: " + std::to_string(bots.size()), "Eure Begleiter: " + std::to_string(bots.size()));
    for (ObjectGuid const& guid : bots)
    {
        CharacterCacheEntry const* entry = sCharacterCache->GetCharacterCacheByGuid(guid);
        if (!entry)
            continue;
        std::string line = entry->Name + " (" + std::to_string(uint32(entry->Level)) + "), ";
        line += InMyGroup(player, guid) ? Text(player, "in your group", "in Eurer Gruppe") :
            BotMgr::Instance().FindBot(guid) ? std::string("online") : std::string("offline");
        if (IsSaved(player, guid))
            line += Text(player, ", saved", ", gespeichert");
        player::Say(player, line);
    }
}

// The saved ones that are away log in one after the other; the ones in the group come here.
void CallGroup(Player* player)
{
    std::vector<ObjectGuid> bots;
    for (ObjectGuid const& guid : MyRoster(player))
        if (IsSaved(player, guid) || InMyGroup(player, guid))
            bots.push_back(guid);
    if (bots.empty())
        return Say(player, "You have no saved companions: Save Group keeps the ones with you.",
            "Ihr habt keine gespeicherten Begleiter: 'Save Group' merkt sich die, die bei Euch sind.");
    for (ObjectGuid const& guid : bots)
        s_calls.push_back({ guid, player->GetGUID() });
    std::string const count = std::to_string(bots.size());
    Say(player, "Calling " + count + " companion(s).", "Rufe " + count + " Begleiter.");
}

// The hire words of `<class> [role] [anyclass]`, empty when this is no class.
std::string HireWords(Player* player, std::string_view args)
{
    std::string words;
    for (std::string_view rest = args; !rest.empty();)
    {
        std::size_t const end = std::min(rest.find(' '), rest.size());
        std::string const word = LowerAscii(rest.substr(0, end));
        rest.remove_prefix(std::min(end + 1, rest.size()));
        if (word.empty() || word == "anyclass")
            continue;
        if (words.empty() && !hire::ParseClassWord(word))
            return {};
        words += (words.empty() ? "" : " ") + word;
    }
    if (words.empty())
        return {};
    uint32 tier = 0;
    Number(store::Get(Key(player), "gear", "next"), 10, tier);
    tier = std::min<uint32>(tier, hire::HighestUnlockedTier(player));
    return tier && player->GetLevel() == 60 ? words + " t" + std::to_string(tier) : words;
}

// A companion of the class and role asked for that was sent away and is not on the saved list comes back instead of a new one.
ObjectGuid IdleOne(Player* player, std::string const& words)
{
    hire::HireCommandParse const wanted = hire::ParseHireCommand(words, player->GetLevel(), hire::ShamanTankEnabled());
    if (!wanted.ok || wanted.gearTier)
        return ObjectGuid::Empty;
    for (ObjectGuid const& guid : HireLifecycle::Instance().KeptOf(player->GetGUID()))
    {
        CharacterCacheEntry const* entry = sCharacterCache->GetCharacterCacheByGuid(guid);
        if (!entry || entry->Class != wanted.classId || entry->Level != player->GetLevel() || IsSaved(player, guid) ||
            HireLifecycle::Instance().IsHired(guid) || BotMgr::Instance().IsBot(guid))
            continue;
        std::string const note = store::Get(Key(player), "role", Key(guid));
        if (wanted.roleWordGiven && note.substr(0, note.find(':')) != std::to_string(uint32(wanted.role)))
            continue;
        return guid;
    }
    return ObjectGuid::Empty;
}

bool Add(Player* player, std::string_view args)
{
    std::string const words = HireWords(player, args);
    if (words.empty())
        return false;
    if (ObjectGuid const idle = IdleOne(player, words); !idle.IsEmpty() && CallBot(player, idle).empty())
    {
        Say(player, NameOf(idle) + " comes back to you.", NameOf(idle) + " kommt zu Euch zur\xC3\xBC" "ck.");
        return true;
    }
    if (HireLifecycle::Instance().KeptOf(player->GetGUID()).size() >= kMaxKept)
    {
        Say(player, "You keep the most companions allowed. Delete one you no longer need.",
            "Ihr habt die H\xC3\xB6" "chstzahl an Begleitern. L\xC3\xB6scht einen, den Ihr nicht mehr braucht.");
        return true;
    }
    player::HireForGood(player, words);
    return true;
}

// True when the arrival is over: the bot is in the group, in its raid group and beside its master.
bool Arrive(Arrival& one, uint32 diff)
{
    Player* master = ObjectAccessor::FindConnectedPlayer(one.master);
    if (!master || one.leftMs <= diff)
        return true;
    one.leftMs -= diff;
    Player* bot = BotMgr::Instance().FindBot(one.bot);
    if (!bot || !bot->IsInWorld() || !master->IsInWorld() || master->IsBeingTeleported() || master->IsInFlight() || bot->IsBeingTeleported())
        return false;
    Group* group = master->GetGroup();
    if (!group || !group->IsMember(one.bot))
    {
        if (!bot->GetGroup())
            BotMgr::Instance().GroupWith(one.bot, one.master, MayRaid(master));
        return false;
    }
    HireLifecycle::Instance().MarkGrouped(one.bot);
    if (one.subgroup && group->isRaidGroup() && group->GetMemberGroup(one.bot) != one.subgroup - 1 &&
        group->HasFreeSlotSubGroup(uint8(one.subgroup - 1)))
        group->ChangeMembersGroup(one.bot, uint8(one.subgroup - 1));
    if (!bot->IsWithinDistInMap(master, 40.0f))
        RunBotLine(master, "summon " + bot->GetName());
    return true;
}

class tortoisebots_ext_legacy_team : public WorldScript
{
public:
    tortoisebots_ext_legacy_team() : WorldScript("tortoisebots_ext_legacy_team") { }

    void OnStartup() override
    {
        if (BotMgr::Instance().Enabled())
            store::Load();
    }

    void OnUpdate(uint32 diff) override
    {
        _call += diff;
        if (_call >= kCallEveryMs)
        {
            _call = 0;
            if (!s_calls.empty())
            {
                Call const call = s_calls.front();
                s_calls.pop_front();
                if (Player* player = ObjectAccessor::FindConnectedPlayer(call.master))
                    if (std::string const error = CallBot(player, call.bot); !error.empty())
                        player::Say(player, NameOf(call.bot) + ": " + error);
            }
        }
        _wait += diff;
        if (_wait < 1000)
            return;
        uint32 const passed = _wait;
        _wait = 0;
        std::erase_if(s_arrivals, [passed](Arrival& one) { return Arrive(one, passed); });
    }

private:
    uint32 _call = 0;
    uint32 _wait = 0;
};
}

// "<role>:<spec tab + 1>": what the kit of a companion is built from when it logs in again.
void NoteRole(Player* player, ObjectGuid const& guid)
{
    PlayerbotAIStorage const& storage = PlayerbotAIStorage::Instance();
    uint8 role = storage.GetPlayerLastingRole(guid);
    if (!role)
        role = storage.GetPlayerForcedRole(guid);
    if (!role)
        if (Player* bot = BotMgr::Instance().FindBot(guid))
            role = h3::BotNaturalRoles(bot);
    store::Set(Key(player), "role", Key(guid), std::to_string(role) + ":" + std::to_string(int(storage.GetPlayerForcedSpecTab(guid)) + 1));
}

bool IsMine(Player* player, ObjectGuid const& guid)
{
    if (!player || guid.IsEmpty())
        return false;
    HireLifecycle const& hires = HireLifecycle::Instance();
    if (ObjectGuid const master = hires.GetMaster(guid); !master.IsEmpty())
        return master == player->GetGUID();
    if (hires.IsKept(guid))
    {
        std::vector<ObjectGuid> const kept = hires.KeptOf(player->GetGUID());
        return std::find(kept.begin(), kept.end(), guid) != kept.end();
    }
    BotMgr const& bots = BotMgr::Instance();
    if (bots.IsBot(guid) && !bots.IsPoolBot(guid) && bots.MasterOf(guid) == player->GetGUID())
        return true;
    return OwnCharacter(player, guid) && (bots.IsBot(guid) || IsSaved(player, guid));
}

bool IsSaved(Player* player, ObjectGuid const& bot)
{
    return !store::Get(Key(player), "saved", Key(bot)).empty();
}

std::vector<Player*> MyBots(Player* player)
{
    std::vector<Player*> out;
    for (ObjectGuid const& guid : BotMgr::Instance().BotGuids())
        if (IsMine(player, guid))
            if (Player* bot = BotMgr::Instance().FindBot(guid))
                out.push_back(bot);
    return out;
}

std::vector<ObjectGuid> MyRoster(Player* player)
{
    std::set<ObjectGuid> out;
    for (Player* bot : MyBots(player))
        out.insert(bot->GetGUID());
    for (Player* bot : GroupBots(player))
        out.insert(bot->GetGUID());
    for (ObjectGuid const& guid : HireLifecycle::Instance().KeptOf(player->GetGUID()))
        out.insert(guid);
    for (auto const& [name, value] : store::All(Key(player), "saved"))
        if (uint32 low = 0; Number(name, 10, low))
            if (ObjectGuid const guid = ObjectGuid::Create<HighGuid::Player>(low);
                sCharacterCache->HasCharacterCacheEntry(guid) && IsMine(player, guid))
                out.insert(guid);
    return { out.begin(), out.end() };
}

std::string CallBot(Player* player, ObjectGuid const& guid)
{
    auto const run = [player](std::string const& line) -> std::string
    {
        for (std::string const& said : RunBotLine(player, line))
            if (std::size_t const at = said.find("refused "); at != std::string::npos)
            {
                std::size_t const colon = said.find(": ", at);
                return colon == std::string::npos ? said : said.substr(colon + 2);
            }
        return {};
    };
    std::string const name = NameOf(guid);
    if (Player* bot = BotMgr::Instance().FindBot(guid))
        return InMyGroup(player, guid) && bot->IsInWorld() && bot->IsWithinDistInMap(player, 30.0f) ? std::string() : run("summon " + name);
    HireLifecycle& hires = HireLifecycle::Instance();
    std::string error;
    if (hires.IsKept(guid))
    {
        if (hires.IsHired(guid))
            return {};
        if (hire::HiredOrMustering(player) >= hire::HireLimit(player))
            return Text(player, "you already have the most companions allowed.", "Ihr habt schon die H\xC3\xB6" "chstzahl an Begleitern.");
        RestoreRole(player, guid);
        RestoreBuild(player, guid);
        error = hires.Recall(guid, player->GetGUID(), MayRaid(player));
    }
    else if (OwnCharacter(player, guid))
        error = run("add " + name);
    else
        return Text(player, "that character is not yours.", "dieser Charakter geh\xC3\xB6rt Euch nicht.");
    if (!error.empty())
        return error;
    std::erase_if(s_arrivals, [&guid](Arrival const& one) { return one.bot == guid; });
    uint32 sub = 0;
    Number(store::Get(Key(player), "saved", Key(guid)), 10, sub);
    s_arrivals.push_back({ guid, player->GetGUID(), uint8(std::min<uint32>(sub, 8)) });
    return {};
}

// Its gear is kept: a companion or an own character logs out, a bot of the world goes its way.
std::string SendAway(Player* player, Player* bot)
{
    ObjectGuid const guid = bot->GetGUID();
    HireLifecycle& hires = HireLifecycle::Instance();
    if (hires.GetMaster(guid) == player->GetGUID())
    {
        if (!IsLent(guid))
            Keep(player, guid);
        hires.DismissNow(guid, "dismissed by its owner");
        return {};
    }
    if (BotMgr::Instance().IsPoolBot(guid))
        return BotMgr::Instance().Ungroup(guid);
    if (InMyGroup(player, guid))
        BotMgr::Instance().Ungroup(guid);
    return BotMgr::Instance().Logout(guid, "logged out by its owner") ? std::string() : std::string("not logged in");
}

bool NextHireNeedsRaid(Player* player)
{
    Group* group = player->GetGroup();
    uint32 const seats = (group ? group->GetMembersCount() : 1) + hire::MusteringNotInGroup(player, group);
    return MayRaid(player) && seats < 40 && ((group && group->isRaidGroup()) || seats >= 5);
}

void HandleGearChoice(Player* player, std::string const& word)
{
    // The panels count the raid sets, the hire counts every set of a level 60.
    uint32 const tier = word == "t1" ? 3 : word == "t2" ? 4 : word == "t3" || word == "bis" ? 6 : 0;
    if (!tier && word != "match" && word != "best")
        return;
    store::Set(Key(player), "gear", "next", std::to_string(tier));
    if (tier > hire::HighestUnlockedTier(player))
        Say(player, "Your companions get this set once you have unlocked it; until then the best one you have.",
            "Diese Ausr\xC3\xBCstung bekommen Eure Begleiter, sobald Ihr sie freigeschaltet habt; bis dahin die beste, die Ihr habt.");
}

namespace
{
std::string Money(std::uint64_t copper)
{
    if (!copper)
        return "0";
    std::string out;
    for (auto const& [unit, letter] : { std::pair<std::uint64_t, char const*>{ 10000, "g" }, { 100, "s" }, { 1, "c" } })
        if (std::uint64_t const count = copper / unit)
        {
            out += (out.empty() ? "" : " ") + std::to_string(count) + letter;
            copper %= unit;
        }
    return out;
}

// HIRE_RESP|<only at a recruiter 0/1>|<0 the server decided it for free adding, 1 for hiring>
void SendHireMode(Player* player, std::uint32_t seq, Fields const&)
{
    char const* const must = hire::HireAnywhere() ? "0" : "1";
    Answer(player, seq, "HIRE_RESP", { must, must });
}

void SayHire(Player* player, bool prices)
{
    if (!prices)
        return Say(player, "This server decides for everyone how companions are hired.",
            "Wie Begleiter angeheuert werden, legt dieser Server f\xC3\xBCr alle fest.");
    std::string const fee = Money(hire::QuoteFee(player, uint8(player->GetLevel()), 0));
    std::string const count = std::to_string(hire::HiredOrMustering(player)) + "/" + std::to_string(hire::HireLimit(player));
    Say(player, "A companion of your level costs " + fee + ". Your companions: " + count + ".",
        "Ein Begleiter Eurer Stufe kostet " + fee + ". Eure Begleiter: " + count + ".");
}
}

bool HandleTeam(Player* player, std::string_view verb, std::string_view args)
{
    std::string const who = LowerAscii(Tidy(args));
    bool const calls = verb == "call";
    if (verb == "add")
        return Add(player, args);
    if (verb == "hire")
    {
        if (!who.empty() && who != "on" && who != "off")
            return false;
        SayHire(player, who.empty());
        return true;
    }
    if (verb == "list")
        List(player);
    else if (verb == "save")
        Save(player, who.empty() ? "all" : who);
    else if (verb == "unsave")
        Unsave(player, who.empty() ? "all" : who);
    else if (verb == "dismiss")
        Dismiss(player, who.empty() ? "all" : who);
    else if (verb == "delete")
        Delete(player, who);
    else if ((verb == "summon" || calls) && (who == "saved" || who == "all" || (who.empty() && calls)))
        CallGroup(player);
    else if (verb == "summon" || calls)
    {
        ObjectGuid const guid = GuidOf(who);
        if (verb == "summon" && (guid.IsEmpty() || BotMgr::Instance().IsBot(guid)))
            return false;       // the summon of a bot in the world is the module's own
        if (guid.IsEmpty() || (!IsMine(player, guid) && !OwnCharacter(player, guid)))
            NoneCalled(player, who);
        else if (std::string const error = CallBot(player, guid); !error.empty())
            player::Say(player, NameOf(guid) + ": " + error);
        else
            Say(player, NameOf(guid) + " is on the way.", NameOf(guid) + " ist unterwegs.");
    }
    else if (verb == "dungeon")
        return HandleDungeon(player, args);
    else if (verb == "lfg")
        return HandleFill(player, args);
    else
        return false;
    return true;
}

void AddTeamScripts()
{
    new tortoisebots_ext_legacy_team();
    Register("HIRE_REQ", &SendHireMode);
}
}

#endif
