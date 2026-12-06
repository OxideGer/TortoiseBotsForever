// Implemented inline by ReachTargetActions.h, except the stand-pull leash hook (#945).
#include "ReachTargetActions.h"
#include "playerbot/policy/combat/StandPullLeashPolicy.h"
#include "host/run/TbRunPlan.h"

bool ai::StandPullHoldsReach(PlayerbotAI* ai, Player* bot, Unit* target, float reachYd)
{
    if (!ai || !bot || !target || !target->IsInWorld() || target->GetMapId() != bot->GetMapId() ||
        sServerFacade.IsFriendlyTo(bot, target))
        return false;
    // The tank picks up what hits the party; its pullback's anchor already brings it back to the stand.
    if (PlayerbotAI::IsTank(bot, true))
        return false;
    StandPullLeash leash;
    uint32_t fightMs = 0;
    if (!TortoiseBots::run::StandLeashOfMember(bot, leash.x, leash.y, leash.z, fightMs))
        return false;
    leash.on = true;
    leash.fightMs = fightMs;
    bool const melee = !ai->IsRanged(bot) && !PlayerbotAI::IsHeal(bot, true);
    if (!StandPullLeashHoldsReach(leash, melee, bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ(),
            target->GetPositionX(), target->GetPositionY(), target->GetPositionZ(), reachYd))
        return false;
    if (!bot->IsStopped())
        ai->StopMoving();
    return true;
}
