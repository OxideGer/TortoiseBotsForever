#pragma once
#include "host/TbTextPure.h"
#include "host/text/TbBotTextsPure.h"
#include <algorithm>
#include <unordered_map>

namespace TortoiseBots::bottexts
{
// These are player-visible messages only. The engine, logs, command parser and
// duplicate suppression continue to use the original English string.
class ReplyCatalog
{
    struct Pattern
    {
        std::string prefix, suffix, token;
        Entry const* entry;
    };
    std::unordered_map<std::string, Entry const*> fixed;
    std::vector<Pattern> patterns;

    static std::string const& Cell(Entry const& entry, uint8_t locale)
    {
        if (locale < entry.loc.size() && locale != 9 && !entry.loc[locale].empty())
            return entry.loc[locale];
        int const fallback = tbtext::FallbackLocale(locale);
        return fallback >= 0 && !entry.loc[fallback].empty() ? entry.loc[fallback] : entry.text;
    }

public:
    // Rebuild after loading the table. The table owns the rows until the next reload.
    void Build(Table const& table)
    {
        fixed.clear();
        patterns.clear();
        for (auto const& [key, variants] : table)
            for (auto const& row : variants)
            {
                auto const start = row.text.find('%');
                if (start == std::string::npos)
                {
                    fixed.emplace(row.text, &row);
                    continue;
                }
                // Only reconstruct an unambiguous single slot in known messages.
                // Fragments ("on %item"), arbitrary text and multiple slots pass through.
                if (row.text.find('%', start + 1) != std::string::npos || row.text.compare(0, 3, "on ") == 0)
                    continue;
                auto const end = row.text.find_first_not_of("abcdefghijklmnopqrstuvwxyz_", start + 1);
                auto token = row.text.substr(start, end - start);
                if (token != "%item" && token != "%quest" && token != "%target" && token != "%amount")
                    continue;
                auto suffix = end == std::string::npos ? std::string() : row.text.substr(end);
                if (start + suffix.size() >= 5)
                    patterns.push_back({row.text.substr(0, start), suffix, token, &row});
            }
        std::stable_sort(patterns.begin(), patterns.end(), [](Pattern const& a, Pattern const& b) {
            return a.entry->text.size() > b.entry->text.size();
        });
    }

    std::string Translate(std::string const& msg, uint8_t locale) const
    {
        if (!locale || locale >= 12 || locale == 9)
            return msg;
        auto it = fixed.find(msg);
        if (it != fixed.end())
            return Cell(*it->second, locale);
        for (auto const& p : patterns)
        {
            auto const literal = p.prefix.size() + p.suffix.size();
            if (msg.size() <= literal || msg.compare(0, p.prefix.size(), p.prefix) ||
                msg.compare(msg.size() - p.suffix.size(), p.suffix.size(), p.suffix))
                continue;
            auto const& cell = Cell(*p.entry, locale);
            auto const slot = cell.find(p.token);
            if (slot == std::string::npos || cell.find('%') != slot || cell.find('%', slot + 1) != std::string::npos)
                return msg;
            return cell.substr(0, slot) + msg.substr(p.prefix.size(), msg.size() - literal) + cell.substr(slot + p.token.size());
        }
        return msg;
    }
};
}
