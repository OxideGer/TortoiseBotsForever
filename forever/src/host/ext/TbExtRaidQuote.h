// The confirmation half of `.bot hire raid` for the player command (host/player/TbPlayerCmd.cpp). The raidquote verb is
// registered by ext::RegisterRaidQuote (TbExt.h). World thread only.
#pragma once

#include <string>
#include <string_view>

class Player;

namespace TortoiseBots::ext::raidquote
{
// Takes `confirm=<terms>` out of the words. Without one the command stays as it was: `terms` is empty. With one the player must
// hold an open quote for exactly these words and terms; it is used up here, so a confirmation counts once. False with a refusal.
bool TakeConfirmation(Player* hirer, std::string_view args, std::string& words, std::string& terms, std::string& code,
    std::string& message);
}
