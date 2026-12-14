#include "host/ext/TbExt.h"

#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1

#include "host/ext/TbExtLegacyPure.h"
#include "host/ext/TbExtSelf.h"

#include "host/TbAddonChannel.h"
#include "host/TbText.h"
#include "host/player/TbPlayerCmd.h"

#include "TbBotMgr.h"

#include "Common.h"
#include "Config.h"
#include "GameTime.h"
#include "Log.h"
#include "ObjectAccessor.h"
#include "Opcodes.h"
#include "Player.h"
#include "ScriptMgr.h"
#include "Spell.h"
#include "WorldPacket.h"
#include "WorldSession.h"

#include <atomic>
#include <mutex>

namespace TortoiseBots::ext
{
namespace self
{
namespace
{
bool s_selfControl = false;
bool s_lazyKey = false;

std::unordered_map<ObjectGuid, State> s_states;

// Manual input arrives on the thread that runs the session's packet, so this small part of the state has a lock of its own.
struct Input
{
    ObjectGuid ownCast;
    uint32 manualAt = 0;       // the last manual cast, item or cancel
    uint32 cancelAuraAt = 0;   // the last buff the player clicked off
    ObjectGuid stopSwing;      // the enemy the player ended the auto attack on
};
std::mutex s_inputLock;
std::unordered_map<ObjectGuid, Input> s_input;
std::atomic<uint32> s_watched{ 0 };

constexpr uint32 kTickMs = 250;
constexpr uint32 kManualHoldMs = 1500;
constexpr uint32 kChoiceHoldMs = 60000;

Input InputOf(ObjectGuid const& guid)
{
    std::lock_guard<std::mutex> lock(s_inputLock);
    auto const it = s_input.find(guid);
    return it == s_input.end() ? Input{} : it->second;
}

void Watch(ObjectGuid const& guid)
{
    std::lock_guard<std::mutex> lock(s_inputLock);
    s_input.try_emplace(guid);
    s_watched = uint32(s_input.size());
}

void Unwatch(ObjectGuid const& guid)
{
    std::lock_guard<std::mutex> lock(s_inputLock);
    s_input.erase(guid);
    s_watched = uint32(s_input.size());
}

// Reads the packet's opcode only; the core's handler runs right after this.
void NoteInput(WorldSession* session, uint32 opcode)
{
    if (!s_watched.load(std::memory_order_relaxed) || !session)
        return;
    bool cast = false;
    switch (opcode)
    {
        case CMSG_CAST_SPELL:
        case CMSG_USE_ITEM:
            cast = true;
            break;
        case CMSG_CANCEL_CAST:
        case CMSG_CANCEL_CHANNELLING:
        case CMSG_CANCEL_AUTO_REPEAT_SPELL:
            break;
        case CMSG_ATTACK_STOP:
        case CMSG_CANCEL_AURA:
            break;
        default:
            return;
    }
    Player* player = session->GetPlayer();
    if (!player || !player->IsInWorld())
        return;
    ObjectGuid own;
    {
        std::lock_guard<std::mutex> lock(s_inputLock);
        auto const it = s_input.find(player->GetGUID());
        if (it == s_input.end())
            return;
        if (opcode == CMSG_ATTACK_STOP)
        {
            if (Unit const* victim = player->GetVictim())
                it->second.stopSwing = victim->GetGUID();
            return;
        }
        if (opcode == CMSG_CANCEL_AURA)
        {
            it->second.cancelAuraAt = Now();
            return;
        }
        it->second.manualAt = Now();
        own = it->second.ownCast;
        it->second.ownCast.Clear();
    }
    // A cast of the assistance makes way for the manual one; a cast the player started is the core's to judge.
    if (!cast || own.IsEmpty())
        return;
    for (CurrentSpellTypes slot : { CURRENT_GENERIC_SPELL, CURRENT_CHANNELED_SPELL })
        if (Spell* spell = player->GetCurrentSpell(slot); spell && spell->m_castId == own)
            player->InterruptSpell(slot, false);
}

void Reply(Player* player, std::string_view request, std::string_view kind, std::string const& body)
{
    std::string line = "TBM:SELF|";
    line.append(request).append("|").append(kind).append("|").append(addon::Safe(body));
    addon::Send(player, line);
}

char const* ErrorText(std::string const& code, bool de)
{
    struct Text { std::string_view code; char const* en; char const* de; };
    static constexpr Text texts[] = {
        { "usage", "Incomplete command. .bot self help lists the commands.",
            "Unvollst\xC3\xA4ndiger Befehl. .bot self help zeigt die Befehle." },
        { "unknown command", "Unknown command. .bot self help lists the commands.",
            "Unbekannter Befehl. .bot self help zeigt die Befehle." },
        { "unknown feature", "Unknown feature or value; nothing was changed.",
            "Unbekannte Funktion oder falscher Wert; nichts wurde ge\xC3\xA4ndert." },
        { "unknown mode", "Unknown mode.", "Unbekannter Modus." },
        { "unknown role", "Unknown role.", "Unbekannte Rolle." },
        { "role not possible for your class", "Your class cannot play this role.", "Eure Klasse kann diese Rolle nicht spielen." },
        { "pull-unavailable", "Pull needs running assistance and a selected hostile creature in melee range, alone and outside instances.",
            "Pull braucht eine laufende Kampfhilfe und ein gew\xC3\xA4hltes feindliches Wesen in Nahkampfreichweite, allein und au\xC3\x9F" "erhalb von Instanzen." },
        { "profile-name", "Profile names have 1-24 characters of a-z, 0-9, _ and -; \"none\" is reserved.",
            "Profilnamen haben 1-24 Zeichen aus a-z, 0-9, _ und -; \"none\" ist reserviert." },
        { "profiles-unavailable", "Profile storage is unavailable on this server.", "Der Profilspeicher ist auf diesem Server nicht verf\xC3\xBCgbar." },
        { "profile-missing", "There is no profile of that name.", "Es gibt kein Profil mit diesem Namen." },
        { "profile-incompatible", "That profile does not fit your class.", "Dieses Profil passt nicht zu Eurer Klasse." },
        { "profile-limit", "You can keep up to eight profiles.", "Ihr k\xC3\xB6nnt bis zu acht Profile speichern." },
        { "profile-busy", "Please wait a moment before the next profile change.", "Bitte wartet kurz vor der n\xC3\xA4""chsten Profil\xC3\xA4nderung." },
        { "profile-save-failed", "The profile could not be saved.", "Das Profil konnte nicht gespeichert werden." },
        { "profile-delete-failed", "The profile could not be deleted.", "Das Profil konnte nicht gel\xC3\xB6scht werden." },
    };
    for (Text const& text : texts)
        if (text.code == code)
            return de ? text.de : text.en;
    return code.c_str();
}

void SayHelp(Player* player)
{
    static constexpr std::pair<char const*, char const*> lines[] = {
        { ".bot self on [role] | off | reset | status | status raid",
            ".bot self on [Rolle] | off | reset | status | status raid" },
        { ".bot self <feature> on|off, .bot self set <feature> on|off ..., .bot self only <features>",
            ".bot self <Funktion> on|off, .bot self set <Funktion> on|off ..., .bot self only <Funktionen>" },
        { ".bot self role auto|tank|healer|dps, mode auto|combat|raid|custom, preset solo|dungeon|raid, plan on|off",
            ".bot self role auto|tank|healer|dps, mode auto|combat|raid|custom, preset solo|dungeon|raid, plan on|off" },
        { ".bot self profile list | save <name> | load <name> | delete <name>",
            ".bot self profile list | save <Name> | load <Name> | delete <Name>" },
        { ".bot lazy [auto|tank|heal|dps]: one step of your rotation per key press",
            ".bot lazy [auto|tank|heal|dps]: ein Schritt Eurer Rotation pro Tastendruck" },
    };
    bool const de = German(player);
    for (auto const& [en, german] : lines)
        player::Say(player, de ? german : en);
    std::string features = de ? "Funktionen:" : "Features:";
    for (FeatureInfo const& f : kFeatures)
        features.append(" ").append(f.key).append(f.optIn ? "*" : "");
    player::Say(player, features);
    player::Say(player, de ? "* = einzeln einzuschalten, nur f\xC3\xBCr diese Sitzung." : "* = switched on one by one, for this session only.");
}

void SayState(Player* player, State const& state)
{
    bool const de = German(player);
    char const* text = state.set.attached ? (de ? "Kampfhilfe an. " : "Assistance on. ") : (de ? "Kampfhilfe aus. " : "Assistance off. ");
    // The number in chat holds the 31 features every panel knows; a panel that reads a larger one would switch all of them on.
    Settings shown = state.set;
    shown.features &= legacy::kKnownFeatures;
    player::Say(player, text + StateBody(shown) + (state.set.features & kTrinkets ? " trinkets=on" : " trinkets=off"));
}

void SayProfileAnswer(Player* player, std::string const&, std::string_view kind, std::string const& body)
{
    State const* state = Find(player->GetGUID());
    if (kind == "state" && state)
        SayState(player, *state);
    else if (kind == "profiles")
        player::Say(player, "Self-bot profiles: " + body);
    else
        player::Say(player, ErrorText(body, German(player)));
}

void PanelProfileAnswer(Player* player, std::string const& request, std::string_view kind, std::string const& body)
{
    Reply(player, request, kind, body);
}

// Applies one command and does what it orders; the caller words the answer.
Outcome Execute(Player* player, State& state, std::string_view command)
{
    bool const ran = state.set.attached;
    Settings const before = state.set;
    Outcome out = Apply(state.set, command, player->GetClass());
    if (out.answer == Answer::Error)
        return out;
    if (out.pull && !PullOnce(player))
    {
        state.set = before;
        return Fail("pull-unavailable");
    }
    if (ran != state.set.attached)
    {
        if (state.set.attached)
        {
            state.nextTick = 0;
            state.stillSince = 0;
            state.form = uint8(player->GetShapeshiftForm());
            state.formHoldUntil = 0;
            Watch(player->GetGUID());
        }
        else
            Unwatch(player->GetGUID());
    }
    if (!state.set.plan || !state.set.attached)
        state.plan = PlanView{};
    return out;
}

bool Usable(Player* player)
{
    return player && player->GetSession() && !player->GetSession()->IsBot() && BotMgr::Instance().Enabled();
}

void HandlePanel(Player* player, std::string_view args)
{
    std::size_t const space = args.find(' ');
    std::string const request(args.substr(0, space));
    uint32 number = 0;
    if (request.size() > 9 || !ParseNumber(request, number) || !Usable(player))
        return;
    if (!s_selfControl)
    {
        Reply(player, request, "error", German(player) ? "Die Kampfhilfe ist auf diesem Server abgeschaltet." : "Assistance is switched off on this server.");
        return;
    }
    State& state = s_states[player->GetGUID()];
    Outcome const out = Execute(player, state, space == std::string_view::npos ? "status" : args.substr(space + 1));
    switch (out.answer)
    {
        case Answer::State:
            Reply(player, request, "state", StateBody(state.set));
            break;
        case Answer::Group:
            Reply(player, request, "group", GroupBody(state.set, ViewGroup(player, state)));
            break;
        case Answer::Help:
            SayHelp(player);
            Reply(player, request, "state", StateBody(state.set));
            break;
        case Answer::Profile:
            RunProfile(player, state, out, request, &PanelProfileAnswer);
            break;
        case Answer::Error:
            // Codes the panel translates go as they are, the others as a sentence.
            Reply(player, request, "error", out.error.starts_with("profile") || out.error == "pull-unavailable"
                ? out.error : ErrorText(out.error, German(player)));
            break;
    }
}

void Forget(ObjectGuid const& guid)
{
    s_states.erase(guid);
    Unwatch(guid);
}

void Tick(uint32 now)
{
    if (!s_watched.load(std::memory_order_relaxed))
        return;
    for (auto& [guid, state] : s_states)
    {
        if (!state.set.attached || int32(now - state.nextTick) < 0)
            continue;
        state.nextTick = now + kTickMs;
        Player* player = ObjectAccessor::FindPlayer(guid);
        if (!player || player->IsBeingTeleported() || !player->GetSession() || player->GetSession()->isLogingOut())
            continue;
        if (player->isMoving() || player->IsFalling())
            state.stillSince = 0;
        else if (!state.stillSince)
            state.stillSince = now;
        if (!player->IsInCombat())
            state.combatSince = 0;
        else if (!state.combatSince)
            state.combatSince = now;
        if (uint8 const form = uint8(player->GetShapeshiftForm()); form != state.form)
        {
            if (!state.ownForm)
                state.formHoldUntil = now + kChoiceHoldMs;
            state.form = form;
            state.ownForm = false;
        }
        RefreshPlan(player, state);
        Input const input = InputOf(guid);
        if (input.manualAt && now - input.manualAt < kManualHoldMs)
        {
            state.ownShoot = false;
            continue;
        }
        if (input.cancelAuraAt && now - input.cancelAuraAt < kChoiceHoldMs)
            state.nextBuff = input.cancelAuraAt + kChoiceHoldMs;
        // An ended swing stays ended on that enemy until the player attacks it again or the fight is over.
        state.noSwing = input.stopSwing;
        if (!input.stopSwing.IsEmpty() && (!player->IsInCombat() || (player->GetVictim() && player->GetVictim()->GetGUID() == input.stopSwing)))
        {
            std::lock_guard<std::mutex> lock(s_inputLock);
            if (auto const it = s_input.find(guid); it != s_input.end())
                it->second.stopSwing.Clear();
        }
        Step(player, state, state.set, false);
    }
}

class tortoisebots_ext_self_world : public WorldScript
{
public:
    tortoisebots_ext_self_world() : WorldScript("tortoisebots_ext_self_world") { }

    void OnUpdate(uint32 /*diff*/) override
    {
        PollProfiles();
        Tick(Now());
    }
};

class tortoisebots_ext_self_player : public PlayerScript
{
public:
    tortoisebots_ext_self_player() : PlayerScript("tortoisebots_ext_self_player") { }

    void OnLogout(Player* player) override
    {
        if (!s_states.empty())
            Forget(player->GetGUID());
    }
};

class tortoisebots_ext_self_input : public ServerScript
{
public:
    tortoisebots_ext_self_input() : ServerScript("tortoisebots_ext_self_input") { }

    void OnPacketReceive(WorldSession* session, WorldPacket& packet) override
    {
        NoteInput(session, packet.GetOpcode());
    }
};
}

bool SelfEnabled()
{
    return s_selfControl;
}

uint32 Now()
{
    return std::max<uint32>(1, GameTime::GetGameTimeMS());
}

State* Find(ObjectGuid const& guid)
{
    auto const it = s_states.find(guid);
    return it == s_states.end() ? nullptr : &it->second;
}

State const* Attached(Player const* player)
{
    State const* state = player ? Find(player->GetGUID()) : nullptr;
    return state && state->set.attached ? state : nullptr;
}

std::string RunPanel(Player* player, std::string_view command, Settings& now, std::string& text)
{
    if (!Usable(player) || !s_selfControl)
    {
        now = Settings{};
        text = German(player) ? "Die Kampfhilfe ist auf diesem Server abgeschaltet." : "Assistance is switched off on this server.";
        return "off";
    }
    State& state = s_states[player->GetGUID()];
    Outcome const out = Execute(player, state, command);
    now = state.set;
    if (out.answer == Answer::Error)
    {
        text = ErrorText(out.error, German(player));
        return out.error;
    }
    return {};
}

bool German(Player const* player)
{
    return tbtext::LocaleOf(player) == LOCALE_deDE;
}

void NoteOwnCast(Player* player)
{
    ObjectGuid cast;
    for (CurrentSpellTypes slot : { CURRENT_GENERIC_SPELL, CURRENT_CHANNELED_SPELL })
        if (Spell const* spell = player->GetCurrentSpell(slot))
            cast = spell->m_castId;
    std::lock_guard<std::mutex> lock(s_inputLock);
    if (auto const it = s_input.find(player->GetGUID()); it != s_input.end())
        it->second.ownCast = cast;
}
}

bool HandleSelfCommand(Player* player, std::string_view verb, std::string_view args)
{
    using namespace self;
    if (verb != "self" && verb != "lazy")
        return false;
    if (!Usable(player))
        return true;
    bool const de = German(player);
    if (verb == "lazy")
    {
        if (!s_lazyKey)
        {
            player::Say(player, de ? "Lazy Key ist auf diesem Server abgeschaltet." : "Lazy Key is switched off on this server.");
            return true;
        }
        std::vector<std::string> const words = Words(args);
        Settings set;
        if (words.size() > 1 || !ParseLazyRole(words.empty() ? std::string_view{} : std::string_view(words[0]), set.role))
        {
            player::Say(player, ".bot lazy [auto|tank|heal|dps]");
            return true;
        }
        if (!RoleAllowed(player->GetClass(), set.role))
        {
            player::Say(player, ErrorText("role not possible for your class", de));
            return true;
        }
        State& state = s_states[player->GetGUID()];
        if (!player->IsInCombat())
            state.combatSince = 0;
        else if (!state.combatSince)
            state.combatSince = Now();
        Step(player, state, set, true);
        return true;
    }
    if (!s_selfControl)
    {
        player::Say(player, de ? "Die Kampfhilfe ist auf diesem Server abgeschaltet." : "Assistance is switched off on this server.");
        return true;
    }
    State& state = s_states[player->GetGUID()];
    Outcome const out = Execute(player, state, args);
    switch (out.answer)
    {
        case Answer::State:
            SayState(player, state);
            break;
        case Answer::Group:
            player::Say(player, GroupBody(state.set, ViewGroup(player, state)));
            break;
        case Answer::Help:
            SayHelp(player);
            break;
        case Answer::Profile:
            RunProfile(player, state, out, {}, &SayProfileAnswer);
            break;
        case Answer::Error:
            player::Say(player, ErrorText(out.error, de));
            break;
    }
    return true;
}

void RegisterSelf()
{
    addon::RegisterVerb("selfpanel", &self::HandlePanel);
    new self::tortoisebots_ext_self_world();
    new self::tortoisebots_ext_self_player();
    new self::tortoisebots_ext_self_input();
}

void LoadSelfConfig()
{
    using namespace self;
    s_selfControl = sConfigMgr->GetBoolDefault("TortoiseBots.Player.SelfControl", false);
    s_lazyKey = sConfigMgr->GetBoolDefault("TortoiseBots.Player.LazyKey", false);
    if (!s_selfControl)
        for (auto& [guid, state] : s_states)
            if (state.set.attached)
            {
                state.set.attached = false;
                state.set.DropSession();
                state.plan = PlanView{};
                Unwatch(guid);
            }
    ProbeProfiles();
}
}

#else

namespace TortoiseBots::ext
{
// Without the engine the module has no assistance: the words stay unknown to the dispatcher.
bool HandleSelfCommand(Player*, std::string_view, std::string_view)
{
    return false;
}
}

#endif
