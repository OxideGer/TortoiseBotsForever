// g++ -std=c++20 -I. -Iforever/src forever/tools/test_ext_raid_quote.cpp && ./a.out
#include "host/ext/TbExtRaidQuotePure.h"
#include "host/TbAddonVerbsPure.h"

#include <cstdio>

using namespace TortoiseBots;
using namespace TortoiseBots::ext::pure;

static int failed = 0;
static int checks = 0;
#define CHECK(x) do { ++checks; if (!(x)) { ++failed; std::printf("FAIL line %d: %s\n", __LINE__, #x); } } while (0)

int main()
{
    std::string const terms = RaidTerms(9, 1, 2, 6, 3, 60, 1234500);
    CHECK(terms == "9:1:2:6:3:60:1234500");

    std::string words;
    std::string got;
    CHECK(SplitRaidConfirm("  MC   t3 ", words, got) && words == "mc t3" && got.empty());
    CHECK(SplitRaidConfirm("mc T3 confirm=" + terms, words, got) && words == "mc t3" && got == terms);
    CHECK(!SplitRaidConfirm("mc confirm=", words, got) && !SplitRaidConfirm("mc confirm=1 confirm=1", words, got));

    QuoteBook quotes(1000);
    CHECK(!quotes.Take(1, "mc", terms, 0));
    quotes.Issue(1, "mc", terms, 0);
    CHECK(!quotes.Take(2, "mc", terms, 1));
    CHECK(quotes.Take(1, "mc", terms, 1));
    CHECK(!quotes.Take(1, "mc", terms, 1));
    quotes.Issue(1, "mc", terms, 0);
    CHECK(!quotes.Take(1, "bwl", terms, 1) && !quotes.Take(1, "mc", terms, 1));
    quotes.Issue(1, "mc", terms, 0);
    CHECK(!quotes.Take(1, "mc", RaidTerms(9, 1, 2, 6, 3, 60, 1), 1));
    quotes.Issue(1, "mc", terms, 0);
    CHECK(!quotes.Take(1, "mc", terms, 1000) && quotes.Size() == 0);

    CHECK(WithinBudget(0, 100, 100) && WithinBudget(60, 40, 100) && !WithinBudget(60, 41, 100) && !WithinBudget(101, 0, 100));
    CHECK(WithinBudget(0, 0, 0) && !WithinBudget(0, 1, 0));

    CHECK(RaidHireAvailable(true, true, true, 39) && !RaidHireAvailable(true, true, false, 39) &&
        !RaidHireAvailable(true, false, true, 39) && !RaidHireAvailable(false, true, true, 39) && !RaidHireAvailable(true, true, true, 4));

    auto const line = addonverbs::Summarize("hire", { "TortoiseBots: hire raid: ok 9 companions: 1 tank / 2 healer / 6 dps." });
    CHECK(line.ok && line.count == 9);
    auto const refused = addonverbs::Summarize("hire", { "TortoiseBots: hire raid: You do not have enough gold." });
    CHECK(!refused.ok);

    std::printf("%s: %d checks\n", failed ? "FAILED" : "OK", checks);
    return failed != 0;
}
