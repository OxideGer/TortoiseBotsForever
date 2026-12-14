// The creator half of `.bot hire` for the player command (host/player/TbPlayerCmd.cpp): the extra words (name, surname,
// professions, a previewed or picked look) are read before the hire words are parsed and resolved once class, race and gender
// are known. The verbs of the creator page are registered by ext::RegisterCreator (TbExt.h). World thread only.
#pragma once

#include "host/ext/TbExtCreatorPure.h"

#include <string>
#include <string_view>

class Player;

namespace TortoiseBots::hire
{
struct Selection;
}

namespace TortoiseBots::ext::creator
{
// False with a refusal. `rest` is what hire::ParseHireCommand reads.
bool ReadHire(Player* hirer, std::string_view tail, pure::HireOrder& order, std::string& rest, std::string& code, std::string& message);

// Checks the order against the chosen class, race and gender and fills the selection. Admits the request to the duplicate guard,
// so every true answer is followed by HireAnswered.
bool ResolveHire(Player* hirer, pure::HireOrder const& order, hire::Selection& selection, std::string& code, std::string& message);

// A hire that was refused changed nothing: the same request may come again at once.
void HireAnswered(Player* hirer, pure::HireOrder const& order, bool hired);

// The creator requests of the older panels (CREATOR_*, host/ext/TbExtLegacy.h).
void AddLegacyPages();
}
