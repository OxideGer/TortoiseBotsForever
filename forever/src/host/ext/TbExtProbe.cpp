// A test access for automated acceptance runs. `.tbprobe login <character>` puts a stand-in for a person into the world: a
// session without a client that the core and the module treat as a player's. `.tbprobe verb <character> <addon text>` and
// `.tbprobe chat <character> .bot ...` run a command as if its client had sent it and print what it would have received.
// Only characters of an account named in TortoiseBots.Create.TestAccounts can be used, never a person's, and nothing is
// registered unless TortoiseBots.Ext.Probe is set at startup.
#include "host/ext/TbExt.h"
#include "host/ext/TbExtLegacy.h"

#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1

#include "host/TbAddonChannel.h"
#include "host/player/TbPlayerCmd.h"

#include "ai/playerbot/policy/world/PoolRegistryPolicy.h"

#include "TbBotSession.h"

#include "AccountMgr.h"
#include "CharacterCache.h"
#include "Chat.h"
#include "ChatCommand.h"
#include "Config.h"
#include "Creature.h"
#include "ObjectAccessor.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "RBAC.h"
#include "ScriptMgr.h"
#include "WorldPacket.h"
#include "WorldSession.h"

#include <deque>
#include <memory>
#include <mutex>
#include <span>
#include <string>
#include <vector>

using namespace Trinity::ChatCommands;

namespace TortoiseBots::ext
{
namespace
{
constexpr std::size_t kKeptLines = 500;
std::mutex g_lineLock;             // a packet may be sent from a map thread
std::deque<std::string> g_lines;
std::vector<std::unique_ptr<BotSession>> g_people;

void Keep(Player const* to, std::string_view line);

// What a bot whispers and the server says reaches the stand-in as a chat packet only; its readable parts are kept.
void TapChat(Player* to, WorldPacket const& packet)
{
    std::string text, run;
    for (std::size_t i = 0; i <= packet.size(); ++i)
    {
        unsigned char const c = i < packet.size() ? static_cast<unsigned char>(packet.data()[i]) : 0;
        if (c >= 0x20 && c < 0x7F)
        {
            run += char(c);
            continue;
        }
        if (run.size() >= 4)
            text += (text.empty() ? "" : " ") + run;
        run.clear();
    }
    Keep(to, "CHAT " + text);
}

bool IsPerson(Player const* player)
{
    for (std::unique_ptr<BotSession> const& person : g_people)
        if (player && person->GetPlayer() == player)
            return true;
    return false;
}

void Keep(Player const* to, std::string_view line)
{
    std::lock_guard<std::mutex> lock(g_lineLock);
    if (g_lines.size() >= kKeptLines)
        g_lines.pop_front();
    g_lines.push_back(to->GetName() + " < " + std::string(line));
}

void Tap(Player* to, std::string_view line)
{
    if (IsPerson(to))
        Keep(to, line);
}

class ProbeChat final : public ChatHandler
{
public:
    explicit ProbeChat(Player* player) : ChatHandler(player->GetSession()), _player(player) { }
    void SendSysMessage(std::string_view str, bool /*escapeCharacters*/) override { Keep(_player, str); }

private:
    Player* _player;
};

void Print(ChatHandler* handler)
{
    std::deque<std::string> lines;
    {
        std::lock_guard<std::mutex> lock(g_lineLock);
        lines.swap(g_lines);
    }
    for (std::string const& line : lines)
        handler->SendSysMessage(line);
}

Player* FindPerson(ChatHandler* handler, std::string const& name)
{
    Player* player = ObjectAccessor::FindConnectedPlayerByName(name);
    if (IsPerson(player))
        return player;
    handler->SendSysMessage("probe: that character is not logged in here");
    return nullptr;
}

bool HandleLogin(ChatHandler* handler, std::string name)
{
    CharacterCacheEntry const* entry = normalizePlayerName(name) ? sCharacterCache->GetCharacterCacheByName(name) : nullptr;
    std::string account;
    if (!entry || !AccountMgr::GetName(entry->AccountId, account) ||
        !world::CreateAccountAllowed(account, sConfigMgr->GetStringDefault("TortoiseBots.Create.TestAccounts", "")) ||
        ObjectAccessor::FindConnectedPlayer(entry->Guid))
    {
        handler->SendSysMessage("probe: not a free character of a test account");
        return true;
    }
    auto person = std::make_unique<BotSession>(entry->AccountId, account, false);
    person->SetChatTap(&TapChat);
    if (person->BeginLogin(entry->Guid))
        g_people.push_back(std::move(person));
    return true;
}

bool HandleLogout(ChatHandler* handler, std::string name)
{
    if (Player* player = FindPerson(handler, name))
        static_cast<BotSession*>(player->GetSession())->RequestLogout("probe");
    return true;
}

bool HandleVerb(ChatHandler* handler, std::string name, Tail text)
{
    Player* player = FindPerson(handler, name);
    if (!player)
        return true;
    Print(handler);
    if (!addon::Dispatch(player, text))
        handler->SendSysMessage("probe: no such verb");
    Print(handler);
    return true;
}

bool HandleChat(ChatHandler* handler, std::string name, Tail text)
{
    Player* player = FindPerson(handler, name);
    if (!player || text.empty())
        return true;
    Print(handler);
    std::vector<std::string> lines;
    player::SetReplySink(&lines);
    ProbeChat(player).ParseCommands(text);
    player::SetReplySink(nullptr);
    for (std::string const& line : lines)
        Keep(player, line);
    Print(handler);
    return true;
}

// `.tbprobe panel <character> <TYPE>|<fields>`: a request of the older panels.
bool HandlePanel(ChatHandler* handler, std::string name, Tail text)
{
    Player* player = FindPerson(handler, name);
    if (!player)
        return true;
    Print(handler);
    std::string_view const line = text;
    std::size_t const bar = std::min(line.find('|'), line.size());
    if (!legacy::Feed(player, line.substr(0, bar), line.substr(std::min(bar + 1, line.size()))))
        handler->SendSysMessage("probe: no such request");
    Print(handler);
    return true;
}

// `.tbprobe order <character> <words>`: an order of the older panels for the group.
bool HandleOrder(ChatHandler* handler, std::string name, Tail text)
{
    Player* player = FindPerson(handler, name);
    if (!player)
        return true;
    Print(handler);
    std::vector<std::string> lines;
    player::SetReplySink(&lines);
    legacy::HandleOrder(player, text);
    player::SetReplySink(nullptr);
    for (std::string const& line : lines)
        Keep(player, line);
    Print(handler);
    return true;
}

// With an entry: step up to the nearest living creature of that kind and select it, as a click would. Always prints the selection.
bool HandleTarget(ChatHandler* handler, std::string name, Optional<uint32> entry)
{
    Player* player = FindPerson(handler, name);
    if (!player)
        return true;
    if (entry)
        if (Creature* creature = player->FindNearestCreature(*entry, 100.0f, true))
        {
            Position const at = creature->GetNearPosition(3.0f, 0.0f);
            player->NearTeleportTo(at.GetPositionX(), at.GetPositionY(), at.GetPositionZ(), at.GetAbsoluteAngle(creature));
            player->SetSelection(creature->GetGUID());
        }
    Unit const* target = player->GetSelectedUnit();
    handler->PSendSysMessage("target %s hp=%u combat=%u swing=%u casting=%u", target ? target->GetName().c_str() : "none",
        target ? uint32(target->GetHealthPct()) : 0, uint32(player->IsInCombat()), uint32(player->GetVictim() != nullptr),
        uint32(player->IsNonMeleeSpellCast(false)));
    return true;
}

bool HandleRead(ChatHandler* handler)
{
    Print(handler);
    return true;
}

class tortoisebots_ext_probe_tick : public WorldScript
{
public:
    tortoisebots_ext_probe_tick() : WorldScript("tortoisebots_ext_probe_tick") { }
    void OnUpdate(uint32 diff) override
    {
        std::erase_if(g_people, [diff](std::unique_ptr<BotSession> const& person) { return !person->Tick(diff); });
    }
    void OnShutdown() override { g_people.clear(); }
};

class tortoisebots_ext_probe : public CommandScript
{
public:
    tortoisebots_ext_probe() : CommandScript("tortoisebots_ext_probe") { }

    std::span<ChatCommandBuilder const> GetCommands() const override
    {
        static ChatCommandTable probe =
        {
            { "login", HandleLogin, rbac::RBAC_PERM_COMMAND_ACCOUNT_CREATE, Console::Yes },
            { "logout", HandleLogout, rbac::RBAC_PERM_COMMAND_ACCOUNT_CREATE, Console::Yes },
            { "verb", HandleVerb, rbac::RBAC_PERM_COMMAND_ACCOUNT_CREATE, Console::Yes },
            { "chat", HandleChat, rbac::RBAC_PERM_COMMAND_ACCOUNT_CREATE, Console::Yes },
            { "panel", HandlePanel, rbac::RBAC_PERM_COMMAND_ACCOUNT_CREATE, Console::Yes },
            { "order", HandleOrder, rbac::RBAC_PERM_COMMAND_ACCOUNT_CREATE, Console::Yes },
            { "target", HandleTarget, rbac::RBAC_PERM_COMMAND_ACCOUNT_CREATE, Console::Yes },
            { "read", HandleRead, rbac::RBAC_PERM_COMMAND_ACCOUNT_CREATE, Console::Yes },
        };
        static ChatCommandTable root = { { "tbprobe", probe } };
        return root;
    }
};
}

void RegisterProbe()
{
    if (!sConfigMgr->GetBoolDefault("TortoiseBots.Ext.Probe", false))
        return;
    addon::SetTap(&Tap);
    legacy::SetTap(&Tap);
    new tortoisebots_ext_probe();
    new tortoisebots_ext_probe_tick();
}
}

#endif
