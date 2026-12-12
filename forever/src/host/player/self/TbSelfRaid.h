#pragma once

#include "TbSelfRaidPure.h"
#include "TbSelfControlPure.h"
#include "Combat/LazyKey.h"
#include "CombatManager.h"
#include "Group.h"
#include "LFG.h"
#include "Map.h"
#include "Player.h"
#include "ObjectAccessor.h"
#include "Spell.h"
#include "SpellInfo.h"
#include "ThreatManager.h"
#include "playerbot/BossTacticsMgr.h"
#include <unordered_map>

namespace TortoiseBots::self
{
LazyKey::Role ResolveRole(Player* player, std::string const& role);

namespace raid
{
struct Plan
{
    Duty duty;
    std::string focus = "-";
    std::string rule = "-";
    std::vector<uint32> protectedAuras;
    Unit* priority = nullptr;
    bool freeze = false;
    bool hold = false;
    bool stay = false;
    bool maySwitch = false;
};

inline Plan Evaluate(Player* player, Settings const& state, std::unordered_map<ObjectGuid, Settings> const& sessions,
                     Unit* target)
{
    Plan plan;
    Group* group = player->GetGroup();
    if (!state.plan || !state.active || !group || !player->GetMap()->IsDungeon() || player->InBattleground())
        return plan;

    // Only units already in this character's PvE combat. No grid scan, new pull, or replacement of a selection.
    std::vector<Unit*> enemies;
    bool soak = false;
    for (auto const& ref : player->GetCombatManager().GetPvECombatRefs())
    {
        Unit* unit = ref.second->GetOther(player);
        if (!unit || !unit->ToCreature() || !unit->IsAlive() || unit->GetCharmerOrOwnerPlayerOrPlayerItself() ||
            !player->IsWithinDistInMap(unit, 100.f))
            continue;
        enemies.push_back(unit);
        if (player->GetMapId() == 533 && unit->GetEntry() == 16028)
            soak = true; // Patchwerk
    }

    std::vector<Player*> tanks;
    unsigned groups = 0, index = 40, healers = 0;
    for (auto const& slot : group->GetMemberSlots())
    {
        Player* member = ObjectAccessor::FindPlayer(slot.guid);
        if (!member || !member->IsAlive() || member->GetMap() != player->GetMap())
            continue;
        if (slot.group < 8)
            groups |= 1u << slot.group;
        auto it = sessions.find(slot.guid);
        bool const active = it != sessions.end() && it->second.active;
        bool const main = (slot.flags & MEMBER_FLAG_MAINTANK) != 0;
        auto role = active ? ResolveRole(member, it->second.role) : LazyKey::Role::Dps;
        if (main || role == LazyKey::Role::Tank || (!active && (group->GetLfgRoles(slot.guid) & lfg::PLAYER_ROLE_TANK)))
        {
            if (main)
                tanks.insert(tanks.begin(), member);
            else
                tanks.push_back(member);
        }
        else if (active && it->second.plan && role == LazyKey::Role::Heal && it->second.features.heal &&
                 (it->second.features.healgroup || it->second.features.healraid))
        {
            if (member == player)
                index = healers;
            ++healers;
        }
    }
    if (tanks.size() > 2 && !soak)
        std::stable_partition(tanks.begin() + 1, tanks.end(), [](Player* p) { return !p->getAttackers().empty(); });
    std::vector<std::uint64_t> ids;
    for (Player* tank : tanks)
        ids.push_back(tank->GetGUID().GetCounter());
    plan.duty = Assign(ids, index, healers, groups, group->isRaidGroup(), soak);
    for (Player* tank : tanks)
        if (tank->GetGUID().GetCounter() == plan.duty.focus)
            plan.focus = tank->GetName();
    if (plan.duty.groups)
    {
        plan.focus = "G";
        for (unsigned g = 0; g < 8; ++g)
            if (plan.duty.groups & (1u << g))
                plan.focus += std::to_string(g + 1);
    }
    bool const tank = std::find(tanks.begin(), tanks.end(), player) != tanks.end();
    bool const healer = ResolveRole(player, state.role) == LazyKey::Role::Heal;
    auto const& f = state.features;
    plan.maySwitch = MaySwitch(player->GetSelectedUnit() != nullptr, f.targeting, f.engage, f.combat, tank, healer);
    if (soak)
        plan.rule = "soak";
    unsigned best = 256;
    bool const molten = player->GetMapId() == 409;
    if (molten)
        plan.protectedAuras.push_back(19496); // Garr's Magma Shackles
    auto shielded = [&](Unit* enemy)
    {
        if (!molten || tank || !enemy)
            return false;
        auto cls = player->GetClass();
        bool const melee = cls == CLASS_WARRIOR || cls == CLASS_ROGUE || cls == CLASS_PALADIN ||
            (cls == CLASS_SHAMAN && player->HasActiveSpell(LazyKey::Id::Stormstrike)) ||
            (cls == CLASS_DRUID && player->GetShapeshiftForm() == FORM_CAT_FORM);
        return ShieldHold(enemy->GetEntry(), melee, !melee && cls != CLASS_HUNTER,
            enemy->HasAura(20619), enemy->HasAura(21075));
    };
    auto consider = [&](Unit* enemy, unsigned priority)
    {
        if (priority >= 256 || tank || healer || !player->IsValidAttackTarget(enemy) ||
            !player->IsWithinLOSInMap(enemy) || enemy->HasBreakableByDamageCrowdControlAura() || shielded(enemy))
            return;
        if (priority < best || (priority == best && plan.priority && enemy->GetGUID() < plan.priority->GetGUID()))
        {
            best = priority;
            plan.priority = enemy;
        }
    };
    using Kind = ai::BossTacticKind;
    for (Unit* boss : enemies)
    {
        if (molten)
            consider(boss, MoltenPriority(boss->GetEntry()));
        auto const* rows = ai::GetBossTactics().Rows(player->GetMapId(), boss->GetEntry());
        if (!rows)
            continue;
        for (auto const& row : *rows)
        {
            if (boss->GetHealthPct() < row.hpMin || boss->GetHealthPct() > row.hpMax ||
                (row.botAura && !player->HasAura(row.botAura)))
                continue;
            uint32 const entry = row.targetEntry ? row.targetEntry : boss->GetEntry();
            if (row.kind == Kind::FreezeOnAura && row.spellId && player->HasAura(row.spellId))
                plan.freeze = true;
            if (row.kind == Kind::DispelPriority && row.mode == ai::TacticMode::Never && row.spellId)
                plan.protectedAuras.push_back(row.spellId);
            if (row.kind == Kind::KillFirst && !tank && !healer)
                for (auto* enemy : enemies)
                    if (enemy->GetEntry() == entry)
                        consider(enemy, row.priority);
            if (row.kind == Kind::AvoidCast && !tank && player->GetDistance(boss) <= row.param)
                if (auto* cast = boss->GetCurrentSpell(CURRENT_GENERIC_SPELL); cast && cast->GetSpellInfo()->Id == row.spellId)
                    plan.stay = true;
            if (!target || target->GetEntry() != entry)
                continue;
            if (row.kind == Kind::NeedsAura && row.spellId && !player->HasAura(row.spellId))
                plan.hold = true;
            if (row.kind == Kind::TankIgnore && tank)
                plan.hold = true;
            if (row.kind == Kind::Behind && !tank && player->GetDistance(boss) <= row.param && boss->isInFront(player))
                plan.stay = true;
            if (row.kind == Kind::ThreatSuccessor && soak && !tank && !healer && boss == target)
            {
                float successor = 0;
                for (auto* other : tanks)
                    if (other != boss->GetVictim())
                        successor = std::max(successor, boss->GetThreatManager().GetThreat(other));
                if (ThreatHold(boss->GetThreatManager().GetThreat(player), successor))
                    plan.hold = true;
            }
        }
    }
    if (plan.priority)
        plan.rule = std::to_string(plan.priority->GetEntry());
    if (target && (target->HasBreakableByDamageCrowdControlAura() || shielded(target)))
        plan.hold = true;
    if (plan.stay) plan.rule = "front";
    if (plan.hold) plan.rule = "hold";
    if (plan.freeze) plan.rule = "freeze";
    return plan;
}
}
}
