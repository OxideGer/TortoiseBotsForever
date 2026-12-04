#pragma once

#include <cstdint>

namespace ai
{
    // A quest the bot has not turned in yet: still in the log with its objectives
    // unfinished (incomplete) or finished and waiting for the turn-in (complete).
    // A rewarded, failed or absent quest asks for no stock.
    inline bool QuestAwaitsTurnIn(bool inLog, bool incomplete, bool complete, bool rewarded)
    {
        return inLog && !rewarded && (incomplete || complete);
    }

    // Copies of one stack the between-runs vendor may take: 0 for a quest starter
    // (using it starts a quest, so it is never stock), else the bag total above what
    // every waiting quest still needs, capped at the stack. A stack is sold whole when
    // all of it is surplus; otherwise only its surplus copies leave and the rest stays.
    inline std::uint32_t QuestStockSellCount(bool startsQuest, std::uint32_t heldTotal,
        std::uint32_t stackCount, std::uint32_t questNeeded)
    {
        if (startsQuest)
            return 0;

        std::uint32_t const surplus = heldTotal > questNeeded ? heldTotal - questNeeded : 0;
        return surplus < stackCount ? surplus : stackCount;
    }
}
