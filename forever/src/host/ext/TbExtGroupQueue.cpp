// The TBM verb `lfg join <id> <role>|status|leave` of the panel's Groups page: the caller's own place in the fill of
// host/TbHostLfgFill.h, answered with one ACK or ERR line in the caller's language.
#include "host/ext/TbExt.h"

#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1

#include "host/TbAddonChannel.h"
#include "host/TbHostLfgFill.h"
#include "host/TbLfgFillPure.h"
#include "host/TbText.h"
#include "host/ext/TbExtGroupQueuePure.h"

#include "Config.h"
#include "DB2Stores.h"
#include "Player.h"
#include "RBAC.h"
#include "WorldSession.h"

namespace TortoiseBots::ext
{
namespace
{
// What one line can carry after `TBM:ACTION_ACK|lfg|player|1|`.
constexpr std::size_t kAnswerBytes = 220;

std::string RoleText(Player* player, std::string const& role)
{
    return tbtext::Phrase(player, role == "dps" ? "damage" : role);
}

std::string RoleList(Player* player, std::vector<std::string> const& roles)
{
    std::string out;
    for (std::string const& role : roles)
        out += (out.empty() ? "" : ", ") + RoleText(player, role);
    return out.empty() ? tbtext::Phrase(player, "nobody") : out;
}

void Answer(Player* player, std::string const& text)
{
    addon::Ack(player, "lfg", "player", 1, pure::ClipUtf8(pure::WireText(text), kAnswerBytes));
}

// The dungeon's name in the client's language. A Group Finder listing keeps its activity id in the same field, so the row only
// counts when its English name is the one the queue kept.
std::string DungeonName(Player* player, std::uint32_t dungeon, std::string const& kept)
{
    LFGDungeonsEntry const* const entry = sLFGDungeonsStore.LookupEntry(dungeon);
    if (entry && entry->Name[LOCALE_enUS] && kept == entry->Name[LOCALE_enUS])
        if (char const* name = entry->Name[player->GetSession()->GetSessionDbcLocale()]; name && *name)
            return name;
    return kept;
}

void HandleJoin(Player* player, groupqueue::Request const& request)
{
    if (LFGDungeonsEntry const* entry = sLFGDungeonsStore.LookupEntry(request.dungeon))
    {
        MapEntry const* const map = entry->MapID > 0 ? sMapStore.LookupEntry(entry->MapID) : nullptr;
        if (!map || !map->IsDungeon())
        {
            addon::Err(player, "lfg", "no-such-dungeon", "That ID is not a dungeon.");
            return;
        }
        MapDifficultyEntry const* difficulty = entry->DifficultyID > 0
            ? sDB2Manager.GetMapDifficultyData(map->ID, Difficulty(entry->DifficultyID)) : nullptr;
        if (!difficulty)
            difficulty = sDB2Manager.GetDefaultMapDifficulty(map->ID);
        std::uint32_t const size = difficulty && difficulty->MaxPlayers > 0 ? std::uint32_t(difficulty->MaxPlayers) : 0;
        if (map->IsRaid() || !groupqueue::FitsParty(size))
        {
            addon::Err(player, "lfg", "raid", tbtext::Phrase(player,
                "{1} is for up to {2} players. The queue fills parties of five; use the raid recruitment for it.",
                { DungeonName(player, request.dungeon, entry->Name[LOCALE_enUS] ? entry->Name[LOCALE_enUS] : ""),
                    std::to_string(size ? size : 40) }));
            return;
        }
    }
    std::string const role(request.role);
    lfg::JoinResult const joined = lfg::Join(player, request.dungeon, lfgfill::RoleOf(role));
    if (!joined.ok)
    {
        addon::Err(player, "lfg", joined.code, joined.detail);
        return;
    }
    Answer(player, tbtext::Phrase(player, "Queued for {1} as {2}. Still needed: {3}. Bots join one at a time.",
        { DungeonName(player, request.dungeon, joined.dungeonName), RoleText(player, role), RoleList(player, joined.need) }));
}

void HandleStatus(Player* player)
{
    for (lfg::StatusRow const& row : lfg::Rows())
    {
        if (row.player != player->GetName())
            continue;
        std::string joined;
        for (std::string const& pair : row.filled)
        {
            std::size_t const colon = pair.find(':');
            joined += (joined.empty() ? "" : ", ") + pair.substr(colon + 1) + " (" + RoleText(player, pair.substr(0, colon)) + ")";
        }
        if (joined.empty())
            joined = tbtext::Phrase(player, "nobody");
        std::string const dungeon = DungeonName(player, row.dungeon, row.dungeonName);
        if (row.complete)
        {
            Answer(player, tbtext::Phrase(player, "The party for {1} is complete: {2}.", { dungeon, joined }));
            return;
        }
        std::string text = tbtext::Phrase(player, "Waiting for {1} as {2}. Still needed: {3}. Joined: {4}.",
            { dungeon, RoleText(player, lfgfill::RoleName(row.role)), RoleList(player, row.need), joined });
        if (!row.blocked.empty())
            text = tbtext::Phrase(player, "No free bot right now for: {1}.", { RoleList(player, row.blocked) }) + " " + text;
        Answer(player, text);
        return;
    }
    Answer(player, tbtext::Phrase(player, "You are not in the queue."));
}

void HandleLfg(Player* player, std::string_view args)
{
    if (!player || !player->GetSession())
        return;
    // The same switch `.bot lfg` stands behind (TbPlayerCmd.cpp Dispatch).
    if (!sConfigMgr->GetBoolDefault("TortoiseBots.Player.Commands", true) &&
        !player->GetSession()->HasPermission(rbac::RBAC_PERM_COMMAND_GM))
    {
        addon::Err(player, "lfg", "players-off", "player commands are switched off on this server");
        return;
    }
    groupqueue::Request const request = groupqueue::Parse(args);
    switch (request.action)
    {
        case groupqueue::Action::Join:
            HandleJoin(player, request);
            return;
        case groupqueue::Action::Status:
            HandleStatus(player);
            return;
        case groupqueue::Action::Leave:
        {
            lfg::LeaveResult const left = lfg::Leave(player);
            if (!left.queued)
                Answer(player, tbtext::Phrase(player, "You are not in the queue."));
            else if (left.released.empty())
                Answer(player, tbtext::Phrase(player, "You left the queue."));
            else
                Answer(player, tbtext::Phrase(player, "You left the queue; {1} bots left the party.",
                    { std::to_string(left.released.size()) }));
            return;
        }
        case groupqueue::Action::None:
            break;
    }
    addon::Err(player, "lfg", "usage", "lfg join <dungeon id> <tank|healer|dps>, lfg status or lfg leave");
}
}

void RegisterGroupQueue()
{
    addon::RegisterVerb("lfg", &HandleLfg);
}
}

#endif
