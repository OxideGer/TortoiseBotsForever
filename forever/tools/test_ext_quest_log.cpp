// g++ -std=c++20 -Iforever/src forever/tools/test_ext_quest_log.cpp && ./a.out   (MSVC: cl /std:c++20 /EHsc /I forever\src)
#include "host/ext/TbExtQuestLogPure.h"

#include <algorithm>
#include <cstdio>

using namespace TortoiseBots::ext;
using namespace TortoiseBots::ext::questlog;

static int failed = 0, checks = 0;
#define CHECK(x) do { ++checks; if (!(x)) { ++failed; std::printf("FAIL line %d: %s\n", __LINE__, #x); } } while (0)

static bool ValidUtf8(std::string_view text)
{
    for (std::size_t i = 0; i < text.size();)
    {
        unsigned char const c = static_cast<unsigned char>(text[i]);
        std::size_t const length = c < 0x80 ? 1 : c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : c >= 0xC0 ? 2 : 0;
        if (!length || i + length > text.size())
            return false;
        for (std::size_t k = 1; k < length; ++k)
            if ((static_cast<unsigned char>(text[i + k]) & 0xC0) != 0x80)
                return false;
        i += length;
    }
    return true;
}

// The fields as the panel's Net.lua splits them.
static std::vector<std::string> Fields(std::string const& line)
{
    std::vector<std::string> out(1);
    for (char c : line)
        if (c == '|')
            out.emplace_back();
        else
            out.back().push_back(c);
    return out;
}

int main()
{
    // Requests, as the panel writes them.
    Request r = Parse("Shadow 12 list");
    CHECK(r.action == Action::List && r.bot == "Shadow" && r.token == "12");
    r = Parse("Shadow 999999999 accept 783");
    CHECK(r.action == Action::Accept && r.quest == 783 && !r.reward);
    r = Parse("Shadow 3 turnin 783 2224");
    CHECK(r.action == Action::TurnIn && r.quest == 783 && r.reward == 2224);
    CHECK(Parse("Shadow 3 turnin 783").action == Action::TurnIn);
    CHECK(Parse("Shadow 3 share 5").action == Action::Share);
    CHECK(Parse("  Shadow   3   drop  5 ").action == Action::Drop);
    for (char const* bad : { "", "Shadow", "Shadow 1", "Shadow x list", "Shadow 0 list", "Shadow 1 list 5", "Shadow 1 accept", "Shadow 1 accept 0",
             "Shadow 1 accept -5", "Shadow 1 accept 5 6", "Shadow 1 turnin 5 x", "Shadow 1 turnin 5 6 7", "Shadow 1 complete 5",
             "Shadow 1 accept 4294967296", "Shadow 1 accept 99999999999999999999999" })
        CHECK(Parse(bad).action == Action::None);

    // Reward choice.
    Reward out;
    CHECK(PickReward({}, 0, out) == Pick::Nothing);
    CHECK(PickReward({}, 5, out) == Pick::NotOffered);
    CHECK(PickReward({ { 5, false } }, 0, out) == Pick::Chosen && out.id == 5);
    CHECK(PickReward({ { 5, false }, { 6, false } }, 0, out) == Pick::Missing);
    CHECK(PickReward({ { 5, false }, { 6, false } }, 7, out) == Pick::NotOffered);
    CHECK(PickReward({ { 5, true }, { 5, false } }, 5, out) == Pick::Chosen && !out.currency);
    CHECK(PickReward({ { 5, false }, { 5, true } }, 5, out) == Pick::Chosen && !out.currency);
    CHECK(PickReward({ { 5, false }, { 9, true } }, 9, out) == Pick::Chosen && out.currency);

    // Rows.
    CHECK(Row("7", 783, "incomplete", { { "Wolf slain", 3, 8 }, { "Pelt", 9, 5 } }, { { 11, false }, { 12, false } }, "A Threat Within") ==
        "TBM:QUEST_ROW|7|783|incomplete|Wolf slain 3/8;Pelt 5/5|11,12|A Threat Within");
    CHECK(Row("7", 783, "complete", {}, {}, "X") == "TBM:QUEST_ROW|7|783|complete|||X");
    CHECK(Row("7", 783, "complete", {}, {}, "") == "TBM:QUEST_ROW|7|783|complete|||#783");
    CHECK(Fields(Row("7", 1, "incomplete", { { "a|b;c", 0, 1 } }, {}, "p|q\nr")).size() == 7);
    CHECK(Fields(Row("7", 1, "incomplete", { { "a|b;c", 0, 1 } }, {}, "p|q\nr"))[4] == "a b,c 0/1");

    // A long Cyrillic title with many objectives and six choices: one line, whole ids, whole characters.
    std::string longText;
    for (int i = 0; i < 120; ++i)
        longText += "\320\226";
    std::vector<Goal> goals(10, Goal{ longText, 15, 200 });
    std::vector<Reward> six = { { 4294967295u, false }, { 200001, false }, { 200002, false }, { 200003, false }, { 200004, false }, { 200005, false } };
    for (std::size_t count = 0; count <= goals.size(); ++count)
    {
        std::string const line = Row("999999999", 4294967295u, "incomplete", { goals.begin(), goals.begin() + std::ptrdiff_t(count) }, six, longText);
        std::vector<std::string> const fields = Fields(line);
        CHECK(line.size() <= 255 && ValidUtf8(line) && fields.size() == 7);
        CHECK(fields[5] == "4294967295,200001,200002,200003,200004,200005" && !fields[6].empty());
        CHECK(std::count(fields[4].begin(), fields[4].end(), '/') == std::ptrdiff_t(count));
    }
    // Even an absurd objective count stays one line with a title.
    std::string const full = Row("999999999", 4294967295u, "incomplete", std::vector<Goal>(60, Goal{ "x", 1, 2000000000 }), six, longText);
    CHECK(full.size() <= 255 && Fields(full).size() == 7 && Fields(full)[6].size() >= 20);
    CHECK(End("7", 0) == "TBM:QUEST_END|7|0");

    CHECK(pure::ClipUtf8("abcdef", 6) == "abcdef" && pure::ClipUtf8("abcdefg", 6) == "abc...");
    CHECK(pure::Utf8Prefix("\303\244\303\244", 3) == "\303\244" && pure::Utf8Prefix("\303\244", 1).empty());

    std::printf("%s: %d checks\n", failed ? "FAILED" : "OK", checks);
    return failed != 0;
}
