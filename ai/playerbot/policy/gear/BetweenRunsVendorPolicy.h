#pragma once
#include <cstdint>

namespace ai
{
    inline constexpr std::uint32_t kBetweenRunsVendorFreeSlotsFloor = 12;
    inline constexpr std::uint32_t kBetweenRunsVendorCooldownSec = 30;
    inline constexpr std::uint32_t kBetweenRunsVendorMaxQuality = 3; // up to Rare (blue)

    inline bool ShouldVendorBetweenRuns(bool inWorld, bool alive, bool inCombat, bool inBattleground,
        bool hasRealPlayerMaster, bool isHired, bool inRunningRun, std::uint32_t freePlainSlots,
        bool hasVendorInReach, bool cooldownActive)
    {
        if (!inWorld || !alive || inCombat || inBattleground)
            return false;
        if (hasRealPlayerMaster || isHired || inRunningRun || cooldownActive)
            return false;
        if (freePlainSlots >= kBetweenRunsVendorFreeSlotsFloor)
            return false;
        return hasVendorInReach;
    }

    // Between-runs auto-vendor sells grey junk and non-soulbound unneeded items
    // up to Rare quality, never soulbound non-grey items, open-trade stacks,
    // run-given items, or guild-order stock.
    inline bool IsBetweenRunsVendorItem(std::uint32_t quality, std::uint32_t sellPrice,
        bool isSoulbound, bool inTrade, bool isRunGiven, bool isGuildOrderProtected)
    {
        if (sellPrice == 0 || inTrade || isRunGiven || isGuildOrderProtected)
            return false;
        if (quality > kBetweenRunsVendorMaxQuality)
            return false;
        if (quality > 0 && isSoulbound)
            return false;
        return true;
    }
}
