// Standalone test of the `.bot summon` instance party rule (forever/src/host/TbSummonPartyPure.h, #842):
//   g++ -std=c++17 -O1 -Wall -Wextra -I forever/src forever/tools/test_summon_party.cpp -o /tmp/test_summon_party && /tmp/test_summon_party
// Run by forever/tools/test_summon_party_wiring.py.
#include "host/TbSummonPartyPure.h"

#include <cstdio>
#include <string_view>

namespace h4 = TortoiseBots::h4;

static int g_checks = 0, g_fail = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_fail; std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)

namespace
{
// The caller stands in a dungeon copy its own party owns; the bot is in no party.
h4::SummonPartyFacts InOwnedCopy()
{
    h4::SummonPartyFacts f;
    f.destInstanceable = true;
    f.callerHasGroup = true;
    f.instanceOwned = true;
    f.instanceOwnedByCallersGroup = true;
    return f;
}

bool Is(h4::SummonPartyPlan const& plan, char const* code) { return std::string_view(plan.code) == code; }
bool Changes(h4::SummonPartyPlan const& plan) { return plan.join || plan.claim; }
} // namespace

int main()
{
    // case: open_world_no_party_change
    // Outside an instance nothing about the party matters: an owned bot in another party is summoned as it is, never moved.
    {
        h4::SummonPartyFacts f;
        f.botHasGroup = true;
        h4::SummonPartyPlan const plan = h4::PlanSummonParty(f);
        CHECK(!plan.Refused());
        CHECK(!Changes(plan));
    }

    // case: gm_bot_enters_any_copy
    {
        h4::SummonPartyFacts f = InOwnedCopy();
        f.botIsGameMaster = true;
        f.botHasGroup = true;                 // even in another party
        f.instanceOwnedByCallersGroup = false;
        h4::SummonPartyPlan const plan = h4::PlanSummonParty(f);
        CHECK(!plan.Refused());
        CHECK(!Changes(plan));
    }

    // case: party_bot_in_owned_copy_needs_nothing
    {
        h4::SummonPartyFacts f = InOwnedCopy();
        f.botHasGroup = true;
        f.botInCallersGroup = true;
        h4::SummonPartyPlan const plan = h4::PlanSummonParty(f);
        CHECK(!plan.Refused());
        CHECK(!Changes(plan));
    }

    // case: party_bot_in_unowned_copy_claims_only
    {
        h4::SummonPartyFacts f = InOwnedCopy();
        f.botHasGroup = true;
        f.botInCallersGroup = true;
        f.instanceOwned = false;
        f.instanceOwnedByCallersGroup = false;
        h4::SummonPartyPlan const plan = h4::PlanSummonParty(f);
        CHECK(!plan.Refused());
        CHECK(!plan.join);
        CHECK(plan.claim);
    }

    // case: ungrouped_bot_joins_the_owning_party
    {
        h4::SummonPartyFacts const f = InOwnedCopy();
        h4::SummonPartyPlan const plan = h4::PlanSummonParty(f);
        CHECK(!plan.Refused());
        CHECK(plan.join);
        CHECK(!plan.claim);
    }

    // case: solo_caller_and_ungrouped_bot_join_and_claim
    // The caller entered the copy alone: a party is made at the join and claims the copy once the teleport started.
    {
        h4::SummonPartyFacts f;
        f.destInstanceable = true;
        h4::SummonPartyPlan const plan = h4::PlanSummonParty(f);
        CHECK(!plan.Refused());
        CHECK(plan.join);
        CHECK(plan.claim);
    }

    // case: bot_in_another_party_is_refused_not_pulled_out (review point 2)
    {
        h4::SummonPartyFacts f = InOwnedCopy();
        f.botHasGroup = true;
        f.botInCallersGroup = false;
        h4::SummonPartyPlan const plan = h4::PlanSummonParty(f);
        CHECK(Is(plan, "in-other-group"));
        CHECK(!Changes(plan));
        f.callerHasGroup = false;             // a solo caller too
        f.instanceOwned = false;
        f.instanceOwnedByCallersGroup = false;
        CHECK(Is(h4::PlanSummonParty(f), "in-other-group"));
    }

    // case: copy_owned_by_another_party_is_refused
    {
        h4::SummonPartyFacts f = InOwnedCopy();
        f.instanceOwnedByCallersGroup = false;   // the caller's party is not the owner
        h4::SummonPartyPlan plan = h4::PlanSummonParty(f);
        CHECK(Is(plan, "not-in-group"));
        CHECK(!Changes(plan));
        f.callerHasGroup = false;                // a caller who left the owning party inside the copy
        plan = h4::PlanSummonParty(f);
        CHECK(Is(plan, "not-in-group"));
        CHECK(!Changes(plan));
    }

    // case: every_consistent_fact_set (the class: a refusal never changes anything; a bot in a party is never moved)
    {
        int combos = 0;
        for (int bits = 0; bits < 128; ++bits)
        {
            h4::SummonPartyFacts f;
            f.destInstanceable = bits & 1;
            f.botIsGameMaster = bits & 2;
            f.callerHasGroup = bits & 4;
            f.botHasGroup = bits & 8;
            f.botInCallersGroup = bits & 16;
            f.instanceOwned = bits & 32;
            f.instanceOwnedByCallersGroup = bits & 64;
            if (f.botInCallersGroup && !(f.callerHasGroup && f.botHasGroup))
                continue;
            if (f.instanceOwnedByCallersGroup && !(f.instanceOwned && f.callerHasGroup))
                continue;
            ++combos;
            h4::SummonPartyPlan const plan = h4::PlanSummonParty(f);
            if (plan.Refused())
            {
                CHECK(!Changes(plan));
                CHECK(plan.text[0] != '\0');
            }
            if (f.botHasGroup)
                CHECK(!plan.join);                                   // never Ungroup + join: the bot's own party is kept
            if (plan.join)
                CHECK(f.destInstanceable && !f.botIsGameMaster && !f.botHasGroup);
            if (plan.claim)
                CHECK(f.destInstanceable && !f.instanceOwned);       // never takes a copy from its owner
            if (!f.destInstanceable || f.botIsGameMaster)
                CHECK(!plan.Refused() && !Changes(plan));
            if (f.destInstanceable && !f.botIsGameMaster && !plan.Refused())
            {
                // After the plan the bot is in the caller's party, and that party owns (or claims) the copy: the core's entry rule.
                bool const botInParty = f.botInCallersGroup || plan.join;
                bool const partyOwns = f.instanceOwnedByCallersGroup || plan.claim;
                CHECK(botInParty && partyOwns);
            }
        }
        CHECK(combos > 0);
    }

    std::printf("%d checks, %d failed\n", g_checks, g_fail);
    return g_fail ? 1 : 0;
}
