// The `questlog` verb without the core: the request words, the reward choice and the QUEST_ROW line the panel's Quests page
// parses (TortoiseBotsForeverPanel_Quests.lua). Tested by forever/tools/test_ext_quest_log.cpp.
#pragma once

#include "host/ext/TbExtWirePure.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace TortoiseBots::ext::questlog
{
enum class Action : std::uint8_t
{
    None,
    List,
    Accept,
    Share,
    TurnIn,
    Drop
};

struct Request
{
    Action action = Action::None;
    std::string bot;
    std::string token;
    std::uint32_t quest = 0;
    std::uint32_t reward = 0;   // an item or currency id, 0 = none named
};

// `<bot> <token> list` or `<bot> <token> accept|share|turnin|drop <id> [reward]`; only turnin takes the reward. Anything else
// leaves the action None.
inline Request Parse(std::string_view args)
{
    Request request;
    std::vector<std::string_view> const words = pure::Words(args);
    if (words.size() < 3 || !pure::PositiveNumber(words[1], 4294967295ull))
        return request;
    request.bot = words[0];
    request.token = words[1];
    if (words[2] == "list")
    {
        if (words.size() == 3)
            request.action = Action::List;
        return request;
    }
    Action action = Action::None;
    if (words[2] == "accept")
        action = Action::Accept;
    else if (words[2] == "share")
        action = Action::Share;
    else if (words[2] == "turnin")
        action = Action::TurnIn;
    else if (words[2] == "drop")
        action = Action::Drop;
    if (action == Action::None || words.size() < 4 || words.size() > (action == Action::TurnIn ? 5u : 4u))
        return request;
    request.quest = static_cast<std::uint32_t>(pure::PositiveNumber(words[3], 4294967295ull));
    if (!request.quest)
        return request;
    if (words.size() == 5)
    {
        request.reward = static_cast<std::uint32_t>(pure::PositiveNumber(words[4], 4294967295ull));
        if (!request.reward)
            return request;
    }
    request.action = action;
    return request;
}

// One thing the bot may pick at turn-in. Items and currencies have separate id spaces.
struct Reward
{
    std::uint32_t id = 0;
    bool currency = false;
};

enum class Pick : std::uint8_t
{
    Nothing,      // the quest offers no choice and none was named
    Chosen,
    Missing,      // a choice is owed
    NotOffered
};

// An id that is an item and a currency choice of the same quest means the item: the panel shows items. A single choice needs no
// word.
inline Pick PickReward(std::vector<Reward> const& offered, std::uint32_t named, Reward& out)
{
    if (!named)
    {
        if (offered.empty())
            return Pick::Nothing;
        if (offered.size() != 1)
            return Pick::Missing;
        out = offered.front();
        return Pick::Chosen;
    }
    Reward const* found = nullptr;
    for (Reward const& reward : offered)
        if (reward.id == named && (!found || !reward.currency))
            found = &reward;
    if (!found)
        return Pick::NotOffered;
    out = *found;
    return Pick::Chosen;
}

struct Goal
{
    std::string name;
    std::uint32_t have = 0;
    std::uint32_t need = 1;
};

// TBM:QUEST_ROW|token|id|state|progress|choices|title in one wire line. The ids and the counts always arrive whole: the title
// gives way first, then the objective names share what is left.
inline std::string Row(std::string_view token, std::uint32_t quest, std::string_view state, std::vector<Goal> const& goals,
    std::vector<Reward> const& rewards, std::string_view title)
{
    std::string const head = "TBM:QUEST_ROW|" + std::string(token) + "|" + std::to_string(quest) + "|" + std::string(state) + "|";
    std::string items;
    for (Reward const& reward : rewards)
        items += (items.empty() ? "" : ",") + std::to_string(reward.id);

    std::vector<std::string> counts;
    std::size_t countBytes = 0;
    for (Goal const& goal : goals)
    {
        counts.push_back(std::to_string(goal.have < goal.need ? goal.have : goal.need) + "/" + std::to_string(goal.need));
        countBytes += counts.back().size() + 1;
    }
    std::size_t const fixed = head.size() + items.size() + 2;
    std::size_t const room = fixed < pure::kWireBytes ? pure::kWireBytes - fixed : 0;
    while (!counts.empty() && countBytes + 24 > room)
    {
        countBytes -= counts.back().size() + 1;
        counts.pop_back();
    }
    std::string name = pure::WireText(title);
    if (name.empty())
        name = "#" + std::to_string(quest);
    name = pure::ClipUtf8(name, room - countBytes);

    std::size_t left = room - countBytes - name.size();
    std::string progress;
    for (std::size_t i = 0; i < counts.size(); ++i)
    {
        if (i)
            progress += ';';
        std::size_t const share = left / (counts.size() - i);
        if (!goals[i].name.empty() && share > 5)
        {
            std::string const label = pure::ClipUtf8(pure::WireText(goals[i].name, true), share - 1);
            progress += label + " ";
            left -= label.size() + 1;
        }
        progress += counts[i];
    }
    return head + progress + "|" + items + "|" + name;
}

inline std::string End(std::string_view token, std::size_t rows)
{
    return "TBM:QUEST_END|" + std::string(token) + "|" + std::to_string(rows);
}
}
