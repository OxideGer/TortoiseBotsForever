// Text rules of the TBM wire without the core: a line holds 255 bytes, fields are split on '|', and a cut never leaves half a
// UTF-8 character behind (the client drops a malformed message). Tested by forever/tools/test_ext_quest_log.cpp.
#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace TortoiseBots::ext::pure
{
inline constexpr std::size_t kWireBytes = 255;

// The longest prefix of at most `max` bytes that ends on a character boundary.
inline std::string_view Utf8Prefix(std::string_view text, std::size_t max)
{
    if (text.size() <= max)
        return text;
    while (max && (static_cast<unsigned char>(text[max]) & 0xC0) == 0x80)
        --max;
    return text.substr(0, max);
}

inline std::string ClipUtf8(std::string_view text, std::size_t max)
{
    if (text.size() <= max)
        return std::string(text);
    if (max < 4)
        return std::string(Utf8Prefix(text, max));
    return std::string(Utf8Prefix(text, max - 3)) + "...";
}

// A value inside a field: no separator, no control byte, and no ';' where `list` values are joined with it.
inline std::string WireText(std::string_view text, bool list = false)
{
    std::string out(text);
    for (char& c : out)
    {
        if (c == '|' || (static_cast<unsigned char>(c) < 0x20) || c == 0x7F)
            c = ' ';
        else if (list && c == ';')
            c = ',';
    }
    return out;
}

inline std::vector<std::string_view> Words(std::string_view text)
{
    std::vector<std::string_view> out;
    std::size_t at = 0;
    while (at < text.size())
    {
        while (at < text.size() && text[at] == ' ')
            ++at;
        std::size_t const begin = at;
        while (at < text.size() && text[at] != ' ')
            ++at;
        if (at > begin)
            out.push_back(text.substr(begin, at - begin));
    }
    return out;
}

// Decimal digits only, 1..max; 0 for everything else.
inline unsigned long long PositiveNumber(std::string_view text, unsigned long long max)
{
    if (text.empty() || text.size() > 19)
        return 0;
    unsigned long long value = 0;
    for (char c : text)
    {
        if (c < '0' || c > '9')
            return 0;
        value = value * 10 + static_cast<unsigned>(c - '0');
    }
    return value <= max ? value : 0;
}
}
