// g++ -std=c++17 -Wall -Wextra tools/test_interrupt_rotation_policy.cpp -o /tmp/test_interrupt_rotation_policy && /tmp/test_interrupt_rotation_policy

#include "../ai/playerbot/policy/combat/InterruptRotationPolicy.h"

#include <algorithm>
#include <cstdint>
#include <iostream>
#include <vector>

#define CHECK(x) do { \
    if (!(x)) { \
        std::cerr << "Assertion failed at line " << __LINE__ << ": " #x "\n"; \
        std::exit(1); \
    } \
} while (0)

using namespace ai;

int main()
{
    std::cout << "Starting TortoiseBots interrupt-rotation policy tests...\n";

    // Key off: the pick is the old tier, and a listed cast is not read.
    CHECK(InterruptTargetTierFor(false, true, false, false, false) == 0);
    CHECK(InterruptTargetTierFor(false, false, true, false, false) == 1);
    CHECK(InterruptTargetTierFor(false, false, false, false, false) == 1);
    CHECK(InterruptTargetTierFor(false, true, true, true, false) == kInterruptTargetRejected);
    CHECK(InterruptTargetTierFor(false, true, true, false, true) == kInterruptTargetRejected);
    std::cout << "  [PASS] order off: the pre-rotation tiers are unchanged\n";

    // Key on: a listed cast outranks a heal/CC cast, which outranks a plain one.
    CHECK(InterruptTargetTierFor(true, false, true, false, false) == kInterruptTargetListed);
    CHECK(InterruptTargetTierFor(true, true, false, false, false) == kInterruptTargetPriority);
    CHECK(InterruptTargetTierFor(true, false, false, false, false) == kInterruptTargetPlain);
    CHECK(InterruptTargetTierFor(true, true, true, false, false) == kInterruptTargetListed);
    CHECK(InterruptTargetTierFor(true, false, true, true, false) == kInterruptTargetRejected);
    CHECK(InterruptTargetTierFor(true, false, true, false, true) == kInterruptTargetRejected);
    std::cout << "  [PASS] order on: listed beats priority beats plain; claims and charm still reject\n";

    // Plan list membership and the hand-row override.
    std::vector<std::uint32_t> const plan = {5187, 700, 9532};
    CHECK(PlanInterruptListed(plan, 700));
    CHECK(!PlanInterruptListed(plan, 8147));
    CHECK(!PlanInterruptListed(plan, 0));
    CHECK(MustInterruptCast(false, false, true));
    CHECK(!MustInterruptCast(false, false, false));
    CHECK(MustInterruptCast(true, true, false));
    CHECK(!MustInterruptCast(true, false, true)); // the hand rows win: the plan does not add another spell
    std::cout << "  [PASS] plan list and hand rows: a caster with hand rows ignores the plan list\n";

    // Ranking: ready+in range first, nearest first, guid breaks ties; a
    // cooldown or out-of-range kicker falls behind.
    std::vector<InterruptKicker> kickers = {
        {10, true, true, 20.0f},
        {20, true, true, 5.0f},
        {30, false, true, 1.0f},
        {40, true, false, 2.0f},
        {20, true, true, 5.0f}, // duplicate guid is listed once
        {0, true, true, 0.0f},  // no guid is not a kicker
    };
    std::vector<std::uint64_t> order = RankInterruptKickers(kickers);
    CHECK(order.size() == 4);
    CHECK(order[0] == 20); // ready and nearest
    CHECK(order[1] == 10);
    CHECK(order[2] == 40); // ready but out of range
    CHECK(order[3] == 30); // on cooldown
    std::cout << "  [PASS] kickers rank by readiness, range and distance\n";

    // Two kickers at the same distance are ordered by guid, not by the order
    // the group slots were read in.
    std::vector<InterruptKicker> tied = {{90, true, true, 7.0f}, {80, true, true, 7.0f}};
    CHECK(RankInterruptKickers(tied)[0] == 80);
    std::reverse(tied.begin(), tied.end());
    CHECK(RankInterruptKickers(tied)[0] == 80);
    std::cout << "  [PASS] the order does not depend on the input order\n";

    // The registry latches the order once per fight: a cooldown coming up or
    // the input order changing on later ticks does not reshuffle rank 0.
    std::uint64_t const group = 9001, self = 20;
    InterruptRotationRegistry::Clear(group);
    std::vector<InterruptKicker> const first = {{10, true, true, 20.0f}, {20, true, true, 5.0f}};
    CHECK(InterruptRotationRegistry::RankOf(group, self, true, 1000, &first) == 0);
    CHECK(InterruptRotationRegistry::HasLiveOrder(group, true, 1100));
    std::vector<InterruptKicker> const later = {{10, true, true, 1.0f}, {20, false, false, 20.0f}};
    CHECK(InterruptRotationRegistry::RankOf(group, self, true, 2000, &later) == 0);
    CHECK(InterruptRotationRegistry::RankOf(group, 10, true, 2100, &later) == 1);
    CHECK(InterruptRotationRegistry::RankOf(group, 30, true, 2200, &later) == kInterruptNoRank);
    std::cout << "  [PASS] the rank order is stable across ticks\n";

    // A fight with no call for longer than the idle window forgets the order,
    // and the next fight ranks again.
    CHECK(!InterruptRotationRegistry::HasLiveOrder(group, true, 2200 + kInterruptFightIdleMs + 1));
    std::vector<InterruptKicker> const second = {{10, true, true, 1.0f}, {20, true, true, 50.0f}};
    CHECK(InterruptRotationRegistry::RankOf(group, self, true, 9000, &second) == 1);
    CHECK(InterruptRotationRegistry::RankOf(group, 10, true, 9001, NULL) == 0);
    std::cout << "  [PASS] a new fight ranks the kickers again\n";

    // Rank 2 is never due; rank 1 is due only after the backup delay from the
    // first sighting of the still-running cast.
    uint64_t const target = 777;
    InterruptRotationRegistry::Clear(group);
    std::vector<InterruptKicker> const three = {{10, true, true, 1.0f}, {20, true, true, 5.0f}, {30, true, true, 9.0f}};
    CHECK(InterruptRotationRegistry::RankOf(group, 10, true, 1000, &three) == 0);
    CHECK(InterruptRotationRegistry::RankOf(group, 20, true, 1001, NULL) == 1);
    CHECK(InterruptRotationRegistry::RankOf(group, 30, true, 1002, NULL) == 2);
    InterruptRotationRegistry::NoteListedCast(group, target, 1000);
    CHECK(InterruptRotationRegistry::ListedCastAgeMs(group, target, 1000) == 0);
    CHECK(InterruptRotationRegistry::ListedCastAgeMs(group, target, 1600) == 600);
    CHECK(!InterruptBackupDue(true, true, 1, 600));
    CHECK(InterruptBackupDue(true, true, 1, kInterruptBackupDelayMs));
    CHECK(!InterruptBackupDue(true, true, 0, kInterruptBackupDelayMs));
    CHECK(!InterruptBackupDue(true, true, 2, kInterruptBackupDelayMs));
    CHECK(!InterruptBackupDue(true, false, 1, kInterruptBackupDelayMs));
    CHECK(!InterruptBackupDue(false, true, 1, kInterruptBackupDelayMs));
    // A cast first seen long ago keeps its first sighting (rank 1 waits from
    // the start of the cast, not from its own last look).
    InterruptRotationRegistry::NoteListedCast(group, target, 1500);
    CHECK(InterruptRotationRegistry::ListedCastAgeMs(group, target, 1800) == 800);
    CHECK(InterruptRotationRegistry::ListedCastAgeMs(group, 778, 1800) == kInterruptNoAge);
    std::cout << "  [PASS] the backup is due only for rank 1 after the delay, and the cast clock is kept\n";

    // A cast seen only after a long gap is a new cast, not the old one.
    CHECK(InterruptRotationRegistry::ListedCastAgeMs(group, target, 1800 + kInterruptFightIdleMs + 1) ==
        kInterruptNoAge);
    InterruptRotationRegistry::Clear(group);

    std::cout << "All interrupt-rotation policy tests passed.\n";
    return 0;
}
