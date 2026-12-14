// The wire format of the older panels, without the core: add-on prefix `PBC`, frames `1|<seq hex>|<part>|<parts>|<TYPE>|<fields>`,
// fields joined by '|' with '\' and '|' escaped as "\\" and "\p". Those panels keep working unchanged beside the TBM ones; the live
// half is TbExtLegacy.cpp. Tested standalone by forever/tools/test_ext_legacy.cpp.
#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace TortoiseBots::ext::legacy
{
using Fields = std::vector<std::string>;

inline constexpr std::string_view kPrefix = "PBC";
inline constexpr std::string_view kSystemMark = "PBC~";   // starts an answer sent as a system line, which the panels hide
inline constexpr std::size_t kPartBytes = 200;            // payload of one part; the client takes 255 with the envelope
inline constexpr std::uint32_t kMaxParts = 24;            // of one request
inline constexpr std::size_t kMaxOpen = 8;                // unfinished requests of one player
inline constexpr std::uint32_t kOpenMs = 10000;           // an unfinished request is dropped after that

inline std::string Escape(std::string_view text)
{
    std::string out;
    out.reserve(text.size());
    for (char c : text)
    {
        if (c == '\\')
            out += "\\\\";
        else if (c == '|')
            out += "\\p";
        else if (c != '\r' && c != '\n')
            out += c;
        else
            out += ' ';
    }
    return out;
}

// Splits on the '|' that are not escaped and unescapes each field. An empty body is one empty field, as the panels read it.
inline Fields Split(std::string_view body)
{
    Fields out(1);
    for (std::size_t i = 0; i < body.size(); ++i)
    {
        if (body[i] == '\\' && i + 1 < body.size())
        {
            ++i;
            out.back() += body[i] == 'p' ? '|' : body[i];
        }
        else if (body[i] == '|')
            out.emplace_back();
        else
            out.back() += body[i];
    }
    return out;
}

inline std::string Join(Fields const& fields)
{
    std::string body;
    for (std::size_t i = 0; i < fields.size(); ++i)
    {
        if (i)
            body += '|';
        body += Escape(fields[i]);
    }
    return body;
}

// The frames of one answer. A part never ends inside a UTF-8 character: the client drops a message that does.
inline std::vector<std::string> Frames(std::uint32_t seq, std::string_view type, std::string_view body)
{
    std::vector<std::string_view> parts;
    while (body.size() > kPartBytes)
    {
        std::size_t cut = kPartBytes;
        while (cut > kPartBytes - 4 && (static_cast<unsigned char>(body[cut]) & 0xC0) == 0x80)
            --cut;
        parts.push_back(body.substr(0, cut));
        body.remove_prefix(cut);
    }
    parts.push_back(body);
    std::vector<std::string> out;
    for (std::size_t i = 0; i < parts.size(); ++i)
    {
        char head[48];
        std::snprintf(head, sizeof(head), "1|%08x|%zu|%zu|", seq, i + 1, parts.size());
        out.push_back(std::string(head).append(type).append("|").append(parts[i]));
    }
    return out;
}

struct Frame
{
    std::uint32_t seq = 0;
    std::uint32_t part = 0;
    std::uint32_t parts = 0;
    std::string type;
    std::string payload;
};

inline bool Number(std::string_view text, unsigned base, std::uint32_t& out)
{
    if (text.empty() || text.size() > 8)
        return false;
    std::uint64_t value = 0;
    for (char c : text)
    {
        unsigned const digit = c >= '0' && c <= '9' ? unsigned(c - '0') : c >= 'a' && c <= 'f' ? unsigned(c - 'a' + 10)
            : c >= 'A' && c <= 'F' ? unsigned(c - 'A' + 10) : 99u;
        if (digit >= base)
            return false;
        value = value * base + digit;
    }
    out = std::uint32_t(value);
    return true;
}

// One received part; false for anything that is not a well-formed request.
inline bool ParseFrame(std::string_view text, Frame& out)
{
    std::string_view head[5];
    for (std::string_view& field : head)
    {
        std::size_t const bar = text.find('|');
        if (bar == std::string_view::npos)
            return false;
        field = text.substr(0, bar);
        text.remove_prefix(bar + 1);
    }
    if (head[0] != "1" || !Number(head[1], 16, out.seq) || !Number(head[2], 10, out.part) || !Number(head[3], 10, out.parts))
        return false;
    if (!out.seq || !out.part || out.part > out.parts || out.parts > kMaxParts || head[4].empty() || head[4].size() > 32)
        return false;
    for (char c : head[4])
        if ((c < 'A' || c > 'Z') && c != '_')
            return false;
    out.type = head[4];
    out.payload = text;
    return true;
}

// The unfinished requests of one player.
class Assembler
{
public:
    // True when the request is complete; `type` and `body` are set then.
    bool Add(Frame const& frame, std::uint32_t now, std::string& type, std::string& body)
    {
        std::erase_if(_open, [now](auto const& item) { return std::int32_t(now - item.second.until) >= 0; });
        if (frame.parts == 1)
        {
            type = frame.type;
            body = frame.payload;
            return true;
        }
        auto it = _open.find(frame.seq);
        if (it == _open.end())
        {
            if (_open.size() >= kMaxOpen)
                return false;
            it = _open.emplace(frame.seq, Open{ frame.type, std::vector<std::string>(frame.parts), std::vector<bool>(frame.parts), 0,
                now + kOpenMs }).first;
        }
        Open& open = it->second;
        if (open.type != frame.type || open.parts.size() != frame.parts || open.have[frame.part - 1])
            return false;
        open.parts[frame.part - 1] = frame.payload;
        open.have[frame.part - 1] = true;
        if (++open.got < open.parts.size())
            return false;
        type = open.type;
        body.clear();
        for (std::string const& part : open.parts)
            body += part;
        _open.erase(it);
        return true;
    }

private:
    struct Open
    {
        std::string type;
        std::vector<std::string> parts;
        std::vector<bool> have;
        std::size_t got = 0;
        std::uint32_t until = 0;
    };
    std::map<std::uint32_t, Open> _open;
};

// `.playerbot <word> ...`, the older command name. `self` and `lazy` are the player's own; the rest is for GameMasters: a line of this
// module's table, or a report of TbExtLegacyGm.cpp (empty `line`).
struct GmWord
{
    std::string_view word;
    std::string_view line;
};

inline constexpr GmWord kGmWords[] = {
    { "status", "tb status" },
    { "population", "tb pool status" },
    { "loginall", "tb pool start" },
    { "logoutall", "tb pool stop" },
    { "reload", "reload config" },
    { "wipefleet", "tb pool purge" },         // the preview; it names the line that deletes
    { "activity", "" },
    { "health", "" },
    { "fleethealth", "" },
    { "count", "" },
    { "levels", "" },
    { "maps", "" },
    { "stuck", "" },
    { "list", "" },
    { "summonall", "" },
    { "levelall", "" },
};

inline GmWord const* FindGmWord(std::string_view word)
{
    for (GmWord const& row : kGmWords)
        if (row.word == word)
            return &row;
    return nullptr;
}

// The older panels know 31 features. A wanted mask says nothing about the others: those keep their state.
inline constexpr std::uint32_t kKnownFeatures = 0x7FFFFFFFu;

// The features to switch between the two masks, as bits.
inline std::uint32_t ChangedFeatures(std::uint32_t wanted, std::uint32_t current)
{
    return (wanted ^ current) & kKnownFeatures;
}
}
