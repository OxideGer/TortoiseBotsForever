// g++ -std=c++20 -Iforever/src forever/tools/test_ext_self_plan.cpp && ./a.out   (MSVC: cl /std:c++20 /EHsc /I forever\src)
#include "host/ext/TbExtSelfPlanPure.h"

#include <cstdio>
#include <numeric>
#include <set>
#include <tuple>

using namespace TortoiseBots::ext::self;

static int failed = 0, checks = 0;
#define CHECK(x) do { ++checks; if (!(x)) { ++failed; std::printf("FAIL line %d: %s\n", __LINE__, #x); } } while (0)

static std::vector<std::uint64_t> Ids(int n)
{
    std::vector<std::uint64_t> ids(n);
    std::iota(ids.begin(), ids.end(), 1);
    return ids;
}

static int On(std::vector<HealDuty> const& d, std::uint64_t tank)
{
    int n = 0;
    for (HealDuty const& duty : d)
        n += duty.tank == tank;
    return n;
}

static int Groups(std::vector<HealDuty> const& d)
{
    std::uint8_t all = 0;
    for (HealDuty const& duty : d)
        all |= duty.groups;
    return all;
}

int main()
{
    CHECK(Distribute({}, { { 100, true, 1 } }, 1, HealPlan::Raid).empty());
    auto d = Distribute(Ids(2), { { 100, true, 1 } }, 1, HealPlan::Party);
    CHECK(d[0].tank == 100 && d[1].tank == 0 && d[1].groups == 0);
    d = Distribute(Ids(2), {}, 1, HealPlan::Party);
    CHECK(d[0].tank == 0);

    // Two healers stay on the main tank; with three one of them has the groups.
    d = Distribute(Ids(2), { { 100, true, 1 } }, 0xFF, HealPlan::Raid);
    CHECK(On(d, 100) == 2);
    d = Distribute(Ids(3), { { 101, false, 0 }, { 100, true, 1 } }, 0xFF, HealPlan::Raid);
    CHECK(On(d, 100) == 2 && d[2].groups == 0xFF);

    // Nine healers, three tanks: a third stays on the groups at least, the fighting off-tank comes before the idle one.
    d = Distribute(Ids(9), { { 100, true, 1 }, { 101, false, 0 }, { 102, false, 2 } }, 0xFF, HealPlan::Raid);
    CHECK(On(d, 100) == 2 && On(d, 101) == 1 && On(d, 102) == 1 && d[2].tank == 102);
    CHECK(Groups(d) == 0xFF && On(d, 0) == 5);
    d = Distribute(Ids(4), { { 100, true, 1 }, { 101, false, 0 }, { 102, false, 2 } }, 0x07, HealPlan::Raid);
    CHECK(On(d, 100) == 2 && On(d, 102) == 1 && On(d, 101) == 0 && d[3].groups == 0x07);

    // Patchwerk: one in six on the groups, the rest on the tanks.
    d = Distribute(Ids(12), { { 100, true, 1 }, { 101, false, 0 }, { 102, false, 0 } }, 0xFF, HealPlan::Patchwerk);
    CHECK(On(d, 0) == 2 && On(d, 100) == 2 && On(d, 101) == 4 && On(d, 102) == 4 && Groups(d) == 0xFF);

    // More healers than groups: every healer has one.
    d = Distribute(Ids(5), {}, 0x03, HealPlan::Raid);
    for (HealDuty const& duty : d)
        CHECK(duty.groups == 1 || duty.groups == 2);
    CHECK(GroupsWord(0x05) == "G13" && GroupsWord(0) == "-" && GroupsWord(0xFF) == "G12345678");

    CHECK(KickLead({}) == 0);
    CHECK(KickLead({ { 1, false }, { 2, true }, { 3, true } }) == 2);
    CHECK(MayKick(2, 2, false, 3000) && MayKick(2, 2, true, 3000));
    CHECK(!MayKick(3, 2, false, 701) && MayKick(3, 2, false, 700) && !MayKick(3, 2, true, 100));
    CHECK(MayKick(3, 0, false, 3000));
    CHECK(ThreatHold(900, 1000) && !ThreatHold(899, 1000) && !ThreatHold(5000, 0));

    std::set<std::tuple<std::uint32_t, std::uint32_t, int, std::uint32_t, std::uint32_t>> seen;
    for (ExtraRule const& r : kExtraRules)
    {
        CHECK(!r.source.empty() && r.map && r.boss);
        bool const unit = r.kind == RuleKind::KillFirst || r.kind == RuleKind::LeaveAlone;
        CHECK(unit ? (r.target && !r.spell && r.target != r.boss) : (r.spell && !r.target));
        CHECK(r.kind != RuleKind::KillFirst || r.priority);
        CHECK(seen.insert({ r.map, r.boss, int(r.kind), r.target, r.spell }).second);
    }
    std::printf("%s: %d checks\n", failed ? "FAILED" : "OK", checks);
    return failed != 0;
}
