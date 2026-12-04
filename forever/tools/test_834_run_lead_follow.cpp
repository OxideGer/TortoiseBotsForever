// Standalone check of host/run/TbRunFollowPure.h: a commander binding never moves a live bot-led run's lead, and the
// party follows the lead, never the commander.
//   cd <worktree> && g++ -std=c++20 -I forever/src forever/tools/test_834_run_lead_follow.cpp -o /tmp/test_834_run_lead_follow && /tmp/test_834_run_lead_follow
#include "host/run/TbRunFollowPure.h"

#include <cstdio>

using TortoiseBots::run::ChooseMasterTarget;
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
    Check(ChooseMasterTarget(true, true) == MasterTarget::Nobody, "run active, lead bound to a commander: the lead follows nobody");
    Check(ChooseMasterTarget(true, true) != MasterTarget::GroupMaster, "run active, lead: the binding's master target is not taken at all");
    Check(!MasterMoveAllowed(true, true), "run active, lead: no catch-up or rescue move to its commander on another map");

    // A run member follows the lead it was bound to, even when the binding names the commander (the same map or not).
    Check(ChooseMasterTarget(true, false) == MasterTarget::RunLead, "run active, member: the run's lead, never the commander");
    Check(MasterMoveAllowed(true, false), "run active, member: the ordinary rescue still applies");

    // No bot-led run (none, or a player-led one the player drives): the binding's rule is unchanged.
    Check(ChooseMasterTarget(false, false) == MasterTarget::GroupMaster, "no bot-led run: the group master");
    Check(ChooseMasterTarget(false, true) == MasterTarget::GroupMaster, "no bot-led run: a party leader keeps the group master");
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
