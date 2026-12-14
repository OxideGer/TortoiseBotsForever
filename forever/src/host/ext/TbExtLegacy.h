// The older panels' channel beside TBM: requests under the add-on prefixes PBC (framed, TbExtLegacyPure.h) and FBOTS (a group
// order as plain text), and the older command name `.playerbot`. The hooks only copy text into a queue; every handler runs on the
// world thread. Feature files register their request types here, like the verbs of the TBM channel.
#pragma once

#include "host/ext/TbExtLegacyPure.h"

#include "ObjectGuid.h"

#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

class Player;

namespace TortoiseBots::ext::legacy
{
using Handler = void (*)(Player* player, std::uint32_t seq, Fields const& fields);

// Startup only.
void Register(std::string_view type, Handler handler);

// The answer to request `seq`, on the link this player's panel chose with PING.
void Answer(Player* player, std::uint32_t seq, std::string_view type, Fields const& fields);

// A message nobody asked for: `severity` info, warn or good; the panels show or act on `event`.
void Push(Player* player, std::string_view severity, std::string const& guid, std::string_view event, std::string_view detail);

// Runs one `.bot` line and returns what it said instead of printing it.
std::vector<std::string> RunBotLine(Player* player, std::string_view rest);

// `.playerbot ...`; false: not ours, the core answers. Called from the player command entry.
bool HandleCommand(Player* player, std::string_view command);

// For TbExtProbe.cpp: hands a request in as if it had come over the channel, and shows every answer sent. False: no such type.
bool Feed(Player* player, std::string_view type, std::string_view body);
void SetTap(void (*tap)(Player* to, std::string_view line));

// TbExtLegacyOrders.cpp: one order as the panel words it, for the caller's group.
void HandleOrder(Player* player, std::string_view text);
// A typed party or raid line; true when it was an order of the panels and no bot shall read it as well.
bool HandlePartyLine(Player* player, std::string_view text);
// A whisper to one bot, or the bot window's order for it; true when it was one.
bool OrderBot(Player* player, Player* bot, std::string_view text);
// The bots of the player's group that take this player's orders.
std::vector<Player*> GroupBots(Player* player);
void AddOrderScripts();

// panel/PanelCompat.cpp: the requests and the tick of the bot windows (inventory, gear, professions, camp, supplies, preparation).
void AddWindowScripts();

// TbExtLegacyTeam.cpp: the companions a player keeps. `.bot add <class>`, call, dismiss, save, unsave, delete, list and
// summon saved|all. False: not a word of these, the player command goes on.
bool HandleTeam(Player* player, std::string_view verb, std::string_view args);
// The next companion takes a raid seat: the player leads a raid already, or the party is full and may become one.
bool NextHireNeedsRaid(Player* player);
// `gear match|best|bis|t1|t2|t3`, the kit of the next companions.
void HandleGearChoice(Player* player, std::string const& word);
// The player's own: a companion, an own character played as a bot, one that follows this player alone.
bool IsMine(Player* player, ObjectGuid const& bot);
std::vector<Player*> MyBots(Player* player);
// Everyone on the player's list, in the world or not.
std::vector<ObjectGuid> MyRoster(Player* player);
bool IsSaved(Player* player, ObjectGuid const& bot);
// Logs the companion or own character in, or brings it here when it is in the world. Empty string = on its way.
std::string CallBot(Player* player, ObjectGuid const& bot);
std::string SendAway(Player* player, Player* bot);
// Remembers the role and spec the companion plays now, for its next login.
void NoteRole(Player* player, ObjectGuid const& bot);
void AddTeamScripts();

// Small notes of the panels per character, kept in the characters database (`tb_panel_store`). `name` and `value` are words of
// this module or numbers, never text a player typed.
namespace store
{
std::map<std::string, std::string> All(std::uint64_t owner, std::string_view kind);
std::string Get(std::uint64_t owner, std::string_view kind, std::string_view name);
void Set(std::uint64_t owner, std::string_view kind, std::string_view name, std::string_view value);
void Erase(std::uint64_t owner, std::string_view kind, std::string_view name);
}

// TbExtLegacyFinder.cpp: `.bot dungeon <name|any|list|leave|cancel> [role]` and `.bot lfg [role]`.
bool HandleDungeon(Player* player, std::string_view args);
bool HandleFill(Player* player, std::string_view args);
// Came with the finder for one dungeon: deleted when it is sent away.
bool IsLent(ObjectGuid const& bot);
// One of kTank, kHealer, kDamage (TbExtLegacyFinderPure.h).
std::uint8_t RoleOf(Player* member);
void AddFinderScripts();

// TbExtLegacyBot.cpp: the bot window's pages and its orders for one bot.
void AddBotPages();
// One order as the bot window or a whisper gives it: the window's own words (prefer, setrole, talents, equip ...), then the words of
// the group orders. False: none of them.
bool OrderBotLine(Player* player, Player* bot, std::string_view line);
// A whisper to a bot. False: the bot's own chat commands read it.
bool HearWhisper(Player* player, Player* bot, std::string_view line);
// The talent build the player gave this bot, back in force after a restart.
void RestoreBuild(Player* player, ObjectGuid const& bot);

// TbExtQuestLog.cpp: a bot's quest log in the reader's language.
struct QuestGoal
{
    std::uint32_t id = 0, have = 0, need = 1;
    std::string text;
};
struct QuestRow
{
    std::uint32_t id = 0, status = 3, level = 0;    // 1 complete, 3 in progress, 5 failed
    std::string title;
    std::vector<QuestGoal> goals;
};
std::vector<QuestRow> ReadQuestLog(Player* reader, Player* bot);

// TbExtLegacyTactics.cpp: the player's plan for one boss.
void HandleTactics(Player* player, std::string const& what);
void AddTacticScripts();

// TbExtLegacyGm.cpp: the GameMaster reports and fleet orders without an equivalent of their own here.
void HandleGmWord(Player* player, std::string_view word, std::string_view args);
// Startup only: the tick that spreads a summon of all bots.
void AddGmScripts();
// `.bot population off|low|medium|high|<n>`; always answers.
void HandlePopulation(Player* player, std::string_view args);
}
