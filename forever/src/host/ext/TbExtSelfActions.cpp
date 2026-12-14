// The actions of the assistance a player confirms one by one for the session (short steps, facing, windows, potions, food), the
// single pull, and the trinkets. Each one is something the client could have asked for, and goes through the same check.
#include "host/ext/TbExt.h"

#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1

#include "host/ext/TbExtSelf.h"

#include "host/TbAutoFoodPure.h"

#include "Creature.h"
#include "DynamicObject.h"
#include "Item.h"
#include "ItemTemplate.h"
#include "LootPackets.h"
#include "Map.h"
#include "MotionMaster.h"
#include "Player.h"
#include "QuestPackets.h"
#include "SpellAuras.h"
#include "SpellDefines.h"
#include "SpellHistory.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "WorldSession.h"

#include <array>

namespace TortoiseBots::ext::self
{
namespace
{
constexpr uint32 kStepPoint = 0x7B5E1F;
constexpr float kMaxStep = 3.0f;

// Strongest first; the names are in forever/data/waterys/supplies-by-level.csv.
constexpr std::array<uint32, 6> kHealingPotions = { 13446, 3928, 1710, 929, 858, 118 };
constexpr std::array<uint32, 6> kManaPotions = { 13444, 13443, 6149, 3827, 3385, 2455 };

ItemEffectEntry const* UseEffect(Item const* item)
{
    for (ItemEffectEntry const* effect : item->GetEffects())
        if (effect->TriggerType == ITEM_SPELLTRIGGER_ON_USE && effect->SpellID > 0)
            return effect;
    return nullptr;
}

bool UseItem(Player* player, Item* item)
{
    ItemEffectEntry const* effect = item ? UseEffect(item) : nullptr;
    if (!effect || player->CanUseItem(item) != EQUIP_ERR_OK || item->IsInTrade())
        return false;
    SpellInfo const* info = sSpellMgr->GetSpellInfo(uint32(effect->SpellID), DIFFICULTY_NONE);
    if (!info || player->GetSpellHistory()->HasCooldown(info, item->GetEntry()) || player->GetSpellHistory()->HasGlobalCooldown(info))
        return false;
    SpellCastTargets targets;
    targets.SetUnitTarget(player);
    player->CastItemUseSpell(item, info->Id, targets, ObjectGuid::Empty, { 0, 0, 0 });
    return true;
}

template <class Entries>
bool UseFirst(Player* player, Entries const& entries)
{
    for (uint32 entry : entries)
        if (Item* item = entry ? player->GetItemByEntry(entry) : nullptr; item && UseItem(player, item))
            return true;
    return false;
}

bool DrinkPotion(Player* player)
{
    if (player->GetHealthPct() < 25.0f && UseFirst(player, kHealingPotions))
        return true;
    return player->GetMaxPower(POWER_MANA) > 0 && player->GetPowerPct(POWER_MANA) < 12.0f && UseFirst(player, kManaPotions);
}

bool Recover(Player* player)
{
    if (player->GetHealthPct() < 50.0f && !player->HasAuraType(SPELL_AURA_MOD_REGEN))
        for (auto tier = autofood::kRationTiers.rbegin(); tier != autofood::kRationTiers.rend(); ++tier)
            if (UseFirst(player, tier->foodIds))
                return true;
    if (player->GetMaxPower(POWER_MANA) > 0 && player->GetPowerPct(POWER_MANA) < 40.0f && !player->HasAuraType(SPELL_AURA_MOD_POWER_REGEN))
        for (auto tier = autofood::kRationTiers.rbegin(); tier != autofood::kRationTiers.rend(); ++tier)
            if (UseFirst(player, std::array<uint32, 1>{ tier->drinkId }))
                return true;
    return false;
}

bool WalkTo(Player* player, Position const& spot)
{
    // The way is short and straight: a wall, a ledge or a step up ends it before it starts.
    if (std::fabs(spot.GetPositionZ() - player->GetPositionZ()) > 1.5f
        || !player->IsWithinLOS(spot.GetPositionX(), spot.GetPositionY(), spot.GetPositionZ() + 1.0f))
        return false;
    player->GetMotionMaster()->MovePoint(kStepPoint, spot, true);
    return true;
}

// Out of a hostile ground effect the character stands in: the aura it puts on the character names the place, nothing is searched.
bool LeaveRing(Player* player)
{
    for (auto const& [id, application] : player->GetAppliedAuras())
    {
        Aura const* aura = application->GetBase();
        if (aura->GetType() != DYNOBJ_AURA_TYPE)
            continue;
        DynamicObject const* ring = aura->GetDynobjOwner();
        Unit const* caster = ring ? ring->GetCaster() : nullptr;
        if (!caster || !caster->IsHostileTo(player))
            continue;
        float const way = ring->GetRadius() - player->GetExactDist2d(ring) + 1.0f;
        if (way <= 0.0f || way > 5.0f + 1.0f)
            continue;
        float const angle = player->GetExactDist2d(ring) > 0.1f ? ring->GetAbsoluteAngle(player) : player->GetOrientation() + float(M_PI);
        Position spot = player->GetPosition();
        player->MovePositionToFirstCollision(spot, way, angle - player->GetOrientation());
        return WalkTo(player, spot);
    }
    return false;
}

bool StepCloser(Player* player, Unit* enemy)
{
    if (player->GetSelectedUnit() != enemy || player->IsWithinMeleeRange(enemy))
        return false;
    float const gap = player->GetExactDist2d(enemy) - player->GetMeleeRange(enemy) + 0.5f;
    if (gap <= 0.0f || gap > kMaxStep + 0.5f)
        return false;
    Position spot = player->GetPosition();
    player->MovePositionToFirstCollision(spot, std::min(gap, kMaxStep), player->GetAbsoluteAngle(enemy) - player->GetOrientation());
    return WalkTo(player, spot);
}

bool OpenWindow(Player* player, State& state, std::uint32_t features)
{
    Unit* selected = player->GetSelectedUnit();
    Creature* creature = selected ? selected->ToCreature() : nullptr;
    if (!creature)
    {
        state.window.Clear();
        return false;
    }
    // Once per selection: a window the player closed stays closed. A corpse counts anew, the creature was alive before.
    if (state.window == creature->GetGUID() || !player->IsWithinDist(creature, INTERACTION_DISTANCE))
        return false;
    if (creature->IsAlive())
    {
        if (!(features & kNpc) || !player->GetNPCIfCanInteractWith(creature->GetGUID(), UNIT_NPC_FLAG_QUESTGIVER, UNIT_NPC_FLAG_2_NONE))
            return false;
        state.window = creature->GetGUID();
        WorldPackets::Quest::QuestGiverHello packet{ WorldPacket(CMSG_QUEST_GIVER_HELLO) };
        packet.QuestGiverGUID = creature->GetGUID();
        player->GetSession()->HandleQuestgiverHelloOpcode(packet);
        return true;
    }
    if (!(features & kLoot) || !player->isAllowedToLoot(creature))
        return false;
    state.window = creature->GetGUID();
    WorldPackets::Loot::LootUnit packet{ WorldPacket(CMSG_LOOT_UNIT) };
    packet.Unit = creature->GetGUID();
    player->GetSession()->HandleLootOpcode(packet);
    return true;
}

bool IsMeleeNow(Player const* player)
{
    switch (player->GetClass())
    {
        case CLASS_WARRIOR:
        case CLASS_ROGUE:
        case CLASS_PALADIN:
            return true;
        case CLASS_DRUID:
            return player->GetPowerType() != POWER_MANA;
        case CLASS_SHAMAN:
            return player->GetVictim() != nullptr;
        default:
            return false;
    }
}

// A trinket that only strengthens its wearer: no summon, no damage, no cast time, no change of shape.
bool IsSelfBuff(SpellInfo const* info)
{
    if (info->CalcCastTime() > 0 || info->IsChanneled() || info->NeedsExplicitUnitTarget() || !info->IsPositive())
        return false;
    bool any = false;
    for (SpellEffectInfo const& effect : info->GetEffects())
    {
        if (!effect.IsEffect())
            continue;
        if (effect.Effect != SPELL_EFFECT_APPLY_AURA || effect.TargetA.GetTarget() != TARGET_UNIT_CASTER
            || effect.ApplyAuraName == SPELL_AURA_MOD_SHAPESHIFT || effect.ApplyAuraName == SPELL_AURA_MOUNTED
            || effect.ApplyAuraName == SPELL_AURA_TRANSFORM || effect.ApplyAuraName == SPELL_AURA_MOD_STEALTH
            || effect.ApplyAuraName == SPELL_AURA_MOD_INCREASE_SPEED)
            return false;
        any = true;
    }
    return any;
}
}

bool OptInActions(Player* player, State& state, std::uint32_t features, Unit* enemy)
{
    if (!(features & kOptIns))
        return false;
    uint32 const now = Now();
    bool const still = state.stillSince && now - state.stillSince >= 500 && !player->HasUnitState(UNIT_STATE_ROOT);
    if (player->IsInCombat())
    {
        if ((features & kAutoPotion) && int32(now - state.nextItem) >= 0)
        {
            state.nextItem = now + 1000;
            if (DrinkPotion(player))
                return true;
        }
        if (!still || int32(now - state.nextStep) < 0)
            return false;
        if ((features & kAvoidance) && LeaveRing(player))
        {
            state.nextStep = now + 1500;
            return true;
        }
        if (!enemy || state.plan.noStep)
            return false;
        if ((features & kMove) && IsMeleeNow(player) && StepCloser(player, enemy))
        {
            state.nextStep = now + 2000;
            return true;
        }
        if ((features & kFacing) && !player->isInFront(enemy, float(M_PI) * 0.75f))
        {
            state.nextStep = now + 1000;
            player->SetFacingToObject(enemy);
        }
        return false;
    }
    if (!state.stillSince || now - state.stillSince < 1000)
        return false;
    if ((features & (kNpc | kLoot)) && OpenWindow(player, state, features))
        return true;
    if ((features & kAutoRecovery) && int32(now - state.nextItem) >= 0)
    {
        state.nextItem = now + 2000;
        return Recover(player);
    }
    return false;
}

bool UseTrinkets(Player* player, State& state)
{
    uint32 const now = Now();
    if (!player->IsInCombat() || int32(now - state.nextTrinket) < 0)
        return false;
    state.nextTrinket = now + 1000;
    for (uint8 slot : { EQUIPMENT_SLOT_TRINKET1, EQUIPMENT_SLOT_TRINKET2 })
        if (Item* item = player->GetItemByPos(INVENTORY_SLOT_BAG_0, slot))
            if (ItemEffectEntry const* effect = UseEffect(item))
                if (SpellInfo const* info = sSpellMgr->GetSpellInfo(uint32(effect->SpellID), DIFFICULTY_NONE); info && IsSelfBuff(info)
                    && UseItem(player, item))
                    return true;
    return false;
}

bool PullOnce(Player* player)
{
    Unit* selected = player->GetSelectedUnit();
    Creature* creature = selected ? selected->ToCreature() : nullptr;
    if (!creature || player->GetGroup() || player->GetMap()->Instanceable() || !player->IsAlive() || player->isMoving() || player->IsMounted()
        || !player->IsStandState() || player->HasUnitState(UNIT_STATE_LOST_CONTROL) || player->IsNonMeleeSpellCast(false)
        || creature->IsControlledByPlayer() || !creature->IsAlive() || !creature->IsHostileTo(player) || !player->IsValidAttackTarget(creature)
        || !player->IsWithinMeleeRange(creature) || !player->isInFront(creature) || !player->IsWithinLOSInMap(creature))
        return false;
    return player->Attack(creature, true);
}
}

#endif
