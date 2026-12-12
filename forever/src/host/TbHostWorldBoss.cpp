#include "host/TbCoreGlue.h"
#include "host/TbHostWorldBoss.h"
#include "host/TbWorldBossPure.h"
#include "host/TbHostGuildOrders.h"
#include "host/TbHostProfession.h"
#include "host/pool/TbPoolDayRhythm.h"
#include "TbBotMgr.h"
#include "GroupMgr.h"
#include "MapManager.h"
#include "MotionMaster.h"
#include "PointMovementGenerator.h"
#include "ObjectMgr.h"
#include "PlayerbotAIStorage.h"
#include "playerbot/strategy/actions/AttackAction.h"

#include <iterator>
#include <map>
#include <set>
#include <utility>

namespace TortoiseBots::worldboss
{
namespace
{
struct Settings
{
    bool enabled;
    unsigned minimum, maximum, level, detection, assemble, engage, cooldown, standby, timeout;
};
Settings config{};
using Key = std::pair<uint32, Team>;
struct Raid
{
    ObjectGuid group;
    ObjectGuid boss;
    uint32 map;
    std::map<ObjectGuid, Role> members;
    Progress progress;
    bool engagementLogged = false;
};

std::map<Key, Raid> raids;
std::map<Key, uint64> retry;
std::map<ObjectGuid, uint64> firstSeen;
std::map<ObjectGuid, ObjectGuid> holding;
std::vector<std::pair<uint32, uint64>> spawns;
bool indexed = false;
uint64 elapsed = 0;
uint64 nextPass = 0;
constexpr uint32 AssemblyPoint = 0x57424F53;

bool Approaching(Player* bot)
{
    auto* point = dynamic_cast<PointMovementGenerator*>(bot->GetMotionMaster()->GetCurrentMovementGenerator());
    return point && point->GetId() == AssemblyPoint;
}

void StopApproach(Player* bot)
{
    if (bot && bot->IsInWorld() && !bot->IsBeingTeleported() && Approaching(bot))
    {
        bot->GetMotionMaster()->Remove(POINT_MOTION_TYPE);
        bot->StopMoving();
    }
}

bool Available(ObjectGuid guid)
{
    BotMgr& mgr = BotMgr::Instance();
    return mgr.IsPoolBot(guid) && mgr.IsFreePoolBot(guid) && mgr.MasterOf(guid).IsEmpty()
        && mgr.HasBrain(guid) && !tbhost::guild_orders::HasOpenOrder(guid.GetCounter());
}

void Disband(Group* group)
{
    Player* leader = BotMgr::Instance().FindBot(group->GetLeaderGUID());
    group->Disband(true);
    if (leader && !leader->GetGroup())
        leader->RemovePlayerFlag(PLAYER_FLAGS_GROUP_LEADER);
}

bool Form(Creature* boss, Key key, uint64 now)
{
    BotMgr& mgr = BotMgr::Instance();
    std::vector<Player*> bots;
    std::vector<Candidate> candidates;
    for (ObjectGuid guid : mgr.BotGuids())
    {
        Player* bot = mgr.FindBot(guid);
        if (!bot || !bot->IsInWorld() || bot->GetMap() != boss->GetMap() || bot->GetTeam() != key.second
            || bot->duel || bot->GetGroup() || bot->GetGroupInvite() || !bot->IsAlive() || bot->GetLevel() < config.level
            || bot->IsInCombat() || bot->IsInFlight() || bot->IsBeingTeleported() || bot->InBattlegroundQueue()
            || !bot->IsWithinDistInMap(boss, float(config.detection)) || !bot->IsHostileTo(boss)
            || !bot->IsValidAttackTarget(boss) || !Available(guid) || tbhost::prof::HasActiveErrand(bot)
            || pool::dayrhythm::HasActiveDeparture(bot))
            continue;
        Role const role = PlayerbotAI::IsTank(bot) ? Role::Tank : PlayerbotAI::IsHeal(bot) ? Role::Heal : Role::Damage;
        candidates.push_back({ bots.size(), bot->GetDistance(boss), role });
        bots.push_back(bot);
    }

    auto draft = Draft(std::move(candidates), config.minimum, config.maximum);
    if (draft.empty())
        return false;

    Group* group = new Group();
    if (!group->Create(bots[draft.front().index]))
    {
        delete group;
        return false;
    }
    sGroupMgr->AddGroup(group);
    group->ConvertToRaid();
    Raid raid{ group->GetGUID(), boss->GetGUID(), boss->GetMapId(), {}, { now } };
    for (auto const& pick : draft)
    {
        Player* bot = bots[pick.index];
        if (pick.index != draft.front().index && !group->AddMember(bot))
        {
            Disband(group);
            return false;
        }
        raid.members.emplace(bot->GetGUID(), pick.role);
    }
    raids.emplace(key, std::move(raid));
    TC_LOG_INFO("tortoisebots", "[world_boss] formed raid for entry={} team={} members={}", key.first, uint32(key.second), draft.size());
    return true;
}

class OpenFight final : public ai::AttackAction
{
public:
    explicit OpenFight(PlayerbotAI* brain) : AttackAction(brain, "world boss") { }
    bool Engage(Player* bot, Creature* boss) { return Attack(bot, boss, float(config.engage), true); }
};

bool UpdateRaid(Raid& raid, Group* group, uint64 now)
{
    Map* map = sMapMgr->FindMap(raid.map, 0);
    Creature* boss = map ? map->GetCreature(raid.boss) : nullptr;
    if (!config.enabled || !BotMgr::Instance().RaidsEnabled() || !group || !boss || !boss->IsInWorld() || !boss->IsAlive()
        || !boss->isWorldBoss() || map->Instanceable())
        return false;

    std::vector<std::pair<Player*, Role>> living;
    unsigned assembled = 0;
    bool tank = false, healer = false;
    for (auto const& slot : group->GetMemberSlots())
    {
        auto member = raid.members.find(slot.guid);
        if (member == raid.members.end() || !Available(slot.guid))
            return false;
        Player* bot = BotMgr::Instance().FindBot(slot.guid);
        if (!bot || !bot->IsInWorld() || bot->GetMap() != map || bot->IsBeingTeleported() || bot->IsInFlight()
            || !bot->IsAlive() || !bot->IsValidAttackTarget(boss))
            continue;
        if (raid.progress.pull && !bot->IsWithinDistInMap(boss, float(config.engage)))
            continue;
        living.emplace_back(bot, member->second);
        if (bot->IsWithinDistInMap(boss, float(config.assemble)) && !bot->IsInCombat())
        {
            ++assembled;
            tank |= member->second == Role::Tank;
            healer |= member->second == Role::Heal;
        }
    }

    Step const step = Advance(raid.progress, now, config.timeout, config.minimum, unsigned(living.size()),
                              assembled, tank, healer, boss->IsInCombat());
    if (step == Step::Release)
        return false;
    for (auto const& [bot, role] : living)
    {
        if (bot->IsInCombat())
            continue;
        if (step == Step::Gather || (step == Step::Pull && role != Role::Tank))
        {
            holding.emplace(bot->GetGUID(), raid.group);
            if (!bot->IsWithinDistInMap(boss, float(config.assemble)))
            {
                if (Approaching(bot) && !bot->IsStopped())
                    continue;
                float x, y, z;
                boss->GetNearPoint(bot, x, y, z, std::min(40.f, config.assemble * 0.5f), boss->GetAbsoluteAngle(bot));
                bot->GetMotionMaster()->MovePoint(AssemblyPoint, x, y, z);
            }
            else if (!bot->IsStopped())
            {
                bot->GetMotionMaster()->Clear();
                bot->StopMoving();
            }
        }
        else if (role != Role::Heal && bot->GetVictim() != boss)
        {
            if (PlayerbotAI* brain = PlayerbotAIStorage::Instance().GetAI(bot))
                if (OpenFight(brain).Engage(bot, boss) && !raid.engagementLogged)
                {
                    raid.engagementLogged = true;
                    TC_LOG_INFO("tortoisebots", "[world_boss] engaged entry={} bot={}", boss->GetEntry(), bot->GetName());
                }
        }
    }
    return true;
}

void Discover(uint64 now)
{
    if (!indexed)
    {
        for (auto const& [spawnId, data] : sObjectMgr->GetAllCreatureData())
        {
            MapEntry const* map = sMapStore.LookupEntry(data.mapId);
            if (!map || map->Instanceable())
                continue;
            CreatureTemplate const* info = sObjectMgr->GetCreatureTemplate(data.id);
            CreatureDifficulty const* diff = info ? info->GetDifficulty(DIFFICULTY_NONE) : nullptr;
            if (diff && (diff->TypeFlags & CREATURE_TYPE_FLAG_BOSS_MOB))
                spawns.emplace_back(data.mapId, spawnId);
        }
        indexed = true;
    }

    std::set<ObjectGuid> seen;
    for (auto const& [mapId, spawnId] : spawns)
    {
        Map* map = sMapMgr->FindMap(mapId, 0);
        if (!map)
            continue;
        auto range = map->GetCreatureBySpawnIdStore().equal_range(spawnId);
        for (auto it = range.first; it != range.second; ++it)
        {
            Creature* boss = it->second;
            if (!boss || !boss->IsInWorld() || !boss->IsAlive() || !boss->isWorldBoss())
                continue;
            seen.insert(boss->GetGUID());
            uint64 const since = firstSeen.emplace(boss->GetGUID(), now).first->second;
            if (!boss->IsInCombat() && now - since < config.standby)
                continue;
            for (Team team : { ALLIANCE, HORDE })
            {
                Key const key{ boss->GetEntry(), team };
                if (raids.count(key) || retry[key] > now)
                    continue;
                if (!Form(boss, key, now))
                    retry[key] = now + 15;
            }
        }
    }
    for (auto it = firstSeen.begin(); it != firstSeen.end(); )
        it = seen.count(it->first) ? std::next(it) : firstSeen.erase(it);
}
}

void LoadConfig()
{
    config.enabled = sConfigMgr->GetBoolDefault("TortoiseBots.WorldBoss.Enable", false);
    config.maximum = std::clamp(sConfigMgr->GetIntDefault("TortoiseBots.WorldBoss.MaxBots", 20), 2, 40);
    config.minimum = std::clamp(sConfigMgr->GetIntDefault("TortoiseBots.WorldBoss.MinBots", 10), 2, int(config.maximum));
    config.level = std::clamp(sConfigMgr->GetIntDefault("TortoiseBots.WorldBoss.MinLevel", 55), 1, 255);
    config.detection = std::clamp(sConfigMgr->GetIntDefault("TortoiseBots.WorldBoss.DetectionRadius", 500), 10, 5000);
    config.assemble = std::clamp(sConfigMgr->GetIntDefault("TortoiseBots.WorldBoss.AssembleRadius", 80), 10, int(config.detection));
    config.engage = std::clamp(sConfigMgr->GetIntDefault("TortoiseBots.WorldBoss.EngageRadius", 100), int(config.assemble), 5000);
    config.cooldown = std::clamp(sConfigMgr->GetIntDefault("TortoiseBots.WorldBoss.CooldownSeconds", 900), 1, 86400);
    config.standby = std::clamp(sConfigMgr->GetIntDefault("TortoiseBots.WorldBoss.StandbySeconds", 60), 0, 86400);
    config.timeout = std::clamp(sConfigMgr->GetIntDefault("TortoiseBots.WorldBoss.EventTimeoutSeconds", 1800), 60, 86400);
}

bool IsResponder(Player const* bot)
{
    if (raids.empty() || !bot || !bot->GetGroup())
        return false;
    ObjectGuid const group = bot->GetGroup()->GetGUID();
    for (auto const& entry : raids)
        if (entry.second.group == group)
            return entry.second.members.count(bot->GetGUID()) != 0;
    return false;
}

bool Holding(Player* bot)
{
    if (holding.empty() || bot->IsInCombat() || !bot->IsAlive() || !bot->GetGroup())
        return false;
    auto it = holding.find(bot->GetGUID());
    return it != holding.end() && it->second == bot->GetGroup()->GetGUID() && Available(bot->GetGUID());
}

void Tick(std::uint32_t diff)
{
    elapsed += diff;
    if (elapsed < nextPass)
        return;
    nextPass = elapsed + 1000;
    uint64 const now = 1 + elapsed / 1000;
    auto previous = std::move(holding);
    holding.clear();
    if (config.enabled && BotMgr::Instance().RaidsEnabled())
        Discover(now);
    else
        firstSeen.clear();
    for (auto it = raids.begin(); it != raids.end(); )
    {
        Raid& raid = it->second;
        Group* group = sGroupMgr->GetGroupByGUID(raid.group);
        if (UpdateRaid(raid, group, now))
        {
            ++it;
            continue;
        }
        // A player joining or taking command ends automation but preserves their party.
        if (group && std::all_of(group->GetMemberSlots().begin(), group->GetMemberSlots().end(),
            [&](auto const& slot) { return raid.members.count(slot.guid) && BotMgr::Instance().IsFreePoolBot(slot.guid)
                && BotMgr::Instance().MasterOf(slot.guid).IsEmpty(); }))
            Disband(group);
        retry[it->first] = now + config.cooldown;
        TC_LOG_INFO("tortoisebots", "[world_boss] released entry={} team={}", it->first.first, uint32(it->first.second));
        it = raids.erase(it);
    }
    for (auto const& entry : previous)
        if (!holding.count(entry.first))
            StopApproach(BotMgr::Instance().FindBot(entry.first));
}
}
