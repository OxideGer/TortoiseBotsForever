// The raid quote without the core: the seven terms the panel shows and sends back, the single use of a quote, and the budget a
// confirmed (or announced) price sets for the whole job. Tested standalone by forever/tools/test_ext_raid_quote.cpp.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>

namespace TortoiseBots::ext::pure
{
// n:tanks:heal:dps:gear:level:cost
inline std::string RaidTerms(std::uint32_t count, std::uint32_t tanks, std::uint32_t healers, std::uint32_t dps,
    std::uint32_t gear, std::uint32_t level, std::uint64_t cost)
{
    return std::to_string(count) + ":" + std::to_string(tanks) + ":" + std::to_string(healers) + ":" + std::to_string(dps) + ":" +
        std::to_string(gear) + ":" + std::to_string(level) + ":" + std::to_string(cost);
}

// Takes `confirm=<terms>` out of the words of `.bot hire raid`; the rest comes back in lower case with single blanks, the same
// for a quote and its confirmation. False when the confirmation is empty or given twice.
inline bool SplitRaidConfirm(std::string_view args, std::string& words, std::string& terms)
{
    words.clear();
    terms.clear();
    bool seen = false;
    for (std::size_t i = 0; i < args.size();)
    {
        while (i < args.size() && (args[i] == ' ' || args[i] == '\t'))
            ++i;
        std::size_t const begin = i;
        while (i < args.size() && args[i] != ' ' && args[i] != '\t')
            ++i;
        if (i == begin)
            break;
        std::string word(args.substr(begin, i - begin));
        for (char& c : word)
            if (c >= 'A' && c <= 'Z')
                c = char(c - 'A' + 'a');
        if (word.rfind("confirm=", 0) == 0)
        {
            if (seen || word.size() == 8)
                return false;
            seen = true;
            terms = word.substr(8);
            continue;
        }
        words += words.empty() ? word : " " + word;
    }
    return true;
}

// One open quote per player. A confirmation takes it, whatever comes of it, so the same confirmation sent twice finds nothing
// the second time even when the price has not changed (a flat raid fee, a free hire).
class QuoteBook
{
public:
    explicit QuoteBook(std::uint64_t lifeMs) : m_lifeMs(lifeMs) { }

    void Issue(std::uint64_t player, std::string words, std::string terms, std::uint64_t nowMs)
    {
        Sweep(nowMs);
        m_open[player] = { std::move(words), std::move(terms), nowMs + m_lifeMs };
    }

    bool Take(std::uint64_t player, std::string_view words, std::string_view terms, std::uint64_t nowMs)
    {
        Sweep(nowMs);
        auto const it = m_open.find(player);
        if (it == m_open.end())
            return false;
        bool const same = it->second.words == words && it->second.terms == terms;
        m_open.erase(it);
        return same;
    }

    void Drop(std::uint64_t player) { m_open.erase(player); }
    std::size_t Size() const { return m_open.size(); }

private:
    struct Quote
    {
        std::string words;
        std::string terms;
        std::uint64_t expiresMs = 0;
    };

    void Sweep(std::uint64_t nowMs) { std::erase_if(m_open, [&](auto const& entry) { return entry.second.expiresMs <= nowMs; }); }

    std::uint64_t m_lifeMs;
    std::unordered_map<std::uint64_t, Quote> m_open;
};

// The quoted sum is the most the job may ever take: a fee that rose while it ran (another hire in between, a config reload)
// stops it before the next companion.
inline bool WithinBudget(std::uint64_t spent, std::uint64_t next, std::uint64_t budget)
{
    return spent <= budget && next <= budget - spent;
}

// The raid page needs the command, the add-on path and raid groups, and a companion limit a raid can come out of.
inline bool RaidHireAvailable(bool hiring, bool anywhere, bool raids, std::uint32_t maxCompanions)
{
    return hiring && anywhere && raids && maxCompanions >= 5;
}
}
