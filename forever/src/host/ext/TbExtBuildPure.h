// A talent build as the Wowhead Forever calculator writes it in its links, without the core: one run of digits per talent tab, joined
// with '-', a digit for the points in each talent of the tab counted row by row from the left. A tree version stands in front
// ("vkndmh", older links "v2"), the levelling order behind ("_t0..."); neither is part of the build.
// Tested standalone by forever/tools/test_ext_legacy.cpp.
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace TortoiseBots::ext::build
{
using Points = std::vector<std::vector<std::uint8_t>>;       // by tab, then by talent

inline constexpr std::array<std::pair<std::uint8_t, std::string_view>, 9> kClassWords = { { { 1, "warrior" }, { 2, "paladin" }, { 3, "hunter" },
    { 4, "rogue" }, { 5, "priest" }, { 7, "shaman" }, { 8, "mage" }, { 9, "warlock" }, { 11, "druid" } } };
inline constexpr std::string_view kCalculator = "wowhead.com/forever/talent-calc/";

enum class Read : std::uint8_t { Ok, NoLink, OtherClass, Broken };

// The digits alone, as a build is stored. Broken when there is anything else in them, or no point at all.
inline Read ReadDigits(std::string_view code, Points& out)
{
    Points tabs(1);
    bool any = false;
    for (char c : code)
    {
        if (c == '-')
            tabs.emplace_back();
        else if (c >= '0' && c <= '9')
        {
            tabs.back().push_back(std::uint8_t(c - '0'));
            any = any || c != '0';
        }
        else
            return Read::Broken;
    }
    if (!any || tabs.size() > 3)
        return Read::Broken;
    out = std::move(tabs);
    return Read::Ok;
}

// The build of a calculator link for this class.
inline Read ReadLink(std::string_view text, std::uint8_t classId, Points& out)
{
    std::size_t const at = text.find(kCalculator);
    if (at == std::string_view::npos)
        return Read::NoLink;
    std::string_view rest = text.substr(at + kCalculator.size());
    rest = rest.substr(0, rest.find_first_of(" ?#|"));
    std::string_view const word = rest.substr(0, rest.find('/'));
    bool mine = false;
    for (auto const& [id, name] : kClassWords)
        mine = mine || (id == classId && name == word);
    if (!mine)
        return Read::OtherClass;
    if (rest.size() <= word.size() + 1)
        return Read::Broken;
    std::string_view code = rest.substr(word.size() + 1);
    code = code.substr(0, code.find('/'));
    code = code.substr(0, code.find('_'));
    if (!code.empty() && code.front() == 'v')
    {
        std::size_t skip = 1;
        while (skip < code.size() && code[skip] >= 'a' && code[skip] <= 'z')
            ++skip;
        code.remove_prefix(skip == 1 ? std::min<std::size_t>(2, code.size()) : skip);
    }
    return ReadDigits(code, out);
}

inline std::string WriteDigits(Points const& tabs)
{
    std::string out;
    for (std::size_t tab = 0; tab < tabs.size(); ++tab)
    {
        if (tab)
            out += '-';
        std::size_t const start = out.size();
        for (std::uint8_t points : tabs[tab])
            out += char('0' + (points > 9 ? 9 : points));
        while (out.size() > start && out.back() == '0')
            out.pop_back();
    }
    while (!out.empty() && out.back() == '-')
        out.pop_back();
    return out;
}

inline std::string WriteLink(std::uint8_t classId, Points const& tabs)
{
    for (auto const& [id, name] : kClassWords)
        if (id == classId)
            return "https://www." + std::string(kCalculator) + std::string(name) + "/vkndmh" + WriteDigits(tabs) + "_t0";
    return {};
}

// One talent of a class: its place in a tab and how often it can be taken.
struct Talent
{
    std::uint32_t node = 0;
    int tab = 0;
    int row = 0, column = 0;
    std::uint8_t most = 0;
};

// The talents in the order the link counts them.
inline std::vector<std::vector<Talent>> Sorted(std::vector<Talent> const& talents)
{
    std::vector<std::vector<Talent>> out(3);
    for (Talent const& one : talents)
        if (one.tab >= 0 && one.tab < 3)
        {
            auto& tab = out[std::size_t(one.tab)];
            auto place = tab.begin();
            while (place != tab.end() && (place->row < one.row || (place->row == one.row && place->column < one.column)))
                ++place;
            tab.insert(place, one);
        }
    return out;
}

inline int TabTotal(Points const& tabs, std::size_t tab)
{
    int total = 0;
    if (tab < tabs.size())
        for (std::uint8_t points : tabs[tab])
            total += points;
    return total;
}

// The tab with the most points; the first one on a tie.
inline int MainTab(Points const& tabs)
{
    int best = 0;
    for (std::size_t tab = 1; tab < tabs.size(); ++tab)
        if (TabTotal(tabs, tab) > TabTotal(tabs, std::size_t(best)))
            best = int(tab);
    return best;
}

// The points of the build one after the other (trait nodes), the main tab first and every tab from the top row down. Empty when the
// build does not fit the class: too many talents or ranks, or more than the 51 points of level 60.
inline std::vector<std::uint32_t> Steps(Points const& tabs, std::vector<std::vector<Talent>> const& talents)
{
    std::vector<std::uint32_t> out;
    if (tabs.size() > talents.size())
        return out;
    int const main = MainTab(tabs);
    std::vector<int> order = { main };
    for (int tab = 0; tab < int(tabs.size()); ++tab)
        if (tab != main)
            order.push_back(tab);
    for (int tab : order)
    {
        auto const& points = tabs[std::size_t(tab)];
        auto const& slots = talents[std::size_t(tab)];
        if (points.size() > slots.size())
            return {};
        for (std::size_t i = 0; i < points.size(); ++i)
        {
            if (points[i] > slots[i].most)
                return {};
            out.insert(out.end(), points[i], slots[i].node);
        }
    }
    return out.size() > 51 ? std::vector<std::uint32_t>{} : out;
}
}
