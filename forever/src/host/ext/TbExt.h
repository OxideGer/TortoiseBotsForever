// The companion suite: the add-on facing features this fork adds beside the upstream host services. Upstream files carry one
// line for all of it (TbScripts.cpp calls ext::AddScripts()); every feature lives in its own files in this folder and
// registers itself here. Nothing is registered in a build without the engine.
//
// Threading: verbs run in the addon drain and commands in the chat handler, both on the world thread.
#pragma once

#include "host/player/TbPlayerAuthPure.h"

#include <cstdint>
#include <string>
#include <string_view>

class Player;

namespace TortoiseBots::ext
{
// Called once from AddSC_tortoisebots, after every upstream verb is registered.
void AddScripts();

// One per feature file: registers its verbs, capabilities, scripts. Called by AddScripts.
void RegisterCreator();    // creator, creatorpreview, creatorinspect, creatoredit
void RegisterRaidQuote();  // raidquote and the confirmed `hire raid`
void RegisterRemote();     // prep, bag, bank, remote
void RegisterQuestLog();   // questlog
void RegisterGroupQueue(); // lfg
void RegisterLanguage();   // the stored language choice
void RegisterSelf();       // selfpanel, `.bot self`, `.bot lazy`
void RegisterWorldBoss();  // `.bot worldboss`
void RegisterLegacy();     // the older panels: add-on prefixes PBC and FBOTS, `.playerbot`
void RegisterProbe();   // the test access, off by default

// `.bot language auto|<language>|status`, called by the player entry. Always answers.
bool HandleLanguage(Player* player, std::string_view tail);

// `.bot self` and `.bot lazy`; false for any other word. Called from the player command entry (host/player/TbPlayerCmd.cpp).
bool HandleSelfCommand(Player* player, std::string_view verb, std::string_view args);

// `.bot worldboss call|status|cancel`, called by the player entry. Always answers.
bool HandleWorldBoss(Player* player, std::string_view args);

// Read on world config load and on every reload.
void LoadCreatorConfig();
void LoadRemoteConfig();
void LoadSelfConfig();
void LoadLifeConfig();
void LoadWorldBossConfig();

// The live bot of that name when the caller may act on it at `tier`. Otherwise answers `TBM:ACTION_ERR|verb|code|text` and
// returns null. Owner tier means owned by the caller's Battle.net account, the caller's own hire, or a guild bot the caller
// controls; a GM passes. Never keep the pointer past the current call.
Player* RequireBot(Player* caller, std::string_view verb, std::string_view name, player::Tier tier);
}
