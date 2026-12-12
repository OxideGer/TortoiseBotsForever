#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1
#include "TbSelfCast.h"
#include "host/TbSpellChains.h"
#include "CreatureAI.h"
#include "DB2Stores.h"
#include "Item.h"
#include "ObjectAccessor.h"
#include "Pet.h"
#include "Player.h"
#include "Spell.h"
#include "SpellInfo.h"
#include "SpellHistory.h"
#include "SpellMgr.h"

namespace TortoiseBots::self
{
std::vector<uint32> Ranks(uint32 spell)
{
    uint32 rank = spells::FirstRank(spell);
    if (!rank)
        return {spell};
    std::vector<uint32> ranks;
    for (; rank && ranks.size() < 64; rank = spells::NextRank(rank))
        ranks.push_back(rank);
    return ranks;
}

uint32 CastContext::highest_known_rank(uint32 spell) const
{
    uint32 best = _player->ResolveSupersededRank(spell);
    for (uint32 rank : Ranks(spell))
        if (_player->HasActiveSpell(rank))
            best = rank;
    return best;
}

bool CastContext::Ready(uint32 spell) const
{
    uint32 rank = highest_known_rank(spell);
    SpellInfo const* info = sSpellMgr->GetSpellInfo(rank, DIFFICULTY_NONE);
    return info && _player->HasActiveSpell(rank) && _player->GetSpellHistory()->IsReady(info) &&
        !_player->GetSpellHistory()->HasGlobalCooldown(info);
}

Result CastContext::cast_spell(uint32 spell, ObjectGuid target, bool exactRank)
{
    uint32 const rank = exactRank ? spell : highest_known_rank(spell);
    SpellInfo const* info = sSpellMgr->GetSpellInfo(rank, DIFFICULTY_NONE);
    if (!info || info->IsPassive() || !_player->HasActiveSpell(rank))
        return Result::NotKnown;
    if (!_player->GetSpellHistory()->IsReady(info) || _player->GetSpellHistory()->HasGlobalCooldown(info))
        return Result::NotReady;
    Unit* unit = target.IsEmpty() ? nullptr : ObjectAccessor::GetUnit(*_player, target);
    if (!target.IsEmpty() && (!unit || !unit->IsAlive()))
        return Result::InvalidTarget;
    // A real session must pay costs and obey cast time, cooldown, facing and line of sight.
    switch (_player->CastSpell(unit, rank, TRIGGERED_NONE))
    {
        case SPELL_CAST_OK: return Result::Ok;
        case SPELL_FAILED_NOT_READY: return Result::NotReady;
        case SPELL_FAILED_MOVING:
        case SPELL_FAILED_SPELL_IN_PROGRESS:
        case SPELL_FAILED_STUNNED: return Result::Locked;
        case SPELL_FAILED_LINE_OF_SIGHT:
        case SPELL_FAILED_OUT_OF_RANGE: return Result::OutOfRange;
        case SPELL_FAILED_NO_POWER:
        case SPELL_FAILED_REAGENTS: return Result::NotEnoughResource;
        case SPELL_FAILED_BAD_TARGETS: return Result::InvalidTarget;
        default: return Result::Refused;
    }
}

Result CastContext::use_item_by_slot(uint8 bag, uint8 slot)
{
    Item* item = _player->GetItemByPos(bag, slot);
    if (!item || !SelfBuffTrinketReady(_player, slot) || _player->CanUseItem(item) != EQUIP_ERR_OK)
        return Result::NotReady;
    for (ItemEffectEntry const* effect : item->GetEffects())
        if (effect && effect->TriggerType == ITEM_SPELLTRIGGER_ON_USE)
        {
            SpellCastTargets targets;
            _player->CastItemUseSpell(item, effect->SpellID, targets, ObjectGuid::Empty, {0, 0, 0});
            return Result::Ok;
        }
    return Result::NotKnown;
}

void CastContext::start_attack(ObjectGuid guid)
{
    if (Unit* target = ObjectAccessor::GetUnit(*_player, guid); target && _player->IsValidAttackTarget(target))
        _player->Attack(target, true);
}

void CastContext::pet_attack(ObjectGuid guid)
{
    Pet* pet = _player->GetPet();
    if (!pet || pet->GetReactState() == REACT_PASSIVE || !pet->IsAIEnabled())
        return;
    if (Unit* target = ObjectAccessor::GetUnit(*_player, guid); target && pet->IsValidAttackTarget(target))
        pet->AI()->AttackStart(target);
}
}
#endif
