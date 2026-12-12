#pragma once

#include "TbSelfCast.h"
#include "TbSelfControlPure.h"
#include "Combat/LazyKey.h"
#include "Group.h"
#include "Player.h"

namespace TortoiseBots::self
{
// A deliberately short list of self-only maintenance casts. No automatic pet
// summons, shapeshifts, group pulls, items or combat spells outside combat.
inline void MaintainBuffs(Player* player)
{
    using namespace LazyKey::Id;
    struct Buff { uint8 cls; uint32 spell; };
    static constexpr Buff buffs[] = {
        {CLASS_WARRIOR, BattleShout}, {CLASS_HUNTER, TrueshotAura}, {CLASS_PRIEST, PowerWordFortitude},
        {CLASS_PRIEST, InnerFire}, {CLASS_MAGE, ArcaneIntellect}, {CLASS_DRUID, MarkOfTheWild}
    };
    CastContext api(player);
    for (auto const& buff : buffs)
    {
        if (buff.cls != player->GetClass() || !api.Ready(buff.spell))
            continue;
        bool up = false;
        for (uint32 rank : Ranks(buff.spell))
            if (player->HasAura(rank))
                up = true;
        if (!up && api.cast_spell(buff.spell, player->GetGUID()) == Result::Ok)
            return;
    }
}

// Resurrection is opt-in per target: select a dead party member while standing still.
// Never consume a battle resurrection, a reagent or an item on the player's behalf.
inline void ResurrectSelected(Player* player)
{
    Unit* target = player->GetSelectedUnit();
    Player* member = target ? target->ToPlayer() : nullptr;
    if (!member || member->IsAlive() || member->IsResurrectRequested() || !player->GetGroup() ||
        player->GetGroup() != member->GetGroup() || player->isMoving() ||
        !player->IsWithinDistInMap(member, 30.0f) || !player->IsWithinLOSInMap(member))
        return;
    uint32 const spell = player->GetClass() == CLASS_PRIEST ? 2006 : player->GetClass() == CLASS_PALADIN ? 7328 :
        player->GetClass() == CLASS_SHAMAN ? 2008 : 0;
    CastContext api(player);
    if (spell && api.Ready(spell))
        player->CastSpell(member, api.highest_known_rank(spell), TRIGGERED_NONE);
}

inline bool RemoveDebuff(Player* player, Features const& f, std::vector<uint32> const& protectedAuras)
{
    if (!f.dispel && !f.cleanse)
        return false;
    struct Cure { uint8 cls; uint32 spell; uint32 type; };
    static constexpr Cure cures[] = {
        {CLASS_PRIEST, 527, DISPEL_MAGIC}, {CLASS_PRIEST, 528, DISPEL_DISEASE},
        {CLASS_PALADIN, 4987, DISPEL_MAGIC}, {CLASS_PALADIN, 1152, DISPEL_POISON},
        {CLASS_PALADIN, 1152, DISPEL_DISEASE}, {CLASS_SHAMAN, 526, DISPEL_POISON},
        {CLASS_SHAMAN, 2870, DISPEL_DISEASE}, {CLASS_MAGE, 475, DISPEL_CURSE},
        {CLASS_DRUID, 2782, DISPEL_CURSE}, {CLASS_DRUID, 8946, DISPEL_POISON}
    };
    CastContext api(player);
    Group* group = player->GetGroup();
    for (auto const& cure : cures)
    {
        if (player->GetClass() != cure.cls || !(cure.type == DISPEL_MAGIC ? f.dispel : f.cleanse) ||
            !api.Ready(cure.spell))
            continue;
        auto cast = [&](Player const* member)
        {
            if (!member || !member->IsAlive() || !player->IsWithinDistInMap(member, 30.0f) ||
                !player->IsValidAssistTarget(member) || !player->IsWithinLOSInMap(member))
                return false;
            // Multi-effect cures can remove more than their initiating debuff.
            for (auto aura : protectedAuras)
                if (member->HasAura(aura))
                    return false;
            DispelChargesList debuffs;
            member->GetDispellableAuraList(player, 1u << cure.type, debuffs);
            return !debuffs.empty() && api.cast_spell(cure.spell, member->GetGUID()) == Result::Ok;
        };
        if (cast(player))
            return true;
        if (group)
            for (GroupReference const& ref : group->GetMembers())
                if (ref.GetSource() != player && cast(ref.GetSource()))
                    return true;
    }
    return false;
}

// Only assist in fights the player has already joined. Do not replace a manual selection.
inline Unit* AssistTarget(Player* player, Settings const& state)
{
    auto const& f = state.features;
    auto engaged = [player](Unit* unit)
    {
        return unit && unit->IsAlive() && player->IsValidAttackTarget(unit) && player->IsInCombatWith(unit);
    };
    if (!f.combat)
        return nullptr;
    if (Unit* selected = player->GetSelectedUnit())
        return engaged(selected) && (f.engage || selected == player->GetVictim()) ? selected : nullptr;
    if (!f.targeting)
        return nullptr;
    Group* group = player->GetGroup();
    if (f.aggro && f.engage && group &&
        (state.role == "tank" || (state.role == "auto" && (group->GetMemberFlags(player->GetGUID()) & MEMBER_FLAG_MAINTANK))))
        for (GroupReference const& ref : group->GetMembers())
        {
            Player const* member = ref.GetSource();
            if (!member || member == player || !player->IsWithinDistInMap(member, 30.0f))
                continue;
            for (Unit* attacker : member->getAttackers())
                if (engaged(attacker) && player->IsWithinDistInMap(attacker, 5.0f))
                    return attacker;
        }
    if (engaged(player->GetVictim()))
        return player->GetVictim();
    if (f.engage)
        for (Unit* attacker : player->getAttackers())
            if (engaged(attacker))
                return attacker;
    return nullptr;
}
}
