#pragma once

// Localized module whispers (#43). Compiles in both SLICE1=ON and SLICE1=OFF builds.
// World thread only (config load, whispers, answers, and the `.bot language` choices).

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

class Player;

namespace TortoiseBots
{
namespace tbtext
{

void LoadConfig();
bool Enabled();
uint8_t LocaleOf(Player const* receiver);
std::string For(Player const* receiver, std::string_view key, std::vector<std::string> const& args = {});
void Whisper(Player* bot, Player* receiver, std::string_view key, std::vector<std::string> const& args = {});
std::string CreatureName(uint32_t entry, uint8_t locale);
// An answer of the host itself, looked up by its English text (host/ext/TbExtPhrasesPure.h); untranslated text comes back as it is.
// Phrase fills {1}..{9} of a known sentence, Line recognises a finished one.
std::string Phrase(Player const* receiver, std::string_view english, std::vector<std::string> const& args = {});
std::string Line(Player const* receiver, std::string_view english);
// The account's language choice as a LocaleConstant, -1 = follow the client. It wins over TortoiseBots.Texts.Localize; the stored
// side is host/ext/TbExtLanguage.cpp.
void SetChoice(uint32_t bnet, int locale);
int Choice(uint32_t bnet);

} // namespace tbtext
} // namespace TortoiseBots
