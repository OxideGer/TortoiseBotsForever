// g++ -std=c++20 -Iforever/src forever/tools/test_ext_language.cpp && ./a.out   (MSVC: cl /std:c++20 /EHsc /I forever\src)
#include "host/ext/TbExtLanguagePure.h"
#include "host/ext/TbExtPhrasesPure.h"

#include <cstdio>
#include <set>

using namespace TortoiseBots::ext;

static int failed = 0, checks = 0;
#define CHECK(x) do { ++checks; if (!(x)) { ++failed; std::printf("FAIL line %d: %s\n", __LINE__, #x); } } while (0)

static std::set<char> Slots(std::string_view text)
{
    std::set<char> out;
    for (std::size_t i = 0; i < text.size(); ++i)
        if (phrases::IsSlot(text, i))
            out.insert(text[i + 1]);
    return out;
}

int main()
{
    CHECK(language::FromWord("auto") == language::kAuto && language::FromWord("AUTO") == language::kAuto);
    CHECK(language::FromWord("de") == 3 && language::FromWord("deDE") == 3 && language::FromWord("Deutsch") == 3);
    CHECK(language::FromWord("en") == 0 && language::FromWord("enGB") == 0 && language::FromWord("enus") == 0);
    CHECK(language::FromWord("xx") == language::kUnknown && language::FromWord("") == language::kUnknown);
    // Every code of the panel's language list.
    for (char const* code : { "enUS", "enGB", "deDE", "esES", "esMX", "frFR", "itIT", "koKR", "ptBR", "ruRU", "zhCN", "zhTW" })
        CHECK(language::FromWord(code) >= 0);
    // Every word of the usage line, and the stored form of each language reads back.
    std::string_view words = language::kWordList;
    while (!words.empty())
    {
        std::size_t const end = words.find('|');
        CHECK(language::FromWord(words.substr(0, end)) != language::kUnknown);
        words = end == std::string_view::npos ? std::string_view() : words.substr(end + 1);
    }
    for (language::Language const& entry : language::kLanguages)
        CHECK(entry.tag.size() == 4 && language::FromTag(entry.tag) == entry.locale && language::Find(entry.locale) == &entry && entry.locale != 9);
    CHECK(language::FromTag("enGB") == language::kUnknown && !language::Find(language::kAuto));

    std::set<std::string_view> seen;
    for (phrases::Row const& row : phrases::kRows)
    {
        CHECK(!row.en.empty() && !row.de.empty() && seen.insert(row.en).second);
        CHECK(Slots(row.en) == Slots(row.de));
        CHECK(row.en.size() <= 200 && row.de.size() <= 200);
        CHECK(row.de.find('|') == std::string_view::npos || row.en.find('|') != std::string_view::npos);
        for (char c : row.en)
            CHECK(static_cast<unsigned char>(c) < 0x80);
        // No slot beside another: a filled line could not be read back.
        CHECK(row.en.find("}{") == std::string_view::npos);
    }

    CHECK(phrases::Line(3, "that is not your bot") == "Das ist nicht dein Bot.");
    CHECK(phrases::Line(0, "that is not your bot") == "that is not your bot");
    CHECK(phrases::Line(2, "that is not your bot") == "that is not your bot");
    CHECK(phrases::Line(3, "TortoiseBots: summon: refused not-yours: you may not summon that bot") ==
        "TortoiseBots: summon: refused not-yours: Du darfst diesen Bot nicht herbeirufen.");
    CHECK(phrases::Line(3, "TortoiseBots: invite Shadow: ok joined your party") == "TortoiseBots: invite Shadow: ok Ist deiner Gruppe beigetreten.");
    CHECK(phrases::Line(3, "you summoned that bot moments ago; try again in 40 s").substr(0, 12) == "Du hast dies");
    CHECK(phrases::Line(3, "you summoned that bot moments ago; try again in 40 s").ends_with(" 40 s"));
    CHECK(phrases::Line(3, "Shadow accepted: Wanted: \"Hogger\"") == "Shadow hat angenommen: Wanted: \"Hogger\"");
    CHECK(phrases::Line(3, "TortoiseBots: who: 4 bot(s)") == "TortoiseBots: who: 4 Bot(s)");
    for (char const* same : { "", "-", "TortoiseBots: x: refused", "TortoiseBots: x: refused code", "TortoiseBots: role Shadow: ok tank", "something new",
             "TBM:VERSION|forever-port", "Already: " })
        CHECK(phrases::Line(3, same) == same);

    std::vector<std::string_view> args;
    CHECK(phrases::Match("a {1} b {2}.", "a x b y b z.", args) && args[0] == "x" && args[1] == "y b z");
    CHECK(!phrases::Match("a {1} b", "a  b", args) && !phrases::Match("a {1}", "a ", args) && !phrases::Match("abc", "ab", args));

    std::printf("%s: %d checks\n", failed ? "FAILED" : "OK", checks);
    return failed != 0;
}
