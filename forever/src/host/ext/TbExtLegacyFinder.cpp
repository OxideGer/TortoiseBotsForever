// The dungeon finder of the older panels: fills the player's group with hired companions, brings everyone into the dungeon and back
// out again. `.bot dungeon <word|any|list|leave|cancel> [role]`, `.bot lfg [role]`, and the status LFG_REQ asks for. The companions
// it hires are lent: they end like any other hire, unless the player saves them.
#include "host/TbCoreGlue.h"
#include "host/ext/TbExt.h"

#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1

#include "host/ext/TbExtLegacy.h"
#include "host/ext/TbExtLegacyFinderPure.h"
#include "host/ext/TbExtLegacyOrdersPure.h"
#include "host/ext/TbExtText.h"

#include "TbBotMgr.h"
#include "host/TbH3.h"
#include "host/TbH4.h"
#include "host/TbOrdersApi.h"
#include "host/hire/TbHire.h"
#include "host/player/TbPlayerCmd.h"
#include "runtime/HireLifecycle.h"

#include "CharacterCache.h"
#include "DB2Stores.h"
#include "Group.h"
#include "Map.h"
#include "ObjectAccessor.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "Random.h"
#include "ScriptMgr.h"

#include "PlayerbotAIStorage.h"
#include "playerbot/AiFactory.h"

#include <algorithm>
#include <map>
#include <set>
#include <unordered_map>

namespace TortoiseBots::ext::legacy
{
namespace
{
constexpr uint32 kFormMs = 90000;
constexpr uint32 kMoveMs = 60000;

enum class Phase : uint8 { Forming, Entering, Leaving };

struct Trip
{
    DungeonRow const* dungeon = nullptr;       // null: only fills the group
    Phase phase = Phase::Forming;
    uint32 waitedMs = 0;
    std::vector<std::string> hired;            // names on their way
};

// World thread only.
std::unordered_map<ObjectGuid, Trip> s_trips;             // by the player who asked
std::unordered_map<ObjectGuid, WorldLocation> s_origins;  // where the player stood before the dungeon
std::set<ObjectGuid> s_lent;

void Say(Player* player, std::string const& english, std::string const& german)
{
    player::Say(player, Text(player, english.c_str(), german.c_str()));
}

bool InDungeon(Player const* player)
{
    Map const* map = player->FindMap();
    return map && map->IsDungeon();
}

std::vector<Player*> Members(Player* player)
{
    std::vector<Player*> out;
    if (Group* group = player->GetGroup())
        for (GroupReference const& ref : group->GetMembers())
            if (Player* member = ref.GetSource())
                out.push_back(member);
    if (out.empty())
        out.push_back(player);
    return out;
}

uint32 Seats(Player* player)
{
    Group const* group = player->GetGroup();
    return group ? group->GetMembersCount() : 1;
}

// A race of the player's side that can be the class.
uint8 RaceFor(Player* player, uint8 classId)
{
    std::vector<uint8> pool;
    for (uint32 race = 1; race <= 11; ++race)
        if (Player::TeamForRace(uint8(race)) == player->GetTeam() && sObjectMgr->GetPlayerInfo(race, classId))
            pool.push_back(uint8(race));
    return pool.empty() ? 0 : pool[urand(0, uint32(pool.size() - 1))];
}

// A tank, a healer, or the damage dealer whose class the group has least of.
uint8 ClassFor(Player* player, uint8 role, std::map<uint8, uint32>& present)
{
    std::vector<uint8> const pool = role == kTank ? std::vector<uint8>{ CLASS_WARRIOR } : role == kHealer ? std::vector<uint8>{ CLASS_PRIEST, CLASS_DRUID } :
        std::vector<uint8>{ CLASS_MAGE, CLASS_ROGUE, CLASS_HUNTER, CLASS_WARLOCK };
    uint8 best = 0;
    for (uint8 classId : pool)
        if (RaceFor(player, classId) && (!best || present[classId] < present[best]))
            best = classId;
    ++present[best];
    return best;
}

// Hires what the group lacks. False: nothing could be hired and the player was told why.
bool Fill(Player* player, Trip& trip, uint8 ownRole, uint32 size)
{
    std::vector<uint8> roles;
    std::map<uint8, uint32> present;
    for (Player* member : Members(player))
    {
        roles.push_back(member == player && ownRole ? ownRole : RoleOf(member));
        ++present[uint8(member->GetClass())];
    }
    std::vector<uint8> const missing = MissingRoles(roles, size);
    for (uint8 role : missing)
    {
        hire::Selection selection;
        selection.classId = ClassFor(player, role, present);
        selection.race = RaceFor(player, selection.classId);
        selection.gender = uint8(urand(0, 1));
        selection.role = role;
        selection.roleGiven = true;
        selection.raidSlot = size > 5 && NextHireNeedsRaid(player);
        hire::Outcome const outcome = hire::Hire(player, selection, nullptr);
        if (outcome.status != hire::Status::Ok)
        {
            player::Say(player, outcome.message);
            break;
        }
        trip.hired.push_back(outcome.botName);
    }
    return missing.empty() || !trip.hired.empty();
}

// The hires of this trip that are not in the group yet. Those that came are noted as lent.
uint32 StillComing(Player* player, Trip& trip)
{
    Group const* group = player->GetGroup();
    uint32 waiting = 0;
    for (std::string const& name : trip.hired)
    {
        ObjectGuid const guid = sCharacterCache->GetCharacterGuidByName(name);
        if (guid.IsEmpty() || !group || !group->IsMember(guid))
            ++waiting;
        else if (!HireLifecycle::Instance().IsKept(guid))
            s_lent.insert(guid);
    }
    return waiting;
}

// Brings the player's bots to where the player is. True when none is missing.
bool Gather(Player* player)
{
    bool all = true;
    for (Player* bot : GroupBots(player))
    {
        if (bot->IsBeingTeleported() || !bot->IsInWorld())
            all = false;
        else if (bot->GetMapId() != player->GetMapId() || bot->GetInstanceId() != player->GetInstanceId())
        {
            all = false;
            h3::Rec rec("tele");
            h4::TeleportBotNextTo(bot, player, false, rec, nullptr, false, false, true);
        }
    }
    return all;
}

bool Enter(Player* player, Trip& trip)
{
    DungeonRow const& row = *trip.dungeon;
    WorldSafeLocsEntry const* to = row.safeLocation ? sObjectMgr->GetWorldSafeLoc(row.entrance) : sObjectMgr->GetAreaTrigger(row.entrance);
    if (!to || to->Loc.GetMapId() != row.map)
    {
        Say(player, "The way into this dungeon is not known here.", "Der Weg in diesen Dungeon ist hier nicht bekannt.");
        return false;
    }
    WorldLocation const origin = player->GetWorldLocation();
    if (!player->TeleportTo(to->Loc))
    {
        Say(player, "You cannot enter this dungeon now.", "Ihr k\xC3\xB6nnt diesen Dungeon gerade nicht betreten.");
        return false;
    }
    s_origins[player->GetGUID()] = origin;
    for (Player* member : Members(player))
        if (member != player && !BotMgr::Instance().IsBot(member->GetGUID()))
            player::Say(member, player->GetName() + Text(member, " enters ", " betritt ") + std::string(row.name) + ".");
    trip.phase = Phase::Entering;
    trip.waitedMs = 0;
    return true;
}

bool Ready(Player* player)
{
    if (!player->IsAlive())
        Say(player, "Not while you are dead.", "Nicht, solange Ihr tot seid.");
    else if (player->IsInCombat())
        Say(player, "Not while you are in combat.", "Nicht, w\xC3\xA4hrend Ihr im Kampf seid.");
    else if (player->IsInFlight() || player->IsBeingTeleported() || player->GetTransport())
        Say(player, "Not while you are travelling.", "Nicht, w\xC3\xA4hrend Ihr unterwegs seid.");
    else if (Group* group = player->GetGroup(); group && !group->IsLeader(player->GetGUID()))
        Say(player, "Only the group leader can do that.", "Das kann nur der Gruppenanf\xC3\xBChrer.");
    else
        return true;
    return false;
}

void SendAwayHired(Player* player, Trip const& trip)
{
    for (std::string const& name : trip.hired)
        if (Player* bot = BotMgr::Instance().FindBot(sCharacterCache->GetCharacterGuidByName(name)); bot && s_lent.count(bot->GetGUID()))
            SendAway(player, bot);
}

void Leave(Player* player)
{
    if (!InDungeon(player))
        return Say(player, "You are in no dungeon.", "Ihr seid in keinem Dungeon.");
    if (!player->IsAlive() || player->IsInCombat() || player->IsBeingTeleported())
    {
        Ready(player);
        return;
    }
    auto const origin = s_origins.find(player->GetGUID());
    WorldSafeLocsEntry const* door = sObjectMgr->GetGoBackTrigger(player->GetMapId());
    bool const known = origin != s_origins.end() && !sMapStore.AssertEntry(origin->second.GetMapId())->Instanceable();
    if (!known && !door)
        return Say(player, "No way out is known: walk out or use your hearthstone.",
            "Kein Ausgang bekannt: Lauft hinaus oder benutzt Euren Ruhestein.");
    if (!player->TeleportTo(known ? origin->second : door->Loc))
        return Say(player, "You cannot leave now.", "Ihr k\xC3\xB6nnt gerade nicht hinaus.");
    s_origins.erase(player->GetGUID());
    Trip trip;
    trip.phase = Phase::Leaving;
    s_trips[player->GetGUID()] = trip;
}

void Cancel(Player* player)
{
    auto const it = s_trips.find(player->GetGUID());
    if (it == s_trips.end() || it->second.phase != Phase::Forming)
        return Say(player, "You are not queued.", "Ihr seid nicht angemeldet.");
    StillComing(player, it->second);
    SendAwayHired(player, it->second);
    for (std::string const& name : it->second.hired)      // the ones that join later go at once
        s_lent.insert(sCharacterCache->GetCharacterGuidByName(name));
    s_trips.erase(it);
    Say(player, "The search is cancelled.", "Die Suche ist abgebrochen.");
}

// True when the trip is over.
bool Step(Player* player, Trip& trip, uint32 diff)
{
    trip.waitedMs += diff;
    if (!player->IsInWorld() || player->IsBeingTeleported())
        return trip.waitedMs > kFormMs + kMoveMs;
    if (trip.phase != Phase::Forming)
        return (trip.waitedMs > 3000 && Gather(player)) || trip.waitedMs > kMoveMs;
    uint32 const coming = StillComing(player, trip);
    if (coming && trip.waitedMs < kFormMs)
        return false;
    if (!trip.dungeon)
        return true;
    // The player may be in a fight when the last one arrives: wait for its end, not for ever.
    if (!player->IsAlive() || player->IsInCombat() || player->IsInFlight())
        return trip.waitedMs > 4 * kFormMs;
    return !Enter(player, trip);
}

void SendStatus(Player* player, uint32 seq, Fields const&)
{
    auto const it = s_trips.find(player->GetGUID());
    std::string phase = "idle", name;
    uint32 waited = 0, size = 5;
    if (it != s_trips.end() && (it->second.dungeon || it->second.phase == Phase::Leaving))
    {
        phase = it->second.phase == Phase::Forming ? "forming" : it->second.phase == Phase::Entering ? "entering" : "leaving";
        waited = it->second.waitedMs / 1000;
        if (it->second.dungeon)
        {
            name = it->second.dungeon->name;
            size = it->second.dungeon->size;
        }
    }
    else if (InDungeon(player))
    {
        phase = "inside";
        DungeonRow const* row = DungeonOfMap(player->GetMapId());
        name = row ? std::string(row->name.substr(0, row->name.find(':'))) : std::string(player->GetMap()->GetMapName());
    }
    bool const out = InDungeon(player) && (s_origins.count(player->GetGUID()) || sObjectMgr->GetGoBackTrigger(player->GetMapId()));
    Answer(player, seq, "LFG_RESP", { phase, name, std::to_string(waited), std::to_string(kFormMs / 1000), std::to_string(Seats(player)),
        std::to_string(size), out ? "1" : "0" });
}

class tortoisebots_ext_legacy_finder : public WorldScript
{
public:
    tortoisebots_ext_legacy_finder() : WorldScript("tortoisebots_ext_legacy_finder") { }

    void OnUpdate(uint32 diff) override
    {
        _wait += diff;
        if (_wait < 1000)
            return;
        uint32 const passed = _wait;
        _wait = 0;
        for (auto it = s_trips.begin(); it != s_trips.end();)
        {
            Player* player = ObjectAccessor::FindConnectedPlayer(it->first);
            it = !player || Step(player, it->second, passed) ? s_trips.erase(it) : std::next(it);
        }
    }

private:
    uint32 _wait = 0;
};
}

uint8 RoleOf(Player* member)
{
    if (BotMgr::Instance().IsBot(member->GetGUID()))
    {
        PlayerbotAIStorage const& storage = PlayerbotAIStorage::Instance();
        uint8 role = storage.GetPlayerLastingRole(member->GetGUID());
        if (!role)
            role = storage.GetPlayerForcedRole(member->GetGUID());
        return OneRole(role ? role : h3::BotNaturalRoles(member));
    }
    return OneRole(uint8(AiFactory::GetPlayerRoles(static_cast<Player const*>(member))));
}

bool IsLent(ObjectGuid const& bot)
{
    return s_lent.count(bot) && !HireLifecycle::Instance().IsKept(bot);
}

bool HandleDungeon(Player* player, std::string_view args)
{
    std::string const line = LowerAscii(Tidy(args));
    std::string const word = line.substr(0, line.find(' '));
    std::string const rest = line.size() > word.size() ? line.substr(word.size() + 1) : std::string();
    if (word == "leave")
        Leave(player);
    else if (word == "cancel")
        Cancel(player);
    else if (word.empty() || word == "list")
        for (DungeonRow const* row : DungeonsForLevel(player->GetLevel()))
            player::Say(player, std::string(row->word) + ": " + std::string(row->name) + " (" + std::to_string(row->minLevel) + "-" +
                std::to_string(row->maxLevel) + ")");
    else
    {
        DungeonRow const* row = FindDungeon(word);
        if (word == "any")
        {
            std::vector<DungeonRow const*> const fit = DungeonsForLevel(player->GetLevel());
            row = fit[urand(0, uint32(fit.size() - 1))];
        }
        if (!row)
            return Say(player, "No dungeon is called " + word + ". `.bot dungeon list` names them.",
                "Kein Dungeon hei\xC3\x9Ft " + word + ". `.bot dungeon list` nennt sie."), true;
        if (!Ready(player))
            return true;
        if (InDungeon(player))
            return Say(player, "Leave this dungeon first.", "Verlasst zuerst diesen Dungeon."), true;
        if (s_trips.count(player->GetGUID()))
            return Say(player, "You are queued already.", "Ihr seid schon angemeldet."), true;
        if (Seats(player) > row->size)
            return Say(player, "Your group is too large for this dungeon.", "Eure Gruppe ist zu gro\xC3\x9F f\xC3\xBCr diesen Dungeon."), true;
        if (Map::PlayerCannotEnter(row->map, player))
            return Say(player, "You cannot enter this dungeon yet.", "Ihr k\xC3\xB6nnt diesen Dungeon noch nicht betreten."), true;
        Trip trip;
        trip.dungeon = row;
        if (Fill(player, trip, RoleOfWord(rest), row->size))
        {
            s_trips[player->GetGUID()] = trip;
            Say(player, "Gathering a group for " + std::string(row->name) + ".", "Sammle eine Gruppe f\xC3\xBCr " + std::string(row->name) + ".");
        }
    }
    return true;
}

// `.bot lfg` alone or with a role word; the words of the real queue stay its own.
bool HandleFill(Player* player, std::string_view args)
{
    std::string const word = LowerAscii(Tidy(args));
    if (!word.empty() && !RoleOfWord(word))
        return false;
    if (!Ready(player) || s_trips.count(player->GetGUID()))
        return true;
    if (Seats(player) >= 5)
        return Say(player, "Your group is full.", "Eure Gruppe ist voll."), true;
    Trip trip;
    if (Fill(player, trip, RoleOfWord(word), 5) && !trip.hired.empty())
    {
        s_trips[player->GetGUID()] = trip;
        Say(player, "Filling your group.", "F\xC3\xBClle Eure Gruppe auf.");
    }
    return true;
}

void AddFinderScripts()
{
    new tortoisebots_ext_legacy_finder();
    Register("LFG_REQ", &SendStatus);
}
}

#endif
