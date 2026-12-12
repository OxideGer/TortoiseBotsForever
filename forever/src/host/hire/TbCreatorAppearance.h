#pragma once

#include "host/TbBotAppearancePure.h"

#include <charconv>
#include <string_view>

class WorldSession;
class Player;

namespace TortoiseBots::hire
{
using Look = std::vector<tbhost::appearance::Choice>;
using LookOptions = std::vector<tbhost::appearance::OptionChoices>;

LookOptions AppearanceOptions(WorldSession& session, uint8_t race, uint8_t classId, uint8_t gender);
Look ResolveCreatorLook(WorldSession& session, uint8_t race, uint8_t classId, uint8_t gender, Look const& look, Player const* existing);

inline bool ParseLook(std::string_view text, Look& result)
{
    auto read = [](std::string_view token, uint32_t& id)
    {
        if (token.empty() || token.size() > 10)
            return false;
        auto const end = token.data() + token.size();
        auto const parsed = std::from_chars(token.data(), end, id);
        return parsed.ec == std::errc{} && parsed.ptr == end && id != 0;
    };
    Look parsed;
    for (;;)
    {
        auto const comma = text.find(',');
        auto const pair = text.substr(0, comma);
        auto const colon = pair.find(':');
        tbhost::appearance::Choice choice;
        if (parsed.size() >= 64 || colon == std::string_view::npos ||
            !read(pair.substr(0, colon), choice.optionId) || !read(pair.substr(colon + 1), choice.choiceId))
            return false;
        for (auto const& prior : parsed)
            if (prior.optionId == choice.optionId)
                return false;
        parsed.push_back(choice);
        if (comma == std::string_view::npos)
            break;
        text.remove_prefix(comma + 1);
    }
    result = std::move(parsed);
    return true;
}

inline bool RestrictOption(LookOptions& groups, uint32_t optionId, std::vector<uint32_t> const& allowed)
{
    for (auto& group : groups)
    {
        if (group.optionId != optionId)
            continue;
        auto& ids = group.choiceIds;
        ids.erase(std::remove_if(ids.begin(), ids.end(), [&](uint32_t id)
            { return std::find(allowed.begin(), allowed.end(), id) == allowed.end(); }), ids.end());
        return !ids.empty();
    }
    return false;
}

inline bool ApplyLook(Look& current, Look const& request, LookOptions const& groups)
{
    if (request.size() > current.size())
        return false;
    Look updated = current;
    for (std::size_t index = 0; index < request.size(); ++index)
    {
        auto const& wanted = request[index];
        auto matches = [&](auto const& choice) { return choice.optionId == wanted.optionId; };
        auto slot = std::find_if(updated.begin(), updated.end(), matches);
        if (slot == updated.end() || std::any_of(request.begin(), request.begin() + index, matches))
            return false;
        slot->choiceId = wanted.choiceId;
    }
    if (!tbhost::appearance::IsCompleteChoiceSet(updated, groups))
        return false;
    current = std::move(updated);
    return true;
}
}
