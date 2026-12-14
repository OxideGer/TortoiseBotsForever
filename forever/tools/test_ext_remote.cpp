// g++ -std=c++20 -Iforever/src forever/tools/test_ext_remote.cpp && ./a.out   (MSVC: cl /std:c++20 /EHsc /I forever\src)
// The rules of the prep, bag, bank and remote verbs (host/ext/TbExtRemotePure.h). The expected rows are the ones
// TortoiseBotsForeverPanel_Remote.lua matches.
#include "host/ext/TbExtRemotePure.h"

#include <cstdio>

using namespace TortoiseBots::ext::remote;

static int checks = 0;
static int failed = 0;
#define CHECK(x) do { ++checks; if (!(x)) { ++failed; std::printf("FAIL line %d: %s\n", __LINE__, #x); } } while (0)

static void Numbers()
{
    std::uint64_t n = 0;
    std::uint32_t n32 = 0;
    CHECK(ParseNumber("0", n) && n == 0);
    CHECK(ParseNumber("18446744073709551615", n) && n == 18446744073709551615ull);
    CHECK(!ParseNumber("18446744073709551616", n));
    CHECK(!ParseNumber("", n) && !ParseNumber("-1", n) && !ParseNumber("+1", n) && !ParseNumber("1x", n) && !ParseNumber("0x1", n));
    CHECK(ParseNumber32("4294967295", n32) && n32 == 4294967295u);
    CHECK(!ParseNumber32("4294967296", n32));
    CHECK(Words("").empty() && Words("   ").empty());
    CHECK(Words("  a  b\tc ").size() == 3 && Words("  a  b\tc ")[2] == "c");
}

static void Slots()
{
    SlotRef ref;
    CHECK(ParseSlotRef(Words("take 77 255 35"), 1, ref) && ref.guid == 77 && ref.bag == 255 && ref.slot == 35);
    CHECK(ref.Pos() == 0xFF23);
    CHECK(!ParseSlotRef(Words("take 0 255 35"), 1, ref));
    CHECK(!ParseSlotRef(Words("take 77 256 35"), 1, ref));
    CHECK(!ParseSlotRef(Words("take 77 255"), 1, ref));
    CHECK(JudgeSlot({ 77, 255, 35 }, 77) == SlotVerdict::Ok);
    CHECK(JudgeSlot({ 77, 255, 35 }, 78) == SlotVerdict::Changed);
    CHECK(JudgeSlot({ 77, 255, 35 }, 0) == SlotVerdict::Empty);
}

static void Bags()
{
    CHECK(ParseBag({}).op == BagOrder::Op::List);
    BagOrder order = ParseBag(Words("move 9 255 35 30 1"));
    CHECK(order.op == BagOrder::Op::Move && order.from.guid == 9 && order.to.bag == 30 && order.to.slot == 1 && !order.to.guid);
    order = ParseBag(Words("split 9 255 35 30 1 4"));
    CHECK(order.op == BagOrder::Op::Split && order.count == 4);
    order = ParseBag(Words("merge 9 255 35 30 1 10"));
    CHECK(order.op == BagOrder::Op::Merge && order.to.guid == 10);
    CHECK(ParseBag(Words("move 9 255 35 255 35")).op == BagOrder::Op::Invalid);
    CHECK(ParseBag(Words("move 9 255 35 30 1 4")).op == BagOrder::Op::Invalid);
    CHECK(ParseBag(Words("split 9 255 35 30 1 0")).op == BagOrder::Op::Invalid);
    CHECK(ParseBag(Words("split 9 255 35 30 1")).op == BagOrder::Op::Invalid);
    CHECK(ParseBag(Words("merge 9 255 35 30 1 9")).op == BagOrder::Op::Invalid);
    CHECK(ParseBag(Words("destroy 9 255 35 30 1")).op == BagOrder::Op::Invalid);
}

static void Prices()
{
    CHECK(ListPrice(125, 5, 5) == 125);
    CHECK(ListPrice(125, 5, 10) == 250);
    CHECK(ListPrice(10, 200, 1) == 1);          // part of a bundle rounds up, never down to free
    CHECK(ListPrice(10, 0, 3) == 30);
    CHECK(ListPrice(4000000000ull, 1, 255) == 1020000000000ull);

    CHECK(BundledCount(7, 5, false, 0, true) == 10);
    CHECK(BundledCount(7, 5, false, 0, false) == 5);
    CHECK(BundledCount(4, 5, false, 0, false) == 0);
    CHECK(BundledCount(0, 5, false, 0, true) == 0);
    CHECK(BundledCount(20, 5, true, 12, true) == 10);
    CHECK(BundledCount(4000000000u, 20, false, 0, true) == 240);   // never past what one core purchase can deliver
    CHECK(BundledCount(1000, 1000, false, 0, true) == 0);

    BuyFacts f;
    f.have = 10;
    f.count = 5;
    f.after = 15;
    f.bundle = 5;
    f.quoted = f.listed = 125;
    f.charge = 112;
    f.money = 112;
    CHECK(JudgeBuy(f) == BuyVerdict::Ok);
    BuyFacts again = f;
    again.have = 15;                             // the same request a second time
    CHECK(JudgeBuy(again) == BuyVerdict::AlreadyBought);
    BuyFacts dearer = f;
    dearer.listed = 126;
    CHECK(JudgeBuy(dearer) == BuyVerdict::PriceChanged);
    dearer = f;
    dearer.charge = 126;                         // an aura that raises prices may not charge more than was confirmed
    dearer.money = 1000;
    CHECK(JudgeBuy(dearer) == BuyVerdict::PriceChanged);
    BuyFacts sold = f;
    sold.limited = true;
    sold.stock = 4;
    CHECK(JudgeBuy(sold) == BuyVerdict::OutOfStock);
    BuyFacts poor = f;
    poor.money = 111;
    CHECK(JudgeBuy(poor) == BuyVerdict::NoMoney);
    BuyFacts part = f;
    part.count = 4;
    CHECK(JudgeBuy(part) == BuyVerdict::BadCount);
    part.count = 260;
    CHECK(JudgeBuy(part) == BuyVerdict::BadCount);
    part.count = 0;
    CHECK(JudgeBuy(part) == BuyVerdict::BadCount);
}

static void Plans()
{
    std::uint32_t spell = 0, sets = 0;
    CHECK(ParsePlan(Words("plan 1307227 3"), 1, spell, sets) && spell == 1307227 && sets == 3);
    CHECK(!ParsePlan(Words("plan 1307227 4"), 1, spell, sets) && !ParsePlan(Words("plan 1307227 0"), 1, spell, sets));
    CHECK(!ParsePlan(Words("plan 1307227"), 1, spell, sets));

    std::vector<Need> needs;
    AddNeed(needs, Need::Kind::Material, 4470, 2, 3);
    AddNeed(needs, Need::Kind::Material, 4470, 1, 3);
    AddNeed(needs, Need::Kind::Tool, 4470, 1, 3);
    AddNeed(needs, Need::Kind::Tool, 4470, 1, 3);
    AddNeed(needs, Need::Kind::Category, 12, 1, 3);
    AddNeed(needs, Need::Kind::Material, 0, 1, 3);
    CHECK(needs.size() == 3);
    CHECK(needs[0].count == 9 && needs[1].count == 1 && needs[2].count == 1);
    CHECK(Missing(9, 4) == 5 && Missing(9, 9) == 0 && Missing(9, 20) == 0);

    CHECK(IsCampSpell(1307227) && IsCampSpell(1307396) && !IsCampSpell(1307228) && !IsCampSpell(0));
}

static void Rows()
{
    CHECK(PrepRow("Anna", 87, 12, 340, true) == "TBM:PREP|Anna|87|12|340|ok");
    CHECK(PrepRow("Anna", 10, 0, 340, false) == "TBM:PREP|Anna|10|0|340|check");
    CHECK(PrepReady(true, 50, 3) && !PrepReady(false, 100, 10) && !PrepReady(true, 49, 10) && !PrepReady(true, 100, 2));
    CHECK(SuppliesRow("Anna", 1, 2, 3, 4, 5) == "TBM:SUPPLIES|Anna|1|2|3|4|5");
    CHECK(BagRow({ 9001, 255, 35 }, 2589, 20, "-") == "TBM:INV_ITEM|255|35|2589|20|-|9001");
    CHECK(BankRow({ 9001, 63, 2 }, 2589, 20) == "TBM:BANK_ITEM|63|2|2589|20|9001");
    CHECK(BankEnd("Anna", 90, 98) == "TBM:BANK_END|Anna|90|98");
    CHECK(Row("Anna", "supply", 159, 5, "buy 159 15 125") == "TBM:REMOTE_ROW|Anna|supply|159|5|buy 159 15 125");
    CHECK(End("Anna", "supply", 1) == "TBM:REMOTE_END|Anna|supply|1");
    CHECK(SourceRow("Anna", 4470, "Bert", 3) == "TBM:REMOTE_SOURCE|Anna|plan|4470|Bert|3");
    CHECK(NeedCommand(Need::Kind::Material, 4, 9) == "material 4 9");
    CHECK(NeedCommand(Need::Kind::Tool, 1, 0) == "tool 1 1");       // the panel drops a row whose total is below have
    CHECK(NeedCommand(Need::Kind::Category, 0, 2) == "category 0 2");

    TeamOrder t{ 1307227, 2, 4470, 55, 10, 5, 190 };
    CHECK(TeamCommand(t) == "team 1307227 2 4470 55 10 5 190");
    CHECK(QuoteRow("Anna", "Bert", t) == "TBM:REMOTE_QUOTE|Anna|plan|4470|Bert|team 1307227 2 4470 55 10 5 190");
    TeamOrder back;
    CHECK(ParseTeam(Words(TeamCommand(t)), 1, back) && TeamCommand(back) == TeamCommand(t));
    CHECK(!ParseTeam(Words("team 1307227 2 4470 55 10 5"), 1, back));
    CHECK(!ParseTeam(Words("team 1307227 2 4470 0 10 5 190"), 1, back));

    CHECK(GuideCommand(30.0f, -40.0f, 1429, 0.4281f, 0.6512f, "Corina Steele") == "guide 50 30 40 1429 428 651 Corina Steele");
    CHECK(GuideCommand(-30.0f, 40.0f, 0, 0.5f, 0.5f, "") == "guide 50 -30 -40 0 0 0 -");
    CHECK(GuideCommand(0.0f, 0.0f, 1, -0.5f, 1.5f, "X") == "guide 0 0 0 1 0 1000 X");
    CHECK(Clip("abc\xC3\xA4", 4) == "abc" && Clip("abc\xC3\xA4", 5) == "abc\xC3\xA4" && Clip("abc", 2) == "ab");
    CHECK(Row(std::string(12, 'W'), "route", 4294967295u, 255,
        GuideCommand(-150.0f, -150.0f, 99999, 1.0f, 1.0f, std::string(200, 'n'))).size() <= 255);
    CHECK(QuoteRow(std::string(24, 'W'), std::string(24, 'W'),
        { 4294967295u, 3, 4294967295u, 18446744073709551615ull, 4294967295u, 255, 18446744073709551615ull }).size() <= 255);
}

int main()
{
    Numbers();
    Slots();
    Bags();
    Prices();
    Plans();
    Rows();
    std::printf("%s: %d checks, %d failed\n", failed ? "FAILED" : "OK", checks, failed);
    return failed != 0;
}
