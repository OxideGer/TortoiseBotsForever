#include "host/ext/TbExt.h"

#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1

#include "host/ext/TbExtCreator.h"
#include "host/ext/TbExtLegacy.h"
#include "host/ext/TbExtSelf.h"

#include "host/TbEngineBrain.h"
#include "host/player/TbPlayerCmd.h"

#include "TbBotMgr.h"

#include "Chat.h"
#include "GameTime.h"
#include "Group.h"
#include "ObjectAccessor.h"
#include "Player.h"
#include "RBAC.h"
#include "ScriptMgr.h"
#include "WorldSession.h"

#include <mutex>
#include <unordered_map>

namespace TortoiseBots::ext
{
namespace legacy
{
namespace
{
constexpr std::size_t kMaxWaiting = 48;     // of one player between two ticks
constexpr std::size_t kMaxPerTick = 200;
constexpr std::string_view kOrderPrefix = "FBOTS";

struct Message
{
    ObjectGuid from;
    bool order = false;
    std::string text;
};

std::mutex s_lock;
std::vector<Message> s_waiting;
std::unordered_map<ObjectGuid, std::size_t> s_count;

// World thread only.
std::map<std::string, Handler, std::less<>> s_handlers;
struct Link
{
    bool system = false;     // answers go as system lines: this client does not show add-on whispers to itself
    std::uint32_t pushSeq = 0x80000000u;
    Assembler box;
};
std::unordered_map<ObjectGuid, Link> s_links;
void (*s_tap)(Player* to, std::string_view line) = nullptr;

bool ModuleUp()
{
    return BotMgr::Instance().Enabled() && engine::Built();
}

void Enqueue(Player* player, std::string const& prefix, std::string const& text)
{
    bool const order = prefix == kOrderPrefix;
    if ((!order && prefix != kPrefix) || !player || !player->GetSession() || player->GetSession()->IsBot() || text.size() > 512)
        return;
    std::lock_guard<std::mutex> lock(s_lock);
    if (std::size_t& count = s_count[player->GetGUID()]; count < kMaxWaiting)
    {
        ++count;
        s_waiting.push_back({ player->GetGUID(), order, text });
    }
}

void SendFrames(Player* player, std::uint32_t seq, std::string_view type, Fields const& fields)
{
    if (!player || !player->GetSession())
        return;
    if (s_tap)
        s_tap(player, std::string(type) + "|" + Join(fields));
    bool const system = s_links[player->GetGUID()].system;
    for (std::string const& frame : Frames(seq, type, Join(fields)))
    {
        if (system)
            ChatHandler(player->GetSession()).SendSysMessage(std::string(kSystemMark) + frame);
        else
            player->WhisperAddon(frame, std::string(kPrefix), false, player);
    }
}

void HandleText(Player* player, std::string const& text)
{
    Frame frame;
    std::string type, body;
    if (!ParseFrame(text, frame) || !s_links[player->GetGUID()].box.Add(frame, GameTime::GetGameTimeMS(), type, body))
        return;
    if (auto const it = s_handlers.find(type); it != s_handlers.end())
        it->second(player, frame.seq, Split(body));
}

void Drain()
{
    std::vector<Message> now;
    {
        std::lock_guard<std::mutex> lock(s_lock);
        if (s_waiting.empty())
            return;
        if (s_waiting.size() <= kMaxPerTick)
        {
            now.swap(s_waiting);
            s_count.clear();
        }
        else
        {
            now.assign(s_waiting.begin(), s_waiting.begin() + kMaxPerTick);
            s_waiting.erase(s_waiting.begin(), s_waiting.begin() + kMaxPerTick);
            s_count.clear();
            for (Message const& message : s_waiting)
                ++s_count[message.from];
        }
    }
    if (!ModuleUp())
        return;
    for (Message const& message : now)
    {
        Player* player = ObjectAccessor::FindConnectedPlayer(message.from);
        if (!player || !player->GetSession())
            continue;
        if (message.order)
            HandleOrder(player, message.text);
        else
            HandleText(player, message.text);
    }
}

class tortoisebots_ext_legacy_player : public PlayerScript
{
public:
    tortoisebots_ext_legacy_player() : PlayerScript("tortoisebots_ext_legacy_player") { }

    void OnAddonMessageSent(Player* player, uint32 /*type*/, std::string const& prefix, std::string const& text, Player* receiver) override
    {
        if (player && receiver == player)
            Enqueue(player, prefix, text);
    }

    void OnAddonMessageSent(Player* player, uint32 /*type*/, std::string const& prefix, std::string const& text, Group* group) override
    {
        if (group)
            Enqueue(player, prefix, text);
    }

    void OnLogout(Player* player) override
    {
        s_links.erase(player->GetGUID());
    }
};

class tortoisebots_ext_legacy_world : public WorldScript
{
public:
    tortoisebots_ext_legacy_world() : WorldScript("tortoisebots_ext_legacy_world") { }

    void OnUpdate(uint32 /*diff*/) override { Drain(); }
};

// PING|<time>|addon|sys: the panel tries both links and keeps the one whose PONG it sees.
void Ping(Player* player, std::uint32_t seq, Fields const& fields)
{
    s_links[player->GetGUID()].system = fields.size() > 1 && fields[1] == "sys";
    Answer(player, seq, "PONG", { fields[0] });
}

// SELF|status, on[|<mask>], off, set|<mask>, mode|<word>, role|<word>. A refusal is pushed, and the state follows in any case: the
// panel has drawn its click already and takes the truth from the answer.
void Self(Player* player, std::uint32_t seq, Fields const& fields)
{
    std::string const& verb = fields[0];
    std::string const value = fields.size() > 1 ? fields[1] : std::string();
    self::Settings now;
    std::string text;
    std::string error = self::RunPanel(player, "status", now, text);
    if (error.empty() && (verb == "set" || verb == "on") && !value.empty())
    {
        std::uint32_t mask = 0;
        if (!self::ParseNumber(value, mask))
            error = self::RunPanel(player, "set " + value, now, text);
        else if (std::uint32_t const changed = ChangedFeatures(mask, now.features))
        {
            // Named switches, not `set <mask>`: a click here may be meant for one of the features a mask leaves alone. The pull is
            // one action and goes only when it was the one thing clicked.
            std::string command = "set";
            for (self::FeatureInfo const& f : self::kFeatures)
                if ((changed & f.bit) && (f.bit != self::kPull || changed == self::kPull))
                    command.append(" ").append(f.key).append(mask & f.bit ? " on" : " off");
            if (command.size() > 3)
                error = self::RunPanel(player, command, now, text);
        }
    }
    if (error.empty() && (verb == "on" || verb == "off"))
        error = self::RunPanel(player, verb, now, text);
    else if (error.empty() && (verb == "mode" || verb == "role"))
        error = self::RunPanel(player, verb + " " + value, now, text);
    if (!error.empty())
    {
        bool const named = error != "off" && (verb == "mode" || verb == "role");
        Push(player, "warn", player->GetGUID().ToString(), named ? "self_" + verb : "self_failed", named ? value : text);
    }
    now.features &= kKnownFeatures;
    Fields state;
    std::string const body = self::StateBody(now);
    for (std::string const& word : self::Words(body))
        state.push_back(word);
    Answer(player, seq, "SELF_RESP", state);
}
}

bool Feed(Player* player, std::string_view type, std::string_view body)
{
    auto const it = s_handlers.find(type);
    if (it == s_handlers.end())
        return false;
    it->second(player, 1, Split(body));
    return true;
}

void SetTap(void (*tap)(Player* to, std::string_view line))
{
    s_tap = tap;
}

void Register(std::string_view type, Handler handler)
{
    s_handlers[std::string(type)] = handler;
}

void Answer(Player* player, std::uint32_t seq, std::string_view type, Fields const& fields)
{
    SendFrames(player, seq, type, fields);
}

void Push(Player* player, std::string_view severity, std::string const& guid, std::string_view event, std::string_view detail)
{
    if (!player)
        return;
    std::uint32_t& seq = s_links[player->GetGUID()].pushSeq;
    SendFrames(player, seq, "EVENT_PUSH", { std::string(severity), guid, std::string(event), std::string(detail) });
    seq = 0x80000000u | ((seq + 1) & 0x7FFFFFFFu);
}

std::vector<std::string> RunBotLine(Player* player, std::string_view rest)
{
    std::vector<std::string> lines;
    player::SetReplySink(&lines);
    player::Dispatch(player, rest);
    player::SetReplySink(nullptr);
    return lines;
}

bool HandleCommand(Player* player, std::string_view command)
{
    auto const word = [&command]() -> std::string
    {
        while (!command.empty() && command.front() == ' ')
            command.remove_prefix(1);
        std::size_t const end = std::min(command.find(' '), command.size());
        std::string out(command.substr(0, end));
        command.remove_prefix(end);
        while (!command.empty() && command.front() == ' ')
            command.remove_prefix(1);
        for (char& c : out)
            if (c >= 'A' && c <= 'Z')
                c = char(c + 32);
        return out;
    };
    if (word() != "playerbot" || !player || !player->GetSession() || !ModuleUp())
        return false;
    std::string const verb = word();
    if (verb == "self" || verb == "lazy")
        return player::Dispatch(player, verb + " " + std::string(command));
    GmWord const* row = FindGmWord(verb);
    if (!row || !player->GetSession()->HasPermission(rbac::RBAC_PERM_COMMAND_GM))
        return false;
    // The core still asks for the permission of the command behind the word.
    if (!row->line.empty())
        return ChatHandler(player->GetSession()).ParseCommands("." + std::string(row->line));
    HandleGmWord(player, verb, command);
    return true;
}
}

void RegisterLegacy()
{
    legacy::Register("PING", &legacy::Ping);
    legacy::Register("SELF", &legacy::Self);
    new legacy::tortoisebots_ext_legacy_player();
    new legacy::tortoisebots_ext_legacy_world();
    legacy::AddGmScripts();
    legacy::AddOrderScripts();
    legacy::AddWindowScripts();
    legacy::AddTeamScripts();
    legacy::AddFinderScripts();
    legacy::AddBotPages();
    legacy::AddTacticScripts();
    creator::AddLegacyPages();
}
}

#else

#include "host/ext/TbExtLegacy.h"

namespace TortoiseBots::ext::legacy
{
bool HandleCommand(Player*, std::string_view)
{
    return false;
}
}

#endif
