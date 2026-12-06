// Implemented inline by ReachTargetActions.h, except the stand-pull leash hook (#945).
#include "ReachTargetActions.h"
#include "playerbot/policy/combat/StandPullLeashPolicy.h"
#include "host/TbGuidKey.h"
#include "host/run/TbRunPlan.h"
#include <unordered_map>

namespace
{
constexpr uint32 kStandPullWalkBackMs = 3000;
}

int ai::StandPullLeashVerdict(PlayerbotAI* ai, Player* bot, Unit* target, float reachYd, float& wx, float& wy, float& wz)
{
    if (!ai || !bot || !target || !target->IsInWorld() || target->GetMapId() != bot->GetMapId() ||
        sServerFacade.IsFriendlyTo(bot, target))
        return 0;
    // The tank picks up what hits the party; its pullback's anchor already brings it back to the stand.
    if (PlayerbotAI::IsTank(bot, true))
        return 0;
    StandPullLeash leash;
    StandPullReachFacts facts;
    uint64_t tankTarget = 0;
    if (!TortoiseBots::run::StandLeashOfMember(bot, leash.x, leash.y, leash.z, leash.fightMs, facts.tankFighting, tankTarget))
        return 0;
    leash.on = true;
    facts.melee = !ai->IsRanged(bot) && !PlayerbotAI::IsHeal(bot, true);
    facts.bx = bot->GetPositionX();
    facts.by = bot->GetPositionY();
    facts.bz = bot->GetPositionZ();
    facts.tx = target->GetPositionX();
    facts.ty = target->GetPositionY();
    facts.tz = target->GetPositionZ();
    facts.reachYd = reachYd;
    facts.tanksTarget = tankTarget && tankTarget == TortoiseBots::guid::Key(target->GetGUID());
    Unit* const victim = target->GetVictim();
    Player* const victimOwner = victim ? victim->GetCharmerOrOwnerPlayerOrPlayerItself() : nullptr;
    facts.targetHitsParty = victimOwner && (victimOwner == bot || bot->IsInSameRaidWith(victimOwner));
    switch (StandPullLeashReach(leash, facts, wx, wy, wz))
    {
        case StandPullReach::Free:
            return 0;
        case StandPullReach::Hold:
            return 1;
        case StandPullReach::WalkBack:
            break;
    }
    // One walk back per member per kStandPullWalkBackMs (the map's own thread owns its bots: one table per thread).
    thread_local std::unordered_map<uint64, uint32> lastWalkBack;
    uint32 const now = WorldTimer::getMSTime();
    uint64 const key = TortoiseBots::guid::Key(bot->GetGUID());
    auto const last = lastWalkBack.find(key);
    if (last != lastWalkBack.end() && now - last->second < kStandPullWalkBackMs)
        return 1;
    if (lastWalkBack.size() > 4096)
        lastWalkBack.clear();
    lastWalkBack[key] = now;
    return 2;
}
