// `.bot worldboss call|status|cancel`: a player who stands at a living world boss calls free bots of the own faction into the
// raid. They are placed next to the player one at a time and go back to their own life when the boss is dead and looted, when
// the player cancels, walks away or logs out, or when the time is up. Nothing looks for bosses by itself: whoever is there
// first decides whether bots come. Rules: TbExtWorldBossPure.h; who is eligible is the dungeon queue's rule (TbLfgFillPure.h).
#include "host/ext/TbExt.h"

#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1

#include "behavior/PlayerConvenience.h"
#include "host/TbHostLfgFill.h"
#include "host/TbLfgFillPure.h"
#include "host/TbOrdersApi.h"
#include "host/ext/TbExtText.h"
#include "host/ext/TbExtWorldBossPure.h"
#include "host/player/TbPlayerCmd.h"

#include "TbBotMgr.h"

#include "CellImpl.h"
#include "Config.h"
#include "Creature.h"
#include "DB2Stores.h"
#include "GridNotifiersImpl.h"
#include "Group.h"
#include "Log.h"
#include "Map.h"
#include "ObjectAccessor.h"
#include "Player.h"
#include "ScriptMgr.h"
#include "WorldSession.h"

#include <algorithm>
#include <list>
#include <vector>

namespace TortoiseBots::ext
{
namespace
{
constexpr std::uint32_t kJoinEveryMs = 500;
constexpr std::uint32_t kJudgeEveryMs = 2000;

struct Settings
{
    bool enabled = false;
    std::uint32_t maxBots = 39;
    std::uint32_t minLevel = 55;
    std::uint32_t timeoutSeconds = 1800;
    float range = 200.0f;
} s_settings;

struct Call
{
    ObjectGuid caller;
    ObjectGuid boss;
    std::uint32_t mapId = 0;
    std::uint32_t size = 0;                // the raid size the roles are dealt for
    std::vector<ObjectGuid> bots;
    std::vector<ObjectGuid> refused;       // could not join this call, not asked again
    bool filling = true;
    std::uint32_t joinMs = 0;
    std::uint32_t judgeMs = 0;
    std::uint32_t ageMs = 0;
    std::uint32_t awayMs = 0;
    std::uint32_t deadMs = 0;
};

std::vector<Call> s_calls;   // world thread only

void Tell(Player* player, char const* english, char const* german, std::string const& value = {})
{
    if (!player || !player->GetSession())
        return;
    std::string text = Text(player, english, german);
    if (std::size_t const at = text.find("{}"); at != std::string::npos)
        text.replace(at, 2, value);
    player::Say(player, text);
}

Call* CallOf(Player const* player)
{
    auto const itr = std::find_if(s_calls.begin(), s_calls.end(), [player](Call const& call) { return call.caller == player->GetGUID(); });
    return itr == s_calls.end() ? nullptr : &*itr;
}

// A world boss and not a city's leader: those are flagged as bosses too, but they belong to a player faction.
bool IsTarget(Player const* player, Creature const* creature)
{
    if (!creature->IsAlive() || !creature->isWorldBoss() || creature->IsSummon() || !player->IsValidAttackTarget(creature))
        return false;
    FactionTemplateEntry const* faction = creature->GetFactionTemplateEntry();
    return faction && !(faction->FactionGroup & (FACTION_MASK_ALLIANCE | FACTION_MASK_HORDE));
}

Creature* FindBoss(Player* player)
{
    std::list<Creature*> found;
    auto check = [player](Creature* creature) { return player->IsWithinDist(creature, s_settings.range, false) && IsTarget(player, creature); };
    Trinity::CreatureListSearcher searcher(player, found, check);
    Cell::VisitGridObjects(player, searcher, s_settings.range);
    auto const nearest = std::min_element(found.begin(), found.end(),
        [player](Creature const* left, Creature const* right) { return player->GetDistance(left) < player->GetDistance(right); });
    return nearest == found.end() ? nullptr : *nearest;
}

std::uint8_t EngineRole(worldboss::Role role)
{
    return role == worldboss::Role::Tank ? lfgfill::RoleTank : role == worldboss::Role::Healer ? lfgfill::RoleHealer : lfgfill::RoleDps;
}

// Bots by the role they play, people by the role they picked in the group window, everybody else as damage.
worldboss::Crew CrewOf(Player* caller)
{
    worldboss::Crew crew;
    auto count = [&crew](std::uint8_t roles)
    {
        if (roles & lfgfill::RoleTank)
            ++crew.tanks;
        else if (roles & lfgfill::RoleHealer)
            ++crew.healers;
        else
            ++crew.damage;
    };
    Group* const group = caller->GetGroup();
    if (!group)
    {
        count(0);
        return crew;
    }
    for (Group::MemberSlot const& slot : group->GetMemberSlots())
    {
        Player* const member = ObjectAccessor::FindPlayer(slot.guid);
        count(member && BotMgr::Instance().IsBot(slot.guid) && !slot.roles ? h3::BotNaturalRoles(member) : lfgfill::EngineRoleOfCore(slot.roles));
    }
    return crew;
}

void Release(ObjectGuid guid, ObjectGuid caller)
{
    BotMgr& mgr = BotMgr::Instance();
    Player* const bot = mgr.FindBot(guid);
    // Somebody else has it by now (another party, a hire, the life package's own release): not this call's bot any more.
    if (!bot || mgr.MasterOf(guid) != caller)
        return;
    std::string code, detail;
    h3::SetBotRole(bot, 0, code, detail);
    mgr.Ungroup(guid);
    if (!bot->GetGroup() && !mgr.MasterOf(guid).IsEmpty())
        mgr.SetMaster(guid, ObjectGuid::Empty);
    if (std::string const refusal = mgr.SetFree(guid, true); !refusal.empty())
        TC_LOG_INFO("tortoisebots", "TortoiseBots: worldboss: {} stays where it is ({})", bot->GetName(), refusal);
}

std::size_t ReleaseAll(Call const& call)
{
    for (ObjectGuid const& guid : call.bots)
        Release(guid, call.caller);
    return call.bots.size();
}

// One bot for the role the raid lacks most; with none for it, any other role rather than an empty seat.
void JoinOne(Call& call, Player* caller)
{
    Group* const group = caller->GetGroup();
    std::uint32_t const members = group ? group->GetMembersCount() : 1;
    if (!worldboss::SeatsToFill(members, std::uint32_t(call.bots.size()), s_settings.maxBots) || (group && !group->IsLeader(caller->GetGUID())))
    {
        call.filling = false;
        return;
    }

    std::vector<ObjectGuid> pool = BotMgr::Instance().BotGuids();
    std::erase_if(pool, [&call](ObjectGuid const& guid)
    {
        Player* const bot = BotMgr::Instance().FindBot(guid);
        return !bot || !BotMgr::Instance().IsFreePoolBot(guid) || bot->GetLevel() < s_settings.minLevel ||
            std::find(call.refused.begin(), call.refused.end(), guid) != call.refused.end();
    });
    std::sort(pool.begin(), pool.end());
    std::vector<lfgfill::CandidateFacts> facts;
    facts.reserve(pool.size());
    for (ObjectGuid const& guid : pool)
        facts.push_back(lfg::BotFacts(BotMgr::Instance().FindBot(guid), 0, false, false));   // 0: the bot's real faction

    worldboss::Role const wanted = worldboss::NextRole(CrewOf(caller), call.size);
    for (worldboss::Role const role : { wanted, worldboss::Role::Damage, worldboss::Role::Healer, worldboss::Role::Tank })
    {
        lfgfill::Choice const choice = lfgfill::PickCandidate(facts, EngineRole(role), caller->GetLevel(), std::uint32_t(caller->GetTeam()), role == wanted);
        if (choice.index < 0)
            continue;
        ObjectGuid const guid = pool[std::size_t(choice.index)];
        Player* const bot = BotMgr::Instance().FindBot(guid);
        std::string error = BotMgr::Instance().GroupWith(guid, call.caller, true);
        if (error.empty())
        {
            call.bots.push_back(guid);
            std::string code, detail;
            if (h3::SetBotRole(bot, EngineRole(role), code, detail))
            {
                if (Group* const joined = caller->GetGroup())
                    joined->SetLfgRoles(guid, lfgfill::CoreRoleBits(EngineRole(role)));
                PlayerConvenience::SummonOutcome const trip = PlayerConvenience::Instance().RequestGroupSummon(caller, bot, SummonConditions(), false, false);
                if (!trip.started)
                    error = trip.code + " " + trip.text;
            }
            else
                error = code + " " + detail;
            if (error.empty())
                return;
            call.bots.pop_back();
            Release(guid, call.caller);
        }
        call.refused.push_back(guid);
        TC_LOG_INFO("tortoisebots", "TortoiseBots: worldboss: {} does not come: {}", bot->GetName(), error);
        return;   // the next turn asks the next one
    }

    call.filling = false;
    if (call.bots.empty())
        Tell(caller, "No free bot of your faction is ready for this fight.", "Kein freier Bot eurer Fraktion ist f\xC3\xBCr diesen Kampf bereit.");
    else
        Tell(caller, "{} bots answered your call.", "{} Bots sind eurem Ruf gefolgt.", std::to_string(call.bots.size()));
}

void Finish(Call const& call, Player* caller, worldboss::End end)
{
    ReleaseAll(call);
    switch (end)
    {
        case worldboss::End::BossDead:
            Tell(caller, "The world boss is dead. The called bots go their own way.", "Der Weltboss ist tot. Die gerufenen Bots ziehen weiter.");
            break;
        case worldboss::End::BossGone:
            Tell(caller, "The world boss is gone. The called bots go their own way.", "Der Weltboss ist verschwunden. Die gerufenen Bots ziehen weiter.");
            break;
        case worldboss::End::CallerLeft:
            Tell(caller, "You left the world boss. The called bots go their own way.", "Ihr habt den Weltboss verlassen. Die gerufenen Bots ziehen weiter.");
            break;
        case worldboss::End::Timeout:
            Tell(caller, "The time for the world boss is up. The called bots go their own way.", "Die Zeit f\xC3\xBCr den Weltboss ist um. Die gerufenen Bots ziehen weiter.");
            break;
        case worldboss::End::None:
            break;
    }
}

worldboss::End Judge(Call& call, Player* caller, std::uint32_t passedMs)
{
    worldboss::Facts facts;
    Map* const map = caller->IsInWorld() ? caller->GetMap() : nullptr;
    Creature* const boss = map && map->GetId() == call.mapId ? map->GetCreature(call.boss) : nullptr;
    facts.bossFound = boss != nullptr;
    facts.bossAlive = !boss || boss->IsAlive();
    // The boss may be pulled far; losing sight of it counts as being away, not as the boss being gone.
    facts.callerNear = boss && caller->IsWithinDist(boss, s_settings.range * 2, false);
    call.ageMs += passedMs;
    call.awayMs = facts.callerNear ? 0 : call.awayMs + passedMs;
    call.deadMs = facts.bossAlive ? 0 : call.deadMs + passedMs;
    facts.ageSeconds = call.ageMs / 1000;
    facts.awaySeconds = call.awayMs / 1000;
    facts.deadSeconds = call.deadMs / 1000;
    return worldboss::Judge(facts, s_settings.timeoutSeconds);
}

void Start(Player* player)
{
    if (Call const* call = CallOf(player))
    {
        Tell(player, "You already called: {} bots are with you.", "Ihr habt bereits gerufen: {} Bots sind bei euch.", std::to_string(call->bots.size()));
        return;
    }
    Map* const map = player->GetMap();
    if (!player->IsAlive() || player->IsInFlight() || player->IsBeingTeleported() || !map || map->Instanceable())
    {
        Tell(player, "You can only call bots alive and on foot in the open world.", "Ihr k\xC3\xB6nnt Bots nur lebend und zu Fu\xC3\x9F in der offenen Welt rufen.");
        return;
    }
    Group* const group = player->GetGroup();
    if (group && (!group->IsLeader(player->GetGUID()) || group->isBGGroup() || group->isLFGGroup()))
    {
        Tell(player, "Only the leader of the party or raid can call bots.", "Nur der Anf\xC3\xBChrer der Gruppe oder des Schlachtzugs kann Bots rufen.");
        return;
    }
    if (!BotMgr::Instance().RaidsEnabled())
    {
        Tell(player, "Raids with bots are switched off on this server.", "Schlachtz\xC3\xBCge mit Bots sind auf diesem Server ausgeschaltet.");
        return;
    }
    Creature* const boss = FindBoss(player);
    if (!boss)
    {
        Tell(player, "No living world boss is near you.", "In eurer N\xC3\xA4he ist kein lebender Weltboss.");
        return;
    }
    Call call;
    call.caller = player->GetGUID();
    call.boss = boss->GetGUID();
    call.mapId = map->GetId();
    std::uint32_t const members = group ? group->GetMembersCount() : 1;
    call.size = members + worldboss::SeatsToFill(members, 0, s_settings.maxBots);
    s_calls.push_back(std::move(call));
    Tell(player, "You call for help against {}.", "Ihr ruft um Hilfe gegen {}.", boss->GetNameForLocaleIdx(player->GetSession()->GetSessionDbcLocale()));
}

class tortoisebots_ext_world_boss : public WorldScript
{
public:
    tortoisebots_ext_world_boss() : WorldScript("tortoisebots_ext_world_boss") { }

    void OnUpdate(uint32 diff) override
    {
        for (std::size_t i = 0; i < s_calls.size();)
        {
            Call& call = s_calls[i];
            Player* const caller = ObjectAccessor::FindConnectedPlayer(call.caller);
            worldboss::End end = caller ? worldboss::End::None : worldboss::End::CallerLeft;
            call.judgeMs += diff;
            if (caller && call.judgeMs >= kJudgeEveryMs)
            {
                end = Judge(call, caller, call.judgeMs);
                call.judgeMs = 0;
            }
            if (end != worldboss::End::None)
            {
                Finish(call, caller, end);
                s_calls.erase(s_calls.begin() + std::ptrdiff_t(i));
                continue;
            }
            call.joinMs += diff;
            if (call.filling && call.joinMs >= kJoinEveryMs && caller->IsInWorld() && !caller->IsBeingTeleported() && caller->IsAlive() && !call.deadMs)
            {
                call.joinMs = 0;
                JoinOne(call, caller);
            }
            ++i;
        }
    }

    void OnShutdown() override { s_calls.clear(); }
};

class tortoisebots_ext_world_boss_player : public PlayerScript
{
public:
    tortoisebots_ext_world_boss_player() : PlayerScript("tortoisebots_ext_world_boss_player") { }

    void OnLogout(Player* player) override
    {
        if (Call const* call = CallOf(player))
        {
            ReleaseAll(*call);
            std::erase_if(s_calls, [player](Call const& other) { return other.caller == player->GetGUID(); });
        }
    }
};
}

bool HandleWorldBoss(Player* player, std::string_view args)
{
    if (!s_settings.enabled)
        Tell(player, "Calling bots to world bosses is switched off on this server.", "Das Rufen von Bots zu Weltbossen ist auf diesem Server ausgeschaltet.");
    else if (args == "call")
        Start(player);
    else if (args == "status" || args == "cancel")
    {
        Call const* const call = CallOf(player);
        if (!call)
            Tell(player, "You have not called any bots.", "Ihr habt keine Bots gerufen.");
        else if (args == "status")
            Tell(player, "{} called bots are with you.", "{} gerufene Bots sind bei euch.", std::to_string(call->bots.size()));
        else
        {
            std::size_t const count = ReleaseAll(*call);
            std::erase_if(s_calls, [player](Call const& other) { return other.caller == player->GetGUID(); });
            Tell(player, "{} bots go their own way.", "{} Bots ziehen weiter.", std::to_string(count));
        }
    }
    else
        Tell(player, "Usage: .bot worldboss call|status|cancel", "Aufruf: .bot worldboss call|status|cancel");
    return true;
}

void LoadWorldBossConfig()
{
    s_settings.enabled = sConfigMgr->GetBoolDefault("TortoiseBots.WorldBoss.Call", false);
    s_settings.maxBots = std::uint32_t(std::clamp(sConfigMgr->GetIntDefault("TortoiseBots.WorldBoss.MaxBots", 39), 1, 39));
    s_settings.minLevel = std::uint32_t(std::clamp(sConfigMgr->GetIntDefault("TortoiseBots.WorldBoss.MinLevel", 55), 10, 60));
    s_settings.timeoutSeconds = std::uint32_t(std::clamp(sConfigMgr->GetIntDefault("TortoiseBots.WorldBoss.TimeoutMinutes", 30), 1, 180)) * 60;
    s_settings.range = float(std::clamp(sConfigMgr->GetIntDefault("TortoiseBots.WorldBoss.Range", 200), 50, 400));
}

void RegisterWorldBoss()
{
    new tortoisebots_ext_world_boss();
    new tortoisebots_ext_world_boss_player();
}
}

#endif
