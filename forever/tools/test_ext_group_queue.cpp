// g++ -std=c++20 -Iforever/src forever/tools/test_ext_group_queue.cpp && ./a.out   (MSVC: cl /std:c++20 /EHsc /I forever\src)
#include "host/TbLfgFillPure.h"
#include "host/ext/TbExtGroupQueuePure.h"

#include <cstdio>
#include <map>
#include <set>

using namespace TortoiseBots;
using namespace TortoiseBots::ext::groupqueue;

static int failed = 0, checks = 0;
#define CHECK(x) do { ++checks; if (!(x)) { ++failed; std::printf("FAIL line %d: %s\n", __LINE__, #x); } } while (0)

// Several players waiting for one pool, with the fill's own picking rules: one bot per pass, served in joining order.
static void SeveralPlayersShareOnePool(std::size_t bots, bool expectAllFull)
{
    std::vector<lfgfill::CandidateFacts> pool(bots);
    for (std::size_t i = 0; i < bots; ++i)
    {
        lfgfill::CandidateFacts& bot = pool[i];
        bot.inWorld = bot.free = bot.alive = bot.hasBrain = true;
        bot.level = 30;
        bot.team = 469;
        bot.naturalRoles = i % 5 == 0 ? lfgfill::RoleTank : i % 5 == 1 ? lfgfill::RoleHealer : lfgfill::RoleDps;
    }
    struct Waiting { std::uint64_t joined; std::vector<std::uint8_t> roles; std::vector<std::size_t> took; };
    std::map<std::uint64_t, Waiting> entries = { { 900, { 1, {}, {} } }, { 100, { 2, {}, {} } }, { 500, { 3, {}, {} } } };
    std::vector<std::uint64_t> finished;
    for (int pass = 0; pass < 100; ++pass)
    {
        std::vector<std::pair<std::uint64_t, std::uint64_t>> turns;
        for (auto const& [key, entry] : entries)
            turns.emplace_back(entry.joined, key);
        int budget = 1;
        for (std::uint64_t key : ServeOrder(turns))
        {
            Waiting& entry = entries[key];
            std::vector<std::uint8_t> const missing = lfgfill::MissingSlots(lfgfill::RoleDps, entry.roles);
            if (!budget || missing.empty())
                continue;
            lfgfill::Choice const choice = lfgfill::PickCandidate(pool, missing.front(), 30, 469, false, 0);
            if (choice.index < 0)
                continue;
            pool[std::size_t(choice.index)].free = false;
            pool[std::size_t(choice.index)].grouped = true;
            entry.roles.push_back(missing.front());
            entry.took.push_back(std::size_t(choice.index));
            --budget;
            if (lfgfill::MissingSlots(lfgfill::RoleDps, entry.roles).empty())
                finished.push_back(key);
        }
    }
    std::set<std::size_t> unique;
    std::size_t total = 0;
    for (auto const& [key, entry] : entries)
    {
        unique.insert(entry.took.begin(), entry.took.end());
        total += entry.took.size();
        CHECK(entry.took.size() <= 4);
    }
    CHECK(unique.size() == total);
    CHECK(!finished.empty() && finished.front() == 900);
    CHECK((finished.size() == 3) == expectAllFull);
}

int main()
{
    Request r = Parse("join 4294967295 healer");
    CHECK(r.action == Action::Join && r.dungeon == 4294967295u && r.role == "healer");
    CHECK(Parse("join 33 tank").action == Action::Join && Parse("join 33 dps").action == Action::Join);
    CHECK(Parse("status").action == Action::Status && Parse(" leave ").action == Action::Leave);
    for (char const* bad : { "", "join", "join 33", "join 0 tank", "join x tank", "join 33 damage", "join 33 tank now", "join 4294967296 tank",
             "status me", "leave now", "queue" })
        CHECK(Parse(bad).action == Action::None);

    CHECK((ServeOrder({ { 3, 10 }, { 1, 30 }, { 2, 20 } }) == std::vector<std::uint64_t>{ 30, 20, 10 }));
    CHECK(ServeOrder({}).empty());
    CHECK(FitsParty(5) && FitsParty(0) && !FitsParty(10) && !FitsParty(20) && !FitsParty(40));

    SeveralPlayersShareOnePool(15, true);
    SeveralPlayersShareOnePool(10, false);

    std::printf("%s: %d checks\n", failed ? "FAILED" : "OK", checks);
    return failed != 0;
}
