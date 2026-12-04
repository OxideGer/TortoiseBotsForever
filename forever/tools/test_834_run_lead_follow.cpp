// Standalone check of host/run/TbRunFollowPure.h: a commander binding never moves a live bot-led run's lead, and the
// party follows the lead, never the commander.
//   cd <worktree> && g++ -std=c++20 -I forever/src forever/tools/test_834_run_lead_follow.cpp -o /tmp/test_834_run_lead_follow && /tmp/test_834_run_lead_follow
#include "host/run/TbRunFollowPure.h"

#include <cstdio>

using TortoiseBots::run::ChooseLeadFallback;
using TortoiseBots::run::ChooseMasterTarget;
using TortoiseBots::run::LeadFallbackChoice;
using TortoiseBots::run::MasterMoveAllowed;
using TortoiseBots::run::MasterTarget;

namespace
{
int checks = 0;
int failures = 0;

void Check(bool ok, char const* what)
{
    ++checks;
    if (!ok)
    {
        ++failures;
        std::printf("FAIL: %s\n", what);
    }
}
}

int main()
{
    // The two acceptance cases: a commander bound during an active run keeps the lead on its plan position, and a
    // commander on another map never becomes its follow or teleport target.
    Check(ChooseMasterTarget(true, true, true) == MasterTarget::Nobody, "run active, lead bound to a commander: the lead follows nobody");
    Check(ChooseMasterTarget(true, true, true) != MasterTarget::GroupMaster, "run active, lead: the binding's master target is not taken at all");
    Check(!MasterMoveAllowed(true, true), "run active, lead: no catch-up or rescue move to its commander on another map");

    // A run member follows the lead it was bound to, even when the binding names the commander (the same map or not).
    Check(ChooseMasterTarget(true, false, true) == MasterTarget::RunLead, "run active, member: the run's lead, never the commander");
    Check(MasterMoveAllowed(true, false), "run active, member: the ordinary rescue still applies");

    // A member whose lead cannot be read (another map, a ghost at the graveyard, logged out) takes the fallback, never
    // the commanded branch that would walk it after the commander.
    Check(ChooseMasterTarget(true, false, false) == MasterTarget::LeadUnreadable, "run active, member, lead unreadable: the fallback, never the commander's branch");
    Check(ChooseMasterTarget(true, false, false) != MasterTarget::GroupMaster, "run active, member, lead unreadable: not the binding's rule");
    Check(ChooseLeadFallback(true, false) == LeadFallbackChoice::GroupMaster, "unreadable lead: the group master when it is not the commander");
    Check(ChooseLeadFallback(true, true) == LeadFallbackChoice::StandStill, "unreadable lead, group master is the commander: the bot stands still");
    Check(ChooseLeadFallback(false, false) == LeadFallbackChoice::StandStill, "unreadable lead, no group master: the bot stands still");
    Check(ChooseLeadFallback(false, true) == LeadFallbackChoice::StandStill, "unreadable lead, no group master but the commander: the bot stands still");

    // No bot-led run (none, or a player-led one the player drives): the binding's rule is unchanged.
    Check(ChooseMasterTarget(false, false, true) == MasterTarget::GroupMaster, "no bot-led run: the group master");
    Check(ChooseMasterTarget(false, true, true) == MasterTarget::GroupMaster, "no bot-led run: a party leader keeps the group master");
    Check(ChooseMasterTarget(false, false, false) == MasterTarget::GroupMaster, "no bot-led run, lead unreadable: the group master");
    Check(MasterMoveAllowed(false, true), "no bot-led run: the catch-up and rescue still apply");
    Check(MasterMoveAllowed(false, false), "no bot-led run, member: the catch-up and rescue still apply");

    if (failures)
    {
        std::printf("RESULT: FAIL (%d of %d checks)\n", failures, checks);
        return 1;
    }
    std::printf("RESULT: PASS (%d checks)\n", checks);
    return 0;
}
