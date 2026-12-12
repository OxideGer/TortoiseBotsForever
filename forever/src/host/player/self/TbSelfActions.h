#pragma once

#include "TbSelfControlPure.h"
#include "host/TbAreaTriggers.h"
#include "Creature.h"
#include "Item.h"
#include "LootPackets.h"
#include "Map.h"
#include "MotionMaster.h"
#include "PathGenerator.h"
#include "Player.h"
#include "PointMovementGenerator.h"
#include "QuestPackets.h"
#include "SpellHistory.h"
#include "Spell.h"
#include "SpellInfo.h"
#include "DB2Stores.h"
#include "SpellMgr.h"
#include "SpellPackets.h"
#include "WorldSession.h"
#include <algorithm>
#include <chrono>
#include <cmath>

namespace TortoiseBots::self
{
struct ActionState
{
    ObjectGuid opened;
    std::chrono::steady_clock::time_point nextItem{}, nextStep{}, nextDialog{};
};

inline bool CanAct(Player* player)
{
    return !player->InBattleground() && !player->GetTradeData() && !player->HasStealthAura() &&
        !player->HasUnitState(UNIT_STATE_DIED) && !player->IsFalling() && !player->GetTransport() &&
        player->GetLootGUID().IsEmpty() && !player->isMoving() && player->CanFreeMove();
}

// Only open the selected target's native UI. Quest choices, rewards, loot and rolls stay with the player.
inline bool OpenSelected(Player* player, Unit* selected, Features const& f, ActionState& actions)
{
    if (!selected || selected->GetGUID() != actions.opened)
        actions.opened.Clear();
    if (!selected || !selected->ToCreature() || !actions.opened.IsEmpty() ||
        !player->IsWithinDistInMap(selected, 4.0f) || !player->IsWithinLOSInMap(selected))
        return false;
    auto now = std::chrono::steady_clock::now();
    if (now < actions.nextDialog)
        return false;
    if (f.loot && !selected->IsAlive() && selected->ToCreature()->GetLootForPlayer(player))
    {
        WorldPackets::Loot::LootUnit packet{WorldPacket(CMSG_LOOT_UNIT)};
        packet.Unit = actions.opened = selected->GetGUID();
        actions.nextDialog = now + std::chrono::seconds(2);
        player->GetSession()->HandleLootOpcode(packet);
        return true;
    }
    if (f.npc && selected->IsAlive() && player->GetNPCIfCanInteractWith(selected->GetGUID(), UNIT_NPC_FLAG_QUESTGIVER, UNIT_NPC_FLAG_2_NONE))
    {
        WorldPackets::Quest::QuestGiverHello packet{WorldPacket(CMSG_QUEST_GIVER_HELLO)};
        packet.QuestGiverGUID = actions.opened = selected->GetGUID();
        actions.nextDialog = now + std::chrono::seconds(2);
        player->GetSession()->HandleQuestgiverHelloOpcode(packet);
        return true;
    }
    return false;
}

// Only ordinary Classic consumables from carried bags. The normal session handler validates the use request.
inline bool UseSupplies(Player* player, Features const& f, ActionState& actions)
{
    auto now = std::chrono::steady_clock::now();
    if (now < actions.nextItem)
        return false;
    bool const combat = player->IsInCombat();
    bool const hp = player->GetHealthPct() < (combat ? 25.f : 50.f);
    bool const mana = player->GetMaxPower(POWER_MANA) && player->GetPowerPct(POWER_MANA) < (combat ? 12.f : 40.f);
    if ((!hp && !mana) || (combat ? !f.autopotion : !f.autorecovery || player->GetStandState() != UNIT_STAND_STATE_STAND))
        return false;
    actions.nextItem = now + std::chrono::seconds(3);
    static constexpr uint32 health[] = {13446, 3928, 1710, 929, 858, 118};
    static constexpr uint32 power[] = {13444, 13443, 6149, 3827, 3385, 2455};
    static constexpr uint32 food[] = {8950, 4601, 4544, 4542, 4541, 4540};
    static constexpr uint32 water[] = {8766, 1645, 1708, 1205, 1179, 159};
    auto const& items = combat ? (hp ? health : power) : (hp ? food : water);
    for (uint32 id : items)
    {
        Item* item = player->GetItemByEntry(id, ItemSearchLocation::Inventory);
        if (!item || item->IsInTrade() || player->CanUseItem(item) != EQUIP_ERR_OK)
            continue;
        for (auto const* effect : item->GetEffects())
        {
            if (!effect || effect->TriggerType != ITEM_SPELLTRIGGER_ON_USE)
                continue;
            auto info = sSpellMgr->GetSpellInfo(effect->SpellID, player->GetMap()->GetDifficultyID());
            if (!info || !player->GetSpellHistory()->IsReady(info, id) || player->GetSpellHistory()->HasGlobalCooldown(info))
                continue;
            WorldPackets::Spells::UseItem packet{WorldPacket(CMSG_USE_ITEM)};
            packet.PackSlot = item->GetBagSlot();
            packet.Slot = item->GetSlot();
            packet.CastItem = item->GetGUID();
            packet.Cast.SpellID = effect->SpellID;
            actions.nextItem = now + std::chrono::seconds(combat ? 120 : 30);
            player->GetSession()->HandleUseItemOpcode(packet);
            return true;
        }
    }
    return false;
}

inline constexpr uint32 StepId = 0x54425346;

inline void CancelStep(Player* player)
{
    auto* motion = player->GetMotionMaster();
    if (motion && motion->GetCurrentMovementGeneratorType() == POINT_MOTION_TYPE)
        if (auto* move = dynamic_cast<PointMovementGenerator*>(motion->GetCurrentMovementGenerator()); move && move->GetId() == StepId)
            motion->Remove(move);
}

// Short, path-checked ground steps only. Do not chase, teleport, cross water or replace another movement generator.
inline bool CombatStep(Player* player, Unit* target, Features const& f, ActionState& actions)
{
    if (!f.move || player->IsInWater() || !player->GetMotionMaster() ||
        player->GetMotionMaster()->GetCurrentMovementGeneratorType() != IDLE_MOTION_TYPE)
        return false;
    auto now = std::chrono::steady_clock::now();
    if (now < actions.nextStep)
        return false;
    actions.nextStep = now + std::chrono::seconds(1);
    std::vector<hazards::LiveAreaTrigger> rings;
    hazards::CollectAreaTriggers(player, 24.f, rings);
    float angle = 0, distance = 0;
    for (auto const& ring : rings)
    {
        if (!ring.caster || !player->IsHostileTo(ring.caster) || std::abs(ring.z - player->GetPositionZ()) > 3.f)
            continue;
        float depth = ring.radius - player->GetExactDist2d(ring.x, ring.y);
        if (f.avoidance && depth >= 0 && depth + 1.f > distance)
        {
            angle = player->GetRelativeAngle(ring.x, ring.y) + 3.14159265f;
            distance = depth + 1.f;
        }
    }
    if (!distance)
    {
        if (!target || target != player->GetSelectedUnit() || !target->ToCreature() || target->GetCharmerOrOwnerPlayerOrPlayerItself() ||
            player->IsWithinMeleeRange(target) || !player->IsWithinDistInMap(target, 7.f))
            return false;
        distance = std::min(3.f, player->GetDistance(target) - 1.f);
        angle = player->GetRelativeAngle(target);
    }
    if (distance < 0.5f || distance > 5.f)
        return false;
    Position end = player->GetPosition();
    player->MovePositionToFirstCollision(end, distance, angle);
    if (player->GetExactDist(end) > 5.5f || player->GetExactDist(end) < 0.4f ||
        std::abs(end.GetPositionZ() - player->GetPositionZ()) > 1.5f ||
        !player->IsWithinLOS(end.GetPositionX(), end.GetPositionY(), end.GetPositionZ() + 1.f))
        return false;
    for (auto const& ring : rings)
        if (ring.caster && player->IsHostileTo(ring.caster) && end.GetExactDist2d(ring.x, ring.y) < ring.radius + .25f)
            return false;
    PathGenerator path(player);
    if (!path.CalculatePath(end.GetPositionX(), end.GetPositionY(), end.GetPositionZ()) ||
        path.GetPathType() != PATHFIND_NORMAL || path.IsWetRoute() || path.GetPath().size() < 2)
        return false;
    float length = 0;
    Position start = player->GetPosition();
    for (auto const& point : path.GetPath())
    {
        length += start.GetExactDist(point.x, point.y, point.z);
        if (length > 6.f || std::abs(point.z - player->GetPositionZ()) > 1.5f ||
            player->GetMap()->IsInWater(player->GetPhaseShift(), point.x, point.y, point.z))
            return false;
        start.Relocate(point.x, point.y, point.z);
    }
    player->GetMotionMaster()->MovePoint(StepId, end, true);
    return true;
}
}
