// The companion creator without the core: the words a creator hire adds to `.bot hire`, how the player's picks and a base look
// become one complete look, and the book of previews (private to the player who asked, limited and expiring). The live half is
// TbExtCreator.cpp. Tested standalone by forever/tools/test_ext_creator.cpp.
#pragma once

#include "ai/playerbot/policy/profession/ProfessionPickPolicy.h"
#include "host/TbBotAppearancePure.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace TortoiseBots::ext::pure
{
using Choice = tbhost::appearance::Choice;
using OptionChoices = tbhost::appearance::OptionChoices;

constexpr std::size_t kMaxPicks = 64;
constexpr std::size_t kMaxHireProfessions = 2;
constexpr std::uint32_t kProfessionMinLevel = 5;

inline bool ParseU32(std::string_view text, std::uint32_t& out)
{
    if (text.empty() || text.size() > 10)
        return false;
    std::uint64_t value = 0;
    for (char c : text)
    {
        if (c < '0' || c > '9')
            return false;
        value = value * 10 + std::uint64_t(c - '0');
    }
    if (value > 0xFFFFFFFFull)
        return false;
    out = std::uint32_t(value);
    return true;
}

inline std::vector<std::string> SplitWords(std::string_view text)
{
    std::vector<std::string> words;
    for (std::size_t i = 0; i < text.size();)
    {
        while (i < text.size() && (text[i] == ' ' || text[i] == '\t'))
            ++i;
        std::size_t const begin = i;
        while (i < text.size() && text[i] != ' ' && text[i] != '\t')
            ++i;
        if (i > begin)
            words.emplace_back(text.substr(begin, i - begin));
    }
    return words;
}

// A request token is echoed into the answer, so it may hold nothing that could forge a field.
inline bool IsRequestToken(std::string_view text)
{
    return !text.empty() && text.size() <= 10 && text.find_first_not_of("0123456789") == std::string_view::npos;
}

// `12:84,13:95`, `-` for no pick. Each option once.
inline bool ParseLook(std::string_view text, std::vector<Choice>& out)
{
    out.clear();
    if (text == "-")
        return true;
    while (true)
    {
        std::size_t const comma = text.find(',');
        std::string_view const part = text.substr(0, comma);
        std::size_t const colon = part.find(':');
        Choice pick;
        if (colon == std::string_view::npos || !ParseU32(part.substr(0, colon), pick.optionId) ||
            !ParseU32(part.substr(colon + 1), pick.choiceId) || !pick.optionId || !pick.choiceId || out.size() >= kMaxPicks)
            return false;
        for (Choice const& seen : out)
            if (seen.optionId == pick.optionId)
                return false;
        out.push_back(pick);
        if (comma == std::string_view::npos)
            return true;
        text.remove_prefix(comma + 1);
    }
}

inline bool Offers(std::vector<OptionChoices> const& options, Choice const& pick)
{
    for (OptionChoices const& option : options)
        if (option.optionId == pick.optionId &&
            std::find(option.choiceIds.begin(), option.choiceIds.end(), pick.choiceId) != option.choiceIds.end())
            return true;
    return false;
}

// A pick wins over the base look, the base look over the roll. A base entry of an option that is not offered (a druid form set
// at the barber) stays. With a base look an option neither has is left out instead of rolled: an edit changes only what was
// picked. False when a pick is not offered.
template <typename Roll>
bool ComposeLook(std::vector<OptionChoices> const& options, std::vector<Choice> const& base, std::vector<Choice> const& picks,
    Roll&& roll, std::vector<Choice>& out)
{
    out.clear();
    for (Choice const& pick : picks)
        if (!Offers(options, pick))
            return false;

    std::map<std::uint32_t, std::uint32_t> look;
    if (base.empty())
        for (Choice const& rolled : tbhost::appearance::PickOnePerGroup(options, roll))
            look[rolled.optionId] = rolled.choiceId;
    for (Choice const& kept : base)
        look[kept.optionId] = kept.choiceId;
    for (Choice const& pick : picks)
        look[pick.optionId] = pick.choiceId;
    out.reserve(look.size());
    for (auto const& [optionId, choiceId] : look)
        out.push_back({ optionId, choiceId });
    return true;
}

inline std::uint32_t ProfessionSkill(std::string_view word)
{
    struct Row { std::string_view word; std::uint32_t skill; };
    static constexpr Row rows[] = {
        { "mining", prof::SkillMining }, { "herbalism", prof::SkillHerbalism }, { "skinning", prof::SkillSkinning },
        { "alchemy", prof::SkillAlchemy }, { "tailoring", prof::SkillTailoring }, { "enchanting", prof::SkillEnchanting },
        { "blacksmithing", prof::SkillBlacksmithing }, { "engineering", prof::SkillEngineering },
        { "leatherworking", prof::SkillLeatherworking } };
    for (Row const& row : rows)
        if (row.word == word)
            return row.skill;
    return 0;
}

inline bool ParseProfessions(std::string_view text, std::vector<std::uint32_t>& out)
{
    out.clear();
    while (true)
    {
        std::size_t const dot = text.find('.');
        std::uint32_t const skill = ProfessionSkill(text.substr(0, dot));
        if (!skill || out.size() >= kMaxHireProfessions || std::find(out.begin(), out.end(), skill) != out.end())
            return false;
        out.push_back(skill);
        if (dot == std::string_view::npos)
            return true;
        text.remove_prefix(dot + 1);
    }
}

// What a creator hire adds to the words ParseHireCommand reads.
struct HireOrder
{
    std::string name;
    std::string surname;
    std::vector<std::uint32_t> professions;
    std::uint32_t preview = 0;
    std::vector<Choice> picks;
    std::string key;   // the whole request, for the duplicate guard; empty for a plain hire
};

enum class HireWordError : std::uint8_t { None, Repeated, Name, Professions, Look, Preview };

// Takes `name= surname= professions= preview= look=` out of the words and leaves the rest for ParseHireCommand, which ignores
// what it does not know and would otherwise read `name=holy` as a specialisation.
inline HireWordError ReadHireOrder(std::string_view tail, HireOrder& order, std::string& rest)
{
    order = HireOrder();
    rest.clear();
    bool seen[5] = {};
    static constexpr std::string_view keys[5] = { "name=", "surname=", "professions=", "preview=", "look=" };
    bool creator = false;
    for (std::string const& word : SplitWords(tail))
    {
        std::size_t index = 0;
        std::string lowered = word.substr(0, word.find('=') == std::string::npos ? 0 : word.find('=') + 1);
        for (char& c : lowered)
            if (c >= 'A' && c <= 'Z')
                c = char(c - 'A' + 'a');
        while (index < 5 && lowered != keys[index])
            ++index;
        if (index == 5)
        {
            rest += rest.empty() ? word : " " + word;
            continue;
        }
        if (seen[index])
            return HireWordError::Repeated;
        seen[index] = true;
        creator = true;
        std::string_view const value = std::string_view(word).substr(keys[index].size());
        switch (index)
        {
            case 0:
            case 1:
                if (value.empty())
                    return HireWordError::Name;
                (index == 0 ? order.name : order.surname) = value;
                break;
            case 2:
                if (!ParseProfessions(value, order.professions))
                    return HireWordError::Professions;
                break;
            case 3:
                if (!ParseU32(value, order.preview) || !order.preview)
                    return HireWordError::Preview;
                break;
            default:
                if (!ParseLook(value, order.picks))
                    return HireWordError::Look;
                break;
        }
    }
    if (order.preview && !order.picks.empty())
        return HireWordError::Look;
    if (creator)
        for (std::string const& word : SplitWords(tail))
            order.key += " " + word;
    return HireWordError::None;
}

struct Preview
{
    std::uint32_t id = 0;
    std::uint64_t owner = 0;
    std::uint64_t subject = 0;   // the companion an edit was previewed for, 0 for a new hire
    std::uint8_t classId = 0;
    std::uint8_t race = 0;
    std::uint8_t gender = 0;
    std::vector<Choice> look;
    std::uint64_t expiresMs = 0;
};

// The previews players may still hire or save. The newest `perOwner` of a player count; a preview serves any number of hires
// until it expires, and nobody but its owner.
class PreviewBook
{
public:
    PreviewBook(std::uint64_t lifeMs, std::size_t perOwner) : m_lifeMs(lifeMs), m_perOwner(perOwner) { }

    void Add(Preview preview, std::uint64_t nowMs)
    {
        Sweep(nowMs);
        preview.expiresMs = nowMs + m_lifeMs;
        std::size_t const owned = std::size_t(std::count_if(m_previews.begin(), m_previews.end(),
            [&](Preview const& p) { return p.owner == preview.owner; }));
        if (owned >= m_perOwner)
            m_previews.erase(std::find_if(m_previews.begin(), m_previews.end(),
                [&](Preview const& p) { return p.owner == preview.owner; }));
        m_previews.push_back(std::move(preview));
    }

    Preview const* Find(std::uint64_t owner, std::uint32_t id, std::uint64_t nowMs)
    {
        Sweep(nowMs);
        for (Preview const& preview : m_previews)
            if (preview.id == id && preview.owner == owner)
                return &preview;
        return nullptr;
    }

    void Forget(std::uint64_t owner) { std::erase_if(m_previews, [&](Preview const& p) { return p.owner == owner; }); }
    std::size_t Size() const { return m_previews.size(); }

private:
    void Sweep(std::uint64_t nowMs) { std::erase_if(m_previews, [&](Preview const& p) { return p.expiresMs <= nowMs; }); }

    std::uint64_t m_lifeMs;
    std::size_t m_perOwner;
    std::vector<Preview> m_previews;
};

// Ids for rows the server makes up. A client keeps such rows in its cache across sessions, so an id never comes back with other
// content: each run starts at the seconds since 2026, and one id a second is more than is ever handed out.
class RowIds
{
public:
    RowIds(std::uint32_t base, std::uint32_t range, std::uint32_t step) : m_base(base), m_range(range), m_step(step) { }

    // The first of `step` ids nobody else uses.
    std::uint32_t Next(std::uint64_t unixSeconds)
    {
        constexpr std::uint64_t kStart = 1767225600;
        std::uint64_t const since = unixSeconds > kStart ? unixSeconds - kStart : 0;
        m_last = std::max(m_last + 1, since);
        return m_base + std::uint32_t(m_last % (m_range / m_step)) * m_step;
    }

private:
    std::uint32_t m_base;
    std::uint32_t m_range;
    std::uint32_t m_step;
    std::uint64_t m_last = 0;
};

// Cut to whole UTF-8 characters, with the field separator taken out: a display text inside a TBM line.
inline std::string FieldText(std::string_view text, std::size_t maxBytes)
{
    std::size_t end = std::min(text.size(), maxBytes);
    while (end < text.size() && end > 0 && (static_cast<unsigned char>(text[end]) & 0xC0) == 0x80)
        --end;
    std::string out(text.substr(0, end));
    for (char& c : out)
        if (c == '|' || static_cast<unsigned char>(c) < 0x20)
            c = ' ';
    return out;
}

// `CREATOR|token|options|option id|choices|choice id|option name|choice name`. A choice without a name shows its number.
inline std::string CreatorRow(std::string_view token, std::size_t options, std::uint32_t optionId, std::size_t choices,
    std::size_t choiceIndex, std::uint32_t choiceId, std::string_view optionName, std::string_view choiceName)
{
    std::string const option = optionName.empty() ? "#" + std::to_string(optionId) : FieldText(optionName, 64);
    std::string const choice = choiceName.empty() ? "#" + std::to_string(choiceIndex + 1) : FieldText(choiceName, 64);
    return "TBM:CREATOR|" + std::string(token) + "|" + std::to_string(options) + "|" + std::to_string(optionId) + "|" +
        std::to_string(choices) + "|" + std::to_string(choiceId) + "|" + option + "|" + choice;
}
}
