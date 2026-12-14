// The raid plan of the assistance: it reads the group and the creatures that already fight the character, and writes a PlanView
// the rotation obeys. It never touches a selection and never looks for creatures outside the character's own fight.
#include "host/ext/TbExt.h"

#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1

#include "host/ext/TbExtSelf.h"

#include "ai/playerbot/BossTacticsMgr.h"

#include "CombatManager.h"
#include "Creature.h"
#include "Group.h"
#include "LFG.h"
#include "Map.h"
#include "ObjectAccessor.h"
#include "Player.h"
#include "ThreatManager.h"

#include <algorithm>

namespace TortoiseBots::ext::self
{
namespace
{
constexpr uint32 kPlanMs = 500;

bool PlanApplies(Player const* player)
{
    return player->GetGroup() && player->GetMap()->IsDungeon();
}

std::vector<Player*> Members(Player const* player)
{
    std::vector<Player*> out;
    if (Group const* group = player->GetGroup())
        for (GroupReference const& ref : group->GetMembers())
            if (Player* member = ref.GetSource(); member && member->IsInWorld() && member->GetMap() == player->GetMap())
                out.push_back(member);
    // The reference list has no promised order; the guid gives every member of the group the same one.
    std::sort(out.begin(), out.end(), [](Player const* a, Player const* b)
    {
        return std::make_pair(a->GetSubGroup(), a->GetGUID().GetCounter()) < std::make_pair(b->GetSubGroup(), b->GetGUID().GetCounter());
    });
    return out;
}

int EnemiesOn(Player const* member)
{
    int count = 0;
    for (auto const& [guid, ref] : member->GetCombatManager().GetPvECombatRefs())
        if (ref->GetOther(member)->GetVictim() == member)
            ++count;
    return count;
}

Player* MainTank(std::vector<Player*> const& members, Group const* group)
{
    Player* first = nullptr;
    for (Player* member : members)
    {
        if (!member->IsAlive())
            continue;
        if (group->GetMemberFlags(member->GetGUID()) & MEMBER_FLAG_MAINTANK)
            return member;
        if (!first && IsTankMember(member))
            first = member;
    }
    return first;
}

void PlanHealing(Player* player, State& state, std::vector<Player*> const& members, bool patchwerk)
{
    Group const* group = player->GetGroup();
    std::vector<std::uint64_t> healers;
    std::vector<PlanTank> tanks;
    std::uint8_t groups = 0;
    Player const* main = MainTank(members, group);
    for (Player* member : members)
    {
        if (!member->IsAlive())
            continue;
        groups |= std::uint8_t(1u << (member->GetSubGroup() & 7));
        if (State const* other = Attached(member); other && other->set.plan && (other->set.features & kHeal) && RoleOf(member, other) == Role::Healer)
            healers.push_back(member->GetGUID().GetCounter());
        else if (member == main || IsTankMember(member))
            tanks.push_back({ member->GetGUID().GetCounter(), member == main, EnemiesOn(member) });
    }
    HealPlan const plan = patchwerk ? HealPlan::Patchwerk : group->isRaidGroup() ? HealPlan::Raid : HealPlan::Party;
    for (HealDuty const& duty : Distribute(healers, tanks, groups, plan))
        if (duty.healer == player->GetGUID().GetCounter())
        {
            state.plan.duty = duty;
            state.plan.focus = GroupsWord(duty.groups);
            for (Player const* member : members)
                if (duty.tank && member->GetGUID().GetCounter() == duty.tank)
                    state.plan.focus = member->GetName();
        }
}

struct Foe
{
    Unit* unit = nullptr;
    uint32 entry = 0;
};

int CountOf(std::vector<Foe> const& foes, uint32 entry)
{
    return int(std::count_if(foes.begin(), foes.end(), [entry](Foe const& foe) { return foe.entry == entry; }));
}

// The highest threat of a tank the creature does not attack.
double OffTankThreat(Unit* boss, std::vector<Player*> const& members)
{
    double highest = 0.0;
    for (Player* member : members)
        if (member->IsAlive() && boss->GetVictim() != member && IsTankMember(member))
            highest = std::max(highest, double(boss->GetThreatManager().GetThreat(member)));
    return highest;
}

void PlanFight(Player* player, State& state, std::vector<Player*> const& members)
{
    PlanView& plan = state.plan;
    uint32 const map = player->GetMapId();
    Role const role = RoleOf(player, &state);
    std::vector<Foe> foes;
    for (auto const& [guid, ref] : player->GetCombatManager().GetPvECombatRefs())
        if (Creature* creature = ref->GetOther(player)->ToCreature(); creature && creature->IsAlive() && !creature->IsInEvadeMode())
            foes.push_back({ creature, creature->GetEntry() });
    bool patchwerk = false;
    bool soak = false;
    int best = 256;
    uint32 bestEntry = 0;
    auto prefer = [&](uint32 entry, int priority, uint32 neededAura)
    {
        if (priority >= best || role == Role::Healer || (neededAura && !player->HasAura(neededAura)))
            return;
        Unit* pick = nullptr;
        for (Foe const& foe : foes)
            if (foe.entry == entry && !foe.unit->HasBreakableByDamageCrowdControlAura()
                && (!pick || std::make_pair(foe.unit->GetHealth(), foe.unit->GetGUID()) < std::make_pair(pick->GetHealth(), pick->GetGUID())))
                pick = foe.unit;
        if (!pick)
            return;
        best = priority;
        bestEntry = entry;
        plan.priority = pick->GetGUID();
    };
    auto spare = [&](uint32 entry)
    {
        for (Foe const& foe : foes)
            if (foe.entry == entry)
                plan.spare.push_back(foe.unit->GetGUID());
    };

    uint32 const now = Now();
    for (Foe const& foe : foes)
    {
        patchwerk = patchwerk || foe.entry == kPatchwerk;
        for (ExtraRule const& rule : kExtraRules)
        {
            if (rule.map != map || rule.boss != foe.entry)
                continue;
            switch (rule.kind)
            {
                case RuleKind::KillFirst: prefer(rule.target, rule.priority, 0); break;
                case RuleKind::KeepAura: plan.keepAuras.push_back(rule.spell); break;
                case RuleKind::CleanseNow: plan.cleanseNow.push_back(rule.spell); break;
                case RuleKind::LeaveAlone:
                    if (role == Role::Dps)
                        spare(rule.target);
                    break;
                case RuleKind::Freeze: plan.freeze = plan.freeze || player->HasAura(rule.spell); break;
                case RuleKind::HoldMelee:
                case RuleKind::HoldSpell:
                    for (Foe const& other : foes)
                        if (other.unit->HasAura(rule.spell))
                            (rule.kind == RuleKind::HoldMelee ? plan.noMelee : plan.noSpell).push_back(other.unit->GetGUID());
                    break;
            }
        }
        std::vector<ai::BossTacticRow> const* rows = ai::GetBossTactics().Rows(map, foe.entry);
        if (!rows)
            continue;
        for (ai::BossTacticRow const& row : *rows)
        {
            if (!ai::RowGateOpen(row, true, int(foe.unit->GetHealthPct()), row.botAura && player->HasAura(row.botAura)))
                continue;
            switch (row.kind)
            {
                case ai::BossTacticKind::KillFirst:
                    if (row.targetEntry && row.targetEntry != foe.entry)
                        prefer(row.targetEntry, row.priority, row.botAura);
                    break;
                case ai::BossTacticKind::DispelPriority:
                    // `clear` waits for a spot the plan cannot see: those auras stay for the player.
                    (row.mode == ai::TacticMode::Now || row.mode == ai::TacticMode::Default ? plan.cleanseNow : plan.keepAuras).push_back(row.spellId);
                    break;
                case ai::BossTacticKind::FreezeOnAura:
                    plan.freeze = plan.freeze || player->HasAura(row.spellId);
                    break;
                case ai::BossTacticKind::HoldKill:
                    if (role == Role::Dps && CountOf(foes, row.targetEntry) > int(row.priority))
                        plan.spare.push_back(foe.unit->GetGUID());
                    break;
                case ai::BossTacticKind::GateHold:
                    if (role == Role::Dps && foe.unit->GetHealthPct() <= row.param && CountOf(foes, row.targetEntry) > int(row.priority))
                        plan.spare.push_back(foe.unit->GetGUID());
                    break;
                case ai::BossTacticKind::NeedsAura:
                    if (!player->HasAura(row.spellId))
                        spare(row.targetEntry);
                    break;
                case ai::BossTacticKind::TankIgnore:
                    if (role == Role::Tank)
                        spare(row.targetEntry);
                    break;
                case ai::BossTacticKind::DpsHoldAfter:
                    if (role == Role::Dps && row.mode == ai::TacticMode::Engage && state.combatSince
                        && now - state.combatSince < uint32(row.param * 1000.0f))
                        plan.spare.push_back(foe.unit->GetGUID());
                    break;
                case ai::BossTacticKind::ThreatSuccessor:
                    if (role == Role::Dps
                        && ThreatHold(foe.unit->GetThreatManager().GetThreat(player), OffTankThreat(foe.unit, members)))
                        plan.spare.push_back(foe.unit->GetGUID());
                    break;
                case ai::BossTacticKind::RangedOnly:
                    plan.noStep = true;
                    break;
                case ai::BossTacticKind::Behind:
                    if (role != Role::Tank && foe.unit->GetVictim() != player && foe.unit->isInFront(player) && player->IsWithinDist(foe.unit, row.param))
                        plan.noStep = true;
                    break;
                case ai::BossTacticKind::TankPost:
                    soak = soak || (foe.entry == kPatchwerk && role == Role::Tank && foe.unit->GetVictim() != player);
                    break;
                default:
                    break;
            }
        }
    }

    PlanHealing(player, state, members, patchwerk);
    Unit const* selected = player->GetSelectedUnit();
    bool const held = selected && (std::find(plan.spare.begin(), plan.spare.end(), selected->GetGUID()) != plan.spare.end()
        || std::find(plan.noMelee.begin(), plan.noMelee.end(), selected->GetGUID()) != plan.noMelee.end()
        || std::find(plan.noSpell.begin(), plan.noSpell.end(), selected->GetGUID()) != plan.noSpell.end());
    plan.rule = plan.freeze ? "freeze" : held ? "hold" : plan.noStep ? "front" : soak ? "soak" : bestEntry ? std::to_string(bestEntry) : "";
}
}

bool IsTankMember(Player* member)
{
    Group const* group = member->GetGroup();
    if (group && ((group->GetMemberFlags(member->GetGUID()) & MEMBER_FLAG_MAINTANK)
        || (group->GetLfgRoles(member->GetGUID()) & lfg::PLAYER_ROLE_TANK)))
        return true;
    return RoleOf(member, Attached(member)) == Role::Tank;
}

void RefreshPlan(Player* player, State& state)
{
    if (!state.set.plan || !PlanApplies(player))
    {
        if (state.plan.active)
            state.plan = PlanView{};
        return;
    }
    uint32 const now = Now();
    if (state.plan.active && now - state.plan.at < kPlanMs)
        return;
    state.plan = PlanView{};
    state.plan.active = true;
    state.plan.at = now;
    PlanFight(player, state, Members(player));
}

bool SharesKicks(Settings const& set)
{
    return set.mode == Mode::Raid || set.plan;
}

ObjectGuid KickLeadOf(Player* player, Unit* target)
{
    std::vector<Kicker> kickers;
    std::vector<Player*> const members = Members(player);
    for (Player* member : members)
    {
        State* other = Find(member->GetGUID());
        Kicker kicker{ member->GetGUID().GetCounter(), false };
        if (other && other->set.attached && SharesKicks(other->set)
            && (Effective(other->set.features) & (kCombat | kInterrupt)) == (kCombat | kInterrupt) && member->GetTarget() == target->GetGUID())
        {
            RefreshBook(member, *other);
            kicker.ready = ReadyInterrupt(member, *other, target) != nullptr;
        }
        kickers.push_back(kicker);
    }
    std::uint64_t const lead = KickLead(kickers);
    for (Player* member : members)
        if (lead && member->GetGUID().GetCounter() == lead)
            return member->GetGUID();
    return ObjectGuid::Empty;
}

GroupView ViewGroup(Player* player, State& state)
{
    GroupView view;
    Group const* group = player->GetGroup();
    if (!group)
        return view;
    view.group = group->isRaidGroup() ? "raid" : "party";
    view.members = int(group->GetMembersCount());
    view.subgroup = player->GetSubGroup() + 1;
    for (Group::MemberSlot const& slot : group->GetMemberSlots())
    {
        if (slot.flags & MEMBER_FLAG_MAINTANK)
            view.mainTank = slot.name;
        if (slot.flags & MEMBER_FLAG_MAINASSIST)
            view.mainAssist = slot.name;
    }
    for (GroupReference const& ref : group->GetMembers())
        if (Player const* member = ref.GetSource())
        {
            ++view.online;
            ++(member->IsAlive() ? view.alive : view.dead);
        }
    if (!state.set.attached)
        return view;
    RefreshPlan(player, state);
    view.focus = state.plan.focus;
    view.rule = state.plan.rule;
    if (SharesKicks(state.set))
        if (Unit* target = player->GetSelectedUnit(); target && player->IsValidAttackTarget(target))
            if (Player const* lead = ObjectAccessor::FindPlayer(KickLeadOf(player, target)))
                view.kick = lead->GetName();
    return view;
}
}

#endif
