#pragma once
#include "playerbot/playerbot.h"
#include "../generic/ClassChoicePolicy.h"

namespace ai
{
// The curse the saved `.bot choice curse` order wants, as its spell name; empty
// on auto or when the bot no longer knows it (respec falls back to auto).
// Doom keeps no sanity rules here: if ordered, it is cast.
inline std::string OrderedCurseFor(PlayerbotAI* ai)
{
    std::string const stored =
        ai->GetAiObjectContext()->GetValue<std::string>("manual saved string", "choice curse")->Get();
    // The one word-to-spell resolver the command and the addon validate with,
    // so a saved "shadow" casts the same merged Forever curse a new order does.
    std::string const want = ChoiceSpell(CHOICE_CURSE, stored);
    if (want.empty())
        return std::string();
    return ai->HasSpell(want) ? want : std::string();
}

// The player's manual Curse of the Elements order. `curse shadow` is the alias
// for the curse Forever merged into Elements (Curse of Shadow): it registers the
// same trigger and action names, so every gate that lifts the automatic curse
// rules for `curse elements` has to lift them for the alias too.
inline bool CurseElementsManual(PlayerbotAI* ai)
{
    return ai->HasStrategy("curse elements", BotState::BOT_STATE_COMBAT) ||
        ai->HasStrategy("curse shadow", BotState::BOT_STATE_COMBAT);
}

// The player asked for the merged curse, by a manual row, its alias or a saved
// `.bot choice` order. The trigger and the cast both ask this, so they always
// resolve the same target and the same slot rule.
inline bool CurseElementsOrdered(PlayerbotAI* ai)
{
    return CurseElementsManual(ai) || OrderedCurseFor(ai) == "curse of the elements";
}
}
