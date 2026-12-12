#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1
#include "TbSelfText.h"
#include "TbSelfControl.h"
#include "TbSelfProfiles.h"
#include "TbSelfSupport.h"
#include "TbSelfActions.h"
#include "TbSelfRaid.h"
#include "host/TbAddonChannel.h"
#include "TbBotMgr.h"
#include "ObjectAccessor.h"
#include "Player.h"
#include "WorldSession.h"
#include <algorithm>
#include <chrono>
#include <sstream>
#include <unordered_map>

namespace TortoiseBots::self
{
std::string LazyKeyPress(Player* player, Unit* target, std::string const& role, Features const& options, raid::Duty duty);
std::string LazyLockPress(Player* player, Unit* target, Features const& options);

namespace
{
bool lazyEnabled = false;
bool continuousEnabled = false;
std::unordered_map<ObjectGuid, Settings> sessions;
constexpr uint32 Interval = 500;
uint32 remaining = Interval;

bool Available(Player* player)
{
    return player && player->GetSession() && !player->GetSession()->isLogingOut() &&
        player->IsInWorld() && !player->IsBeingTeleported() && player->IsAlive() &&
        !player->IsInFlight() && !player->IsMounted() && !player->GetVehicle() && !player->IsCharmed() &&
        !BotMgr::Instance().IsBot(player->GetGUID());
}

std::unordered_map<ObjectGuid, std::chrono::steady_clock::time_point> profileDeadline;
std::unordered_map<ObjectGuid, ActionState> actions;

// Use stable group order, not unordered session iteration. The next interrupter
// takes over if the first is busy, on cooldown or cannot reach the same target.
Player* InterruptLead(Group* group, Unit* target)
{
    if (!group || !target)
        return nullptr;
    for (auto const& slot : group->GetMemberSlots())
    {
        auto it = sessions.find(slot.guid);
        if (it == sessions.end() || !it->second.active || !it->second.features.interrupt || !it->second.features.combat)
            continue;
        Player* member = ObjectAccessor::FindPlayer(slot.guid);
        if (!Available(member) || member->GetSelectedUnit() != target || !member->IsInCombatWith(target) ||
            member->IsNonMeleeSpellCast(false, false, true) || !member->IsWithinLOSInMap(target) ||
            !member->HasInArc(3.14f, target) || (!it->second.features.engage && member->GetVictim() != target))
            continue;
        CastContext api(member);
        if ((member->GetClass() == CLASS_MAGE && member->GetDistance(target) <= 25 && api.Ready(LazyKey::Id::Counterspell)) ||
            (member->GetClass() == CLASS_ROGUE && member->IsWithinMeleeRange(target) && api.Ready(LazyKey::Id::Kick)) ||
            (member->GetClass() == CLASS_SHAMAN && member->GetDistance(target) <= 18 && api.Ready(LazyKey::Id::EarthShock)))
            return member;
    }
    return nullptr;
}

std::string Press(Player* player, Unit* target, std::string const& role, Features const& options = {}, raid::Duty duty = {})
{
    return player->GetClass() == CLASS_WARLOCK ? LazyLockPress(player, target, options) : LazyKeyPress(player, target, role, options, duty);
}

std::string GroupLine(Player* player, Settings const& state)
{
    Group* group = player->GetGroup();
    unsigned online = 0, alive = 0;
    std::string tank = "-", assist = "-";
    if (group)
        for (auto const& slot : group->GetMemberSlots())
        {
            if (slot.flags & MEMBER_FLAG_MAINTANK)
                tank = slot.name;
            if (slot.flags & MEMBER_FLAG_MAINASSIST)
                assist = slot.name;
            if (auto* member = ObjectAccessor::FindPlayer(slot.guid))
            {
                ++online;
                if (member->IsAlive())
                    ++alive;
            }
        }
    Player* lead = InterruptLead(group, player->GetSelectedUnit());
    auto plan = raid::Evaluate(player, state, sessions, AssistTarget(player, state));
    std::string line = std::string("group=") + (!group ? "none" : group->isRaidGroup() ? "raid" : "party") +
        " members=" + std::to_string(group ? group->GetMemberSlots().size() : 0) +
        " online=" + std::to_string(online) + " alive=" + std::to_string(alive) + " dead=" + std::to_string(online - alive) +
        " subgroup=" + (group ? std::to_string(1u + group->GetMemberGroup(player->GetGUID())) : "-") +
        " mode=" + state.mode + " role=" + state.role + " plan=" + (state.plan ? "1" : "0") +
        " focus=" + plan.focus + " rule=" + plan.rule;
    for (auto const& field : { " maintank=" + tank, " mainassist=" + assist,
                               " kick=" + (lead ? std::string(lead->GetName()) : "-") })
        if (line.size() + field.size() <= 225)
            line += field;
    return line;
}

struct Reply
{
    std::string kind;
    std::string line;
};

Reply Run(Player* player, std::string args, bool panel)
{
    if (!continuousEnabled)
        return {"error", messages::Reply(player, messages::Disabled, {".bot self"})};
    std::replace(args.begin(), args.end(), ',', ' ');
    std::istringstream input(args);
    std::string verb, arg, name, extra;
    input >> verb;
    if (verb == "help" && !panel)
    {
        std::string help = ".bot self on [role] | off | reset | status [general|combat|tank|healer|dps|raid]\n"
            ".bot self role auto|tank|healer|dps | mode auto|combat|raid|custom | preset solo|dungeon|raid | plan on|off\n"
            ".bot self profile list | profile save|load|delete <name>\n"
            ".bot self set <feature> on|off [...] | only <feature> [...]";
        unsigned count = 0;
        for (Switch const& feature : Switches)
            help += (count++ % 8 == 0 ? "\n" : " ") + std::string(feature.name);
        for (Switch const& feature : ExtraSwitches)
            help += (count++ % 8 == 0 ? "\n" : " ") + std::string(feature.name);
        return {"help", help};
    }
    ObjectGuid const guid = player->GetGUID();
    auto it = sessions.find(guid);
    Settings state = it == sessions.end() ? Settings{} : it->second;
    if (verb == "profile")
    {
        input >> arg >> name;
        if (input >> extra)
            return {"error", "profile-syntax"};
        auto now = std::chrono::steady_clock::now();
        auto& next = profileDeadline[guid];
        if (now < next)
            return {"error", "profile-busy"};
        next = now + std::chrono::milliseconds(400);
        std::string names;
        std::string error = ProfileCommand(state, player->GetClass(), player->GetSession()->GetBattlenetAccountId(), arg, name, names);
        if (!error.empty())
            return {"error", error};
        if (arg != "load")
            return {"profiles", names};
        CancelStep(player);
        sessions[guid] = state;
    }
    else if (verb.empty() || verb == "status")
    {
        input >> arg;
        if (input >> extra)
            return {"error", "status-syntax"};
        if (arg == "raid" || arg == "group")
            return {"group", GroupLine(player, state)};
        if (!arg.empty() && arg != "general" && arg != "combat" && arg != "tank" && arg != "healer" && arg != "dps")
            return {"error", messages::Reply(player, messages::Unknown, {".bot self status"})};
    }
    else
    {
        if (!Edit(state, player->GetClass(), verb, input))
            return {"error", messages::Reply(player, messages::Usage, {".bot self on [role] | off | status [raid] | reset | role | mode | profile | set <feature> on|off | only <features>"})};
        if (state.active && !Available(player))
            return {"error", messages::Reply(player, messages::Unavailable)};
        if (state.features.pull)
        {
            // A pull is a single explicit action, never an armed switch for the next target.
            Unit* enemy = player->GetSelectedUnit();
            if (!state.active || !state.features.combat || !CanAct(player) || player->IsInCombat() || player->GetGroup() ||
                player->GetMap()->IsDungeon() || player->IsNonMeleeSpellCast(false) || !enemy || !enemy->ToCreature() ||
                enemy->IsInCombat() || enemy->GetCharmerOrOwnerPlayerOrPlayerItself() || !enemy->IsAlive() ||
                !player->IsValidAttackTarget(enemy) || !player->IsHostileTo(enemy) || !player->IsWithinMeleeRange(enemy) ||
                !player->IsWithinLOSInMap(enemy) || !player->HasInArc(3.14f, enemy) || !player->Attack(enemy, true))
                return {"error", "pull-unavailable"};
            state.features.pull = false;
        }
        if (!state.active || !state.features.move)
            CancelStep(player);
        if (verb == "reset")
            sessions.erase(guid);
        else
            sessions[guid] = state;
    }
    std::string line = StateLine(state);
    if (!panel)
    {
        line = messages::Reply(player, messages::Status,
            {messages::Reply(player, state.active ? messages::On : messages::Off), state.role}) + " " + line;
        if (verb == "status")
        {
            unsigned count = 0;
            for (Switch const& feature : Switches)
            {
                if (!arg.empty() && arg != feature.group)
                    continue;
                line += (count++ % 8 == 0 ? "\n" : " ") + std::string(feature.name) + (state.features.*feature.field ? "=on" : "=off");
            }
            for (Switch const& feature : ExtraSwitches)
                if (arg.empty() || arg == feature.group)
                    line += (count++ % 8 == 0 ? "\n" : " ") + std::string(feature.name) + (state.features.*feature.field ? "=on" : "=off");
        }
    }
    return {"state", line};
}

void HandlePanel(Player* player, std::string_view args)
{
    auto pos = args.find(' ');
    if (pos == std::string_view::npos || !pos || pos > 9 || args.substr(0, pos).find_first_not_of("0123456789") != std::string_view::npos)
        return;
    auto reply = Run(player, std::string(args.substr(pos + 1)), true);
    addon::Send(player, "TBM:SELF|" + std::string(args.substr(0, pos)) + "|" + reply.kind + "|" + addon::Safe(reply.line));
}
}

void Configure(bool lazy, bool continuous)
{
    lazyEnabled = lazy;
    continuousEnabled = continuous;
    if (continuous)
        addon::RegisterVerb("selfpanel", &HandlePanel);
    else
    {
        for (auto const& entry : actions)
            if (auto* player = ObjectAccessor::FindPlayer(entry.first))
                CancelStep(player);
        actions.clear();
        sessions.clear();
        profileDeadline.clear();
    }
}

std::string Command(Player* player, bool lazy, std::string_view args)
{
    if (!lazy)
    {
        auto reply = Run(player, std::string(args), false);
        if (reply.kind == "profiles")
            return "Self-bot profiles: " + reply.line;
        return reply.line;
    }
    if (!lazyEnabled)
        return messages::Reply(player, messages::Disabled, {".bot lazy"});
    std::istringstream input{std::string(args)};
    std::string role, extra;
    input >> role >> extra;
    if (role.empty())
        role = "auto";
    if (!extra.empty() || !CanPlay(player->GetClass(), role))
        return messages::Reply(player, messages::LazyUsage, {".bot lazy [auto|tank|healer|dps]"});
    if (!Available(player) || player->IsNonMeleeSpellCast(false, false, true))
        return {};
    return Press(player, player->GetSelectedUnit(), role);
}

void Forget(Player* player)
{
    CancelStep(player);
    actions.erase(player->GetGUID());
    sessions.erase(player->GetGUID());
    profileDeadline.erase(player->GetGUID());
}

void Update(std::uint32_t diff)
{
    if (sessions.empty() || !BotMgr::Instance().Enabled())
        return;
    if (remaining > diff)
    {
        remaining -= diff;
        return;
    }
    remaining = Interval;
    for (auto const& [guid, state] : sessions)
    {
        if (!state.active)
            continue;
        Player* player = ObjectAccessor::FindPlayer(guid);
        if (!Available(player) || player->IsNonMeleeSpellCast(false, false, true))
            continue;
        auto f = state.features;
        auto& current = actions[guid];
        if (!player->IsInCombat())
        {
            if (CanAct(player) && (OpenSelected(player, player->GetSelectedUnit(), f, current) || UseSupplies(player, f, current)))
                continue;
            if (f.resurrect)
                ResurrectSelected(player);
            if (f.autobuff && !player->GetSelectedUnit() && !player->isMoving() && !player->HasStealthAura())
                MaintainBuffs(player);
            continue;
        }
        Unit* selected = player->GetSelectedUnit();
        bool const hostile = selected && player->IsValidAttackTarget(selected);
        if (!MayAssist(true, false, hostile, hostile && player->IsInCombatWith(selected)))
            continue;
        Unit* target = AssistTarget(player, state);
        auto plan = raid::Evaluate(player, state, sessions, target);
        if (plan.freeze)
        {
            CancelStep(player);
            continue;
        }
        if (plan.priority)
        {
            f.aoe = false;
            if (plan.maySwitch && !plan.hold)
                target = plan.priority;
        }
        if (plan.hold)
        {
            target = nullptr;
            f.combat = f.aoe = false;
        }
        if (plan.stay || plan.hold)
        {
            CancelStep(player);
            f.move = false;
        }
        if (CanAct(player))
        {
            if (UseSupplies(player, f, current) || CombatStep(player, target, f, current))
                continue;
            if (f.facing && target && !player->HasInArc(1.57f, target))
                player->SetFacingToObject(target);
        }
        if (target && f.interrupt && (state.mode == "raid" || state.plan) && target->IsNonMeleeSpellCast(false, false, true))
        {
            auto* cast = target->GetCurrentSpell(CURRENT_GENERIC_SPELL);
            if (auto* lead = InterruptLead(player->GetGroup(), target); lead && lead != player && cast && cast->GetTimer() > 700)
                f.interrupt = false;
        }
        if (RemoveDebuff(player, f, plan.protectedAuras))
            continue;
        if (f.combat || f.heal || f.autobuff || f.autodefense)
            Press(player, target, state.role, f, plan.duty);
    }
}
}
#endif
