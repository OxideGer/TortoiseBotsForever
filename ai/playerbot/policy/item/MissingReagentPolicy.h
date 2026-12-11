#pragma once

// Which reagent a stocked-out cast is missing, as plain data. The AI side
// gathers the spell's reagent list and the bag counts; the header names the
// first short one and renders the one-line tells, so the standalone test
// checks it without a server.

#include <cstddef>
#include <cstdint>
#include <string>

namespace TortoiseBots
{
namespace MissingReagent
{

struct ReagentNeed
{
    std::uint32_t itemId = 0;
    std::uint32_t need = 0;
    std::uint32_t held = 0;
};

// The first reagent the bags cannot pay for, or itemId 0 when all are covered.
inline ReagentNeed FirstMissing(ReagentNeed const* needs, std::size_t count)
{
    for (std::size_t i = 0; i < count; ++i)
        if (needs[i].itemId && needs[i].held < needs[i].need)
            return needs[i];
    return ReagentNeed();
}

inline bool IsMissing(ReagentNeed const& missing)
{
    return missing.itemId != 0;
}

// "Arcane Powder x1 (have 0)": the parenthetical only when a count is named.
inline std::string DescribeNeed(ReagentNeed const& missing, char const* name)
{
    std::string text = name && *name ? name : "reagent";
    if (missing.need)
        text += " x" + std::to_string(missing.need) + " (have " + std::to_string(missing.held) + ")";
    return text;
}

} // namespace MissingReagent
} // namespace TortoiseBots
