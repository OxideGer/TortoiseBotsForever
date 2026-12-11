#pragma once
#include "playerbot/playerbot.h"

namespace ai
{
// The player's manual Curse of the Elements order. `curse shadow` is the alias
// for the curse Forever merged into Elements (Curse of Shadow): it registers the
// same trigger and action names, so every gate that lifts the automatic curse
// rules for `curse elements` has to lift them for the alias too.
inline bool CurseElementsManual(PlayerbotAI* ai)
{
    return ai->HasStrategy("curse elements", BotState::BOT_STATE_COMBAT) ||
        ai->HasStrategy("curse shadow", BotState::BOT_STATE_COMBAT);
}
}
