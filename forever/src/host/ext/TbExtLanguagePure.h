// The language words of `.bot language` without the core. Locale numbers are the core's LocaleConstant. Tested by
// forever/tools/test_ext_language.cpp.
#pragma once

#include <array>
#include <cstdint>
#include <string_view>
#include <utility>

namespace TortoiseBots::ext::language
{
inline constexpr int kAuto = -1;
inline constexpr int kUnknown = -2;

struct Language
{
    int locale;
    std::string_view word;   // what the answers print
    std::string_view tag;    // what the database stores
};

inline constexpr std::array<Language, 11> kLanguages = { {
    { 0, "en", "enUS" }, { 1, "ko", "koKR" }, { 2, "fr", "frFR" }, { 3, "de", "deDE" }, { 4, "cn", "zhCN" }, { 5, "tw", "zhTW" },
    { 6, "es", "esES" }, { 7, "mx", "esMX" }, { 8, "ru", "ruRU" }, { 10, "br", "ptBR" }, { 11, "it", "itIT" },
} };

inline constexpr std::string_view kWordList = "auto|en|de|fr|es|mx|it|br|ru|ko|cn|tw";

inline bool SameWord(std::string_view left, std::string_view right)
{
    if (left.size() != right.size())
        return false;
    auto const lower = [](char c) { return c >= 'A' && c <= 'Z' ? char(c + 32) : c; };
    for (std::size_t i = 0; i < left.size(); ++i)
        if (lower(left[i]) != lower(right[i]))
            return false;
    return true;
}

// A locale number, kAuto or kUnknown. Takes the words and client codes the panel's `/tbfp lang` takes.
inline int FromWord(std::string_view word)
{
    if (SameWord(word, "auto"))
        return kAuto;
    for (Language const& entry : kLanguages)
        if (SameWord(word, entry.word) || SameWord(word, entry.tag))
            return entry.locale;
    constexpr std::array<std::pair<std::string_view, int>, 18> kAliases = { {
        { "enGB", 0 }, { "us", 0 }, { "uk", 0 }, { "gb", 0 }, { "english", 0 }, { "german", 3 }, { "deutsch", 3 }, { "spanish", 6 },
        { "french", 2 }, { "italian", 11 }, { "kr", 1 }, { "korean", 1 }, { "pt", 10 }, { "russian", 8 }, { "zh", 4 },
        { "chinese", 4 }, { "ptPT", 10 }, { "englisch", 0 },
    } };
    for (auto const& [alias, locale] : kAliases)
        if (SameWord(word, alias))
            return locale;
    return kUnknown;
}

inline Language const* Find(int locale)
{
    for (Language const& entry : kLanguages)
        if (entry.locale == locale)
            return &entry;
    return nullptr;
}

// A stored row; kUnknown for a tag this build does not know, so a hand-edited row is skipped.
inline int FromTag(std::string_view tag)
{
    for (Language const& entry : kLanguages)
        if (entry.tag == tag)
            return entry.locale;
    return kUnknown;
}
}
