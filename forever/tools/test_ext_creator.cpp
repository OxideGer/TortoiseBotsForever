// g++ -std=c++20 -I. -Iforever/src forever/tools/test_ext_creator.cpp && ./a.out   (MSVC: cl /std:c++20 /EHsc /I. /I forever\src)
#include "host/ext/TbExtCreatorPure.h"
#include "host/hire/TbHireProvisionPure.h"

#include <cstdio>

using namespace TortoiseBots::ext::pure;

static int failed = 0;
static int checks = 0;
#define CHECK(x) do { ++checks; if (!(x)) { ++failed; std::printf("FAIL line %d: %s\n", __LINE__, #x); } } while (0)

static bool Is(std::vector<Choice> const& look, std::vector<std::pair<unsigned, unsigned>> const& want)
{
    if (look.size() != want.size())
        return false;
    for (std::size_t i = 0; i < want.size(); ++i)
        if (look[i].optionId != want[i].first || look[i].choiceId != want[i].second)
            return false;
    return true;
}

int main()
{
    std::uint32_t n = 0;
    CHECK(ParseU32("4294967295", n) && n == 4294967295u);
    CHECK(!ParseU32("4294967296", n) && !ParseU32("", n) && !ParseU32("-1", n) && !ParseU32("1x", n));
    CHECK(IsRequestToken("17") && !IsRequestToken("1|2") && !IsRequestToken("") && !IsRequestToken("12345678901"));

    std::vector<Choice> picks;
    CHECK(ParseLook("-", picks) && picks.empty());
    CHECK(ParseLook("12:84,13:95", picks) && Is(picks, { { 12, 84 }, { 13, 95 } }));
    CHECK(!ParseLook("", picks) && !ParseLook("12", picks) && !ParseLook("12:84,", picks) && !ParseLook("12:0", picks));
    CHECK(!ParseLook("12:84,12:85", picks));

    std::vector<OptionChoices> const options = { { 1, { 10, 11 } }, { 2, { 20, 21 } }, { 3, { 30 } } };
    auto first = [](std::size_t) { return std::size_t(0); };
    std::vector<Choice> look;
    CHECK(ComposeLook(options, {}, {}, first, look) && Is(look, { { 1, 10 }, { 2, 20 }, { 3, 30 } }));
    CHECK(ComposeLook(options, {}, { { 2, 21 } }, first, look) && Is(look, { { 1, 10 }, { 2, 21 }, { 3, 30 } }));
    // An edit keeps what it wears, the unoffered option 9 included, and invents nothing for option 3.
    CHECK(ComposeLook(options, { { 9, 90 }, { 1, 11 }, { 2, 20 } }, { { 2, 21 } }, first, look) && Is(look, { { 1, 11 }, { 2, 21 }, { 9, 90 } }));
    CHECK(!ComposeLook(options, {}, { { 2, 30 } }, first, look) && !ComposeLook(options, {}, { { 9, 90 } }, first, look));

    std::vector<std::uint32_t> skills;
    CHECK(ParseProfessions("mining.tailoring", skills) && skills == std::vector<std::uint32_t>({ 186, 197 }));
    CHECK(!ParseProfessions("mining.mining", skills) && !ParseProfessions("mining.tailoring.alchemy", skills));
    CHECK(!ParseProfessions("cooking", skills) && !ParseProfessions("", skills) && !ParseProfessions("mining.", skills));

    HireOrder order;
    std::string rest;
    CHECK(ReadHireOrder("mage human male healer t3", order, rest) == HireWordError::None && rest == "mage human male healer t3" && order.key.empty());
    CHECK(ReadHireOrder("Mage human female Name=Holy surname=Frost professions=mining preview=1900000001 t2", order, rest) == HireWordError::None);
    CHECK(rest == "Mage human female t2" && order.name == "Holy" && order.surname == "Frost" && order.preview == 1900000001u &&
        order.professions.size() == 1 && !order.key.empty());
    CHECK(ReadHireOrder("mage look=1:2,3:4", order, rest) == HireWordError::None && order.picks.size() == 2);
    CHECK(ReadHireOrder("mage name=A name=B", order, rest) == HireWordError::Repeated);
    CHECK(ReadHireOrder("mage name=", order, rest) == HireWordError::Name);
    CHECK(ReadHireOrder("mage look=x", order, rest) == HireWordError::Look);
    CHECK(ReadHireOrder("mage preview=5 look=1:2", order, rest) == HireWordError::Look);
    CHECK(ReadHireOrder("mage preview=0", order, rest) == HireWordError::Preview);
    CHECK(ReadHireOrder("mage professions=fishing", order, rest) == HireWordError::Professions);

    auto const male = TortoiseBots::hire::ParseHireCommand("mage human male", 60, true);
    CHECK(male.ok && male.genderGiven && male.gender == 0);
    auto const female = TortoiseBots::hire::ParseHireCommand("mage human female", 60, true);
    CHECK(female.ok && female.genderGiven && female.gender == 1);
    CHECK(!TortoiseBots::hire::ParseHireCommand("mage human", 60, true).genderGiven);

    PreviewBook book(1000, 2);
    auto preview = [](std::uint32_t id, std::uint64_t owner) { Preview p; p.id = id; p.owner = owner; return p; };
    book.Add(preview(1, 7), 0);
    CHECK(book.Find(7, 1, 999) && !book.Find(8, 1, 999) && !book.Find(7, 2, 999));
    CHECK(!book.Find(7, 1, 1000) && book.Size() == 0);
    book.Add(preview(1, 7), 0);
    book.Add(preview(2, 8), 0);
    book.Add(preview(3, 7), 0);
    book.Add(preview(4, 7), 0);
    CHECK(!book.Find(7, 1, 1) && book.Find(7, 3, 1) && book.Find(7, 4, 1) && book.Find(8, 2, 1));
    book.Forget(7);
    CHECK(book.Size() == 1);

    RowIds ids(1900000000, 200000000, 1);
    std::uint32_t const a = ids.Next(1796000000);
    std::uint32_t const b = ids.Next(1796000000);
    CHECK(a == 1900000000u + (1796000000u - 1767225600u) && b == a + 1);
    CHECK(RowIds(1900000000, 200000000, 1).Next(1796000100) > b);
    // Blocks never overlap and stay inside a signed 32 bit id.
    RowIds blocks(100000000, 1790000000, 64);
    std::uint32_t const c = blocks.Next(1796000000);
    CHECK(blocks.Next(1796000000) - c == 64 && c >= 100000000u && c + 64 < 2147483647u);

    CHECK(FieldText("a|b\nc", 64) == "a b c");
    CHECK(FieldText("a\xC3\xA4", 2) == "a" && FieldText("a\xC3\xA4", 3) == "a\xC3\xA4");
    CHECK(CreatorRow("17", 8, 9, 12, 0, 84, "Skin", "Pale") == "TBM:CREATOR|17|8|9|12|84|Skin|Pale");
    CHECK(CreatorRow("17", 8, 9, 12, 2, 84, "", "") == "TBM:CREATOR|17|8|9|12|84|#9|#3");
    CHECK(CreatorRow("4294967295", 99, 4294967295u, 999, 2, 4294967295u, std::string(300, 'x'), std::string(300, 'y')).size() <= 255);

    std::printf("%s: %d checks\n", failed ? "FAILED" : "OK", checks);
    return failed != 0;
}
