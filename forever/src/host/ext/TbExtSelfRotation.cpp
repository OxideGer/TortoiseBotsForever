// One step of the assistance: what the character sees (Facts), which row of the tables applies (TbExtSelfRotationPure.h) and
// the cast itself. A cast is an ordinary one of the character: the core's own checks decide, no trigger flag skips a cost, a
// cooldown, a range or a stance.
#include "host/ext/TbExt.h"

#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1

#include "host/ext/TbExtSelf.h"

#include "host/TbSpellHelpers.h"
#include "host/player/TbPlayerCmd.h"

#include "ai/playerbot/AiFactory.h"

#include "CellImpl.h"
#include "CharmInfo.h"
#include "CombatManager.h"
#include "Creature.h"
#include "CreatureAI.h"
#include "GridNotifiers.h"
#include "GridNotifiersImpl.h"
#include "Group.h"
#include "Map.h"
#include "ObjectAccessor.h"
#include "Pet.h"
#include "Player.h"
#include "Spell.h"
#include "SpellAuras.h"
#include "SpellHistory.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "DB2Stores.h"

#include <algorithm>
#include <tuple>

namespace TortoiseBots::ext::self
{
namespace
{
constexpr uint32 kAutoShot = 75;
constexpr uint32 kShoot = 5019;
constexpr float kHealReach = 40.0f;
constexpr float kFightReach = 45.0f;

SpellInfo const* InfoOf(uint32 spell)
{
    return sSpellMgr->GetSpellInfo(spell, DIFFICULTY_NONE);
}

bool InList(std::string_view list, std::string_view name)
{
    while (!list.empty())
    {
        std::size_t const end = list.find(';');
        if (list.substr(0, end) == name)
            return true;
        if (end == std::string_view::npos)
            break;
        list.remove_prefix(end + 1);
    }
    return false;
}

std::uint8_t FormOf(Player const* player)
{
    if (player->HasStealthAura())
        return kStealthed;
    switch (player->GetShapeshiftForm())
    {
        case FORM_CAT_FORM: return kCat;
        case FORM_BEAR_FORM:
        case FORM_DIRE_BEAR_FORM: return kBear;
        case FORM_MOONKIN_FORM: return kMoonkin;
        case FORM_SHADOWFORM: return kShadow;
        case FORM_NONE:
        case FORM_BATTLE_STANCE:
        case FORM_DEFENSIVE_STANCE:
        case FORM_BERSERKER_STANCE: return kNoForm;
        default: return kOtherForm;
    }
}

bool FightsInMelee(std::uint8_t cls, std::uint8_t tree, std::uint8_t form)
{
    switch (cls)
    {
        case kWarrior:
        case kRogue:
        case kPaladin:
            return true;
        case kShaman:
            return tree == 1;
        case kDruid:
            return form == kCat || form == kBear;
        default:
            return false;
    }
}

Role AutoRole(Player const* player, std::uint8_t tree)
{
    // A feral druid tanks in the form it chose.
    if (player->GetClass() == CLASS_DRUID && tree == 1 && FormOf(player) == kBear)
        return Role::Tank;
    return RoleOfSpec(player->GetClass(), tree);
}

std::uint8_t TreeOf(Player const* player)
{
    return std::uint8_t(std::clamp(AiFactory::GetPlayerSpecTab(player), 0, 2));
}

// How long to leave a refused spell alone.
uint32 BlockFor(SpellCastResult result)
{
    switch (result)
    {
        case SPELL_FAILED_NO_POWER:
        case SPELL_FAILED_NOT_READY:
        case SPELL_FAILED_OUT_OF_RANGE:
        case SPELL_FAILED_TOO_CLOSE:
        case SPELL_FAILED_UNIT_NOT_INFRONT:
        case SPELL_FAILED_NOT_BEHIND:
        case SPELL_FAILED_LINE_OF_SIGHT:
        case SPELL_FAILED_MOVING:
        case SPELL_FAILED_CASTER_AURASTATE:
        case SPELL_FAILED_TARGET_AURASTATE:
        case SPELL_FAILED_SPELL_IN_PROGRESS:
            return 500;
        case SPELL_FAILED_NOT_KNOWN:
        case SPELL_FAILED_EQUIPPED_ITEM_CLASS:
        case SPELL_FAILED_EQUIPPED_ITEM_CLASS_MAINHAND:
        case SPELL_FAILED_EQUIPPED_ITEM_CLASS_OFFHAND:
        case SPELL_FAILED_REAGENTS:
            return 30000;
        default:
            return 3000;
    }
}

bool GcdRunning(Player const* player, State const& state)
{
    SpellInfo const* info = state.gcdSpell ? InfoOf(state.gcdSpell) : nullptr;
    return info && player->GetSpellHistory()->HasGlobalCooldown(info);
}

// The aura of that name; `caster` set: only that caster's.
Aura const* NamedAura(Unit const* unit, std::string_view name, ObjectGuid const& caster = ObjectGuid::Empty)
{
    for (auto const& [id, application] : unit->GetAppliedAuras())
    {
        Aura const* aura = application->GetBase();
        if (!caster.IsEmpty() && aura->GetCasterGUID() != caster)
            continue;
        if (name == TbSpellHelpers::SpellName(aura->GetSpellInfo()))
            return aura;
    }
    return nullptr;
}

// Enemies near `center` that already fight the character.
int EnemiesNear(Player* player, Unit const* center, float radius)
{
    int count = 0;
    for (auto const& [guid, ref] : player->GetCombatManager().GetPvECombatRefs())
        if (Unit const* other = ref->GetOther(player); other->IsAlive() && other->IsWithinDist(center, radius))
            ++count;
    return count;
}

// An area spell must not wake a bystander or break a hold: one bounded search right before such a cast.
bool AreaIsClean(Player* player, Unit* center)
{
    constexpr float radius = 12.0f;
    std::vector<Unit*> units;
    Trinity::AnyUnfriendlyUnitInObjectRangeCheck check(center, player, radius);
    Trinity::UnitListSearcher searcher(player, units, check);
    Cell::VisitAllObjects(center, searcher, radius);
    for (Unit* unit : units)
        if (player->IsValidAttackTarget(unit)
            && (unit->IsControlledByPlayer() || !unit->IsInCombat() || unit->HasBreakableByDamageCrowdControlAura()))
            return false;
    return true;
}

bool InGroupFight(Player* player, Unit* enemy)
{
    if (player->GetCombatManager().IsInCombatWith(enemy))
        return true;
    Unit const* victim = enemy->GetVictim();
    Player const* on = victim ? victim->GetCharmerOrOwnerPlayerOrPlayerItself() : nullptr;
    return on && player->GetGroup() && on->GetGroup() == player->GetGroup();
}

bool Fightable(Player* player, Unit* unit, bool press)
{
    if (!unit || !unit->IsAlive() || !unit->IsInWorld() || unit->GetMap() != player->GetMap())
        return false;
    // Other players are the human's own fight; only a key press acts on them.
    if (!press && (unit->IsControlledByPlayer() || unit->HasBreakableByDamageCrowdControlAura()))
        return false;
    if (Creature const* creature = unit->ToCreature(); creature && creature->IsInEvadeMode())
        return false;
    return player->IsWithinDist(unit, kFightReach) && player->IsValidAttackTarget(unit) && player->IsWithinLOSInMap(unit);
}

int HealAmount(Player* player, SpellInfo const* info)
{
    for (SpellEffectInfo const& effect : info->GetEffects())
        if (effect.Effect == SPELL_EFFECT_HEAL)
            return int(float(TbSpellHelpers::EffectSimpleValue(info, effect.EffectIndex))
                + TbSpellHelpers::EffectBonusCoefficient(info, effect.EffectIndex) * float(player->SpellBaseHealingBonusDone(info->GetSchoolMask())));
    return 0;
}

struct Patient
{
    Player* who = nullptr;
    int hp = 100;
    int score = 0;
};

// The members the switches allow to heal, the most urgent first.
std::vector<Patient> Patients(Player* player, State const& state, std::uint32_t features, Role role)
{
    std::vector<Patient> out;
    Group const* group = player->GetGroup();
    auto look = [&](Player* member, std::uint32_t needs)
    {
        if ((features & needs) != needs || !member->IsAlive() || !member->IsInWorld() || member->GetMap() != player->GetMap())
            return;
        HurtMember hurt;
        hurt.hp = int(member->GetHealthPct());
        if (hurt.hp >= 92 || !player->IsWithinDist(member, kHealReach) || !player->IsValidAssistTarget(member))
            return;
        // Another assisted healer's cast under way counts as a part of the heal.
        if (group && hurt.hp >= kCriticalHp)
            for (GroupReference const& ref : group->GetMembers())
                if (Player const* other = ref.GetSource(); other && other != player && Attached(other))
                    if (Spell const* spell = other->GetCurrentSpell(CURRENT_GENERIC_SPELL); spell
                        && spell->m_targets.GetUnitTargetGUID() == member->GetGUID() && spell->GetSpellInfo()->IsPositive())
                        hurt.hp += 15;
        if (hurt.hp >= 92)
            return;
        hurt.tank = role == Role::Healer && IsTankMember(member);
        hurt.duty = state.plan.active && (state.plan.duty.tank == member->GetGUID().GetCounter()
            || (member->GetGroup() && (state.plan.duty.groups & (1u << member->GetSubGroup()))));
        out.push_back({ member, hurt.hp, HealScore(hurt) });
    };
    look(player, kHeal | kHealSelf);
    if (role == Role::Healer && group)
        for (GroupReference const& ref : group->GetMembers())
            if (Player* member = ref.GetSource(); member && member != player)
                look(member, kHeal | (!group->isRaidGroup() || group->SameSubGroup(player, member) ? kHealGroup : kHealRaid));
    std::stable_sort(out.begin(), out.end(), [](Patient const& a, Patient const& b) { return a.score < b.score; });
    return out;
}

int HurtNear(Player* player, std::vector<Patient> const& patients, HealRule const& rule, Player const* patient)
{
    // Chain Heal jumps from the patient, a group prayer reaches the caster's own subgroup.
    bool const chain = rule.cls == kShaman;
    Player const* center = chain ? patient : player;
    int hurt = 0;
    for (Patient const& other : patients)
        if (other.hp < rule.below && other.who->IsWithinDist(center, chain ? 12.0f : 30.0f)
            && (chain || other.who == player || (player->GetGroup() && player->GetGroup()->SameSubGroup(player, other.who))))
            ++hurt;
    return hurt;
}

bool HealStep(Player* player, State& state, std::uint32_t features, Role role, int ownBelow = kCriticalHp)
{
    if (!(features & kHeal))
        return false;
    std::vector<Patient> const patients = Patients(player, state, features, role);
    int tried = 0;
    for (Patient const& patient : patients)
    {
        // A damage dealer or tank looks after its own life only in an emergency.
        if (role != Role::Healer && patient.hp >= ownBelow)
            continue;
        if (!player->IsWithinLOSInMap(patient.who))
            continue;
        if (++tried > 4)
            break;
        for (HealRule const& rule : kHeals)
        {
            if (rule.cls != player->GetClass() || patient.hp >= rule.below || (rule.cooldown && !(features & kCooldowns)))
                continue;
            std::vector<uint32> const* ranks = Ranks(state, rule.spell);
            if (!ranks || HasNamedAura(patient.who, rule.unless))
                continue;
            if (rule.kind == HealKind::Group && HurtNear(player, patients, rule, patient.who) < rule.hurt)
                continue;
            uint32 rank = ranks->back();
            if (rule.kind == HealKind::Direct)
            {
                std::vector<int> heals;
                for (uint32 id : *ranks)
                    heals.push_back(HealAmount(player, InfoOf(id)));
                int const deficit = int(patient.who->GetMaxHealth() - patient.who->GetHealth());
                rank = (*ranks)[std::size_t(FittingRank(heals, deficit, (features & kManaManagement) != 0))];
            }
            if (TryCast(player, state, InfoOf(rank), patient.who))
                return true;
        }
    }
    return false;
}

bool CanPay(Player* player, SpellInfo const* info)
{
    for (SpellPowerCost const& cost : info->CalcPowerCost(player, info->GetSchoolMask()))
        if (cost.Power != POWER_HEALTH && player->GetPower(cost.Power) < cost.Amount)
            return false;
    return true;
}

// A key press: the form that forbids the heal goes, but only when a heal can follow.
void LeaveFormToHeal(Player* player, State& state, Facts& facts)
{
    int const below = (facts.features & kHeal) ? LeaveFormBelow(facts.cls, facts.role, facts.form) : 0;
    if (!below || player->isMoving())
        return;
    std::vector<Patient> const patients = Patients(player, state, facts.features, facts.role);
    if (patients.empty() || patients.front().hp >= below)
        return;
    for (HealRule const& rule : kHeals)
        if (rule.cls == facts.cls && rule.kind == HealKind::Direct)
            if (std::vector<uint32> const* ranks = Ranks(state, rule.spell); ranks && CanPay(player, InfoOf(ranks->front())))
            {
                state.ownForm = true;
                player->RemoveAurasByType(SPELL_AURA_MOD_SHAPESHIFT);
                facts.form = FormOf(player);
                return;
            }
}

// The offensive racial, beside the global cooldown. Blood Fury weakens the own heals.
void RacialWeave(Player* player, State& state, Facts const& facts, Unit* enemy)
{
    if (!player->IsWithinDist(enemy, 30.0f) || (FightsInMelee(facts.cls, facts.tree, facts.form) && !player->IsWithinMeleeRange(enemy)))
        return;
    if (facts.role != Role::Healer)
        if (SpellInfo const* fury = Known(state, "Blood Fury"); fury && TryCast(player, state, fury, player))
            return;
    if (SpellInfo const* berserk = Known(state, "Berserking"))
        TryCast(player, state, berserk, player);
}

// The slot a totem spell fills; 0: none.
uint32 TotemSlot(SpellInfo const* info)
{
    for (SpellEffectInfo const& effect : info->GetEffects())
        if (effect.Effect == SPELL_EFFECT_SUMMON)
            if (SummonPropertiesEntry const* summon = sSummonPropertiesStore.LookupEntry(effect.MiscValueB))
                if (summon->Slot >= SUMMON_SLOT_TOTEM && summon->Slot < MAX_TOTEM_SLOT)
                    return uint32(summon->Slot);
    return 0;
}

// One missing totem per key press.
bool TotemStep(Player* player, State& state, Facts const& facts)
{
    if (facts.mana < 25)
        return false;
    for (TotemRule const& rule : kTotems)
    {
        SpellInfo const* info = (rule.roles & RoleMask(facts.role)) && (rule.trees & (1u << facts.tree)) ? Known(state, rule.spell) : nullptr;
        uint32 const slot = info ? TotemSlot(info) : 0;
        if (!slot)
            continue;
        Creature const* standing = ObjectAccessor::GetCreature(*player, player->m_SummonSlot[slot]);
        if (standing && standing->IsAlive() && player->IsWithinDist(standing, 25.0f))
            continue;
        if (TryCast(player, state, info, nullptr))
            return true;
    }
    return false;
}

// Why a key press did nothing, when the player can change it.
void SayWhy(Player* player, State& state, Facts const& facts, Unit* enemy)
{
    uint32 const now = Now();
    if (int32(now - state.nextReply) < 0 || GcdRunning(player, state))
        return;
    bool far = false, dry = false;
    if (!enemy)
    {
        Unit* selected = player->GetSelectedUnit();
        far = selected && selected->IsAlive() && player->IsValidAttackTarget(selected) && !player->IsWithinDist(selected, kFightReach);
    }
    else
        for (Rule const& rule : kRules)
        {
            if (rule.cls != facts.cls || rule.kind != Kind::Attack || rule.self || !(rule.roles & RoleMask(facts.role)) || !(rule.trees & (1u << facts.tree)))
                continue;
            SpellInfo const* info = Known(state, rule.spell);
            if (!info)
                continue;
            float const range = info->GetMaxRange(false, player);
            if (range <= 8.0f ? !player->IsWithinMeleeRange(enemy) : !player->IsWithinCombatRange(enemy, range))
                far = true;
            else if (player->GetPowerType() == POWER_MANA && !CanPay(player, info))
                dry = true;
            else
                return;          // a matter of a moment
        }
    if (!far && !dry)
        return;
    state.nextReply = now + 4000;
    bool const de = German(player);
    if (dry)
        player::Say(player, de ? "Nicht genug Mana." : "Not enough mana.");
    else
        player::Say(player, de ? "Das Ziel ist au\xC3\x9F" "er Reichweite." : "The target is out of range.");
}

std::uint8_t CureBitOf(uint32 dispel)
{
    switch (dispel)
    {
        case DISPEL_MAGIC: return kCureMagic;
        case DISPEL_CURSE: return kCureCurse;
        case DISPEL_DISEASE: return kCureDisease;
        case DISPEL_POISON: return kCurePoison;
        default: return 0;
    }
}

bool CureStep(Player* player, State& state, std::uint32_t features, uint32 now)
{
    std::uint8_t allowed = 0;
    for (CureRule const& rule : kCures)
        if (rule.cls == player->GetClass() && Known(state, rule.spell))
            allowed |= rule.mask;
    allowed &= CureMask(features);
    if (!allowed || int32(now - state.nextCure) < 0)
        return false;
    state.nextCure = now + 500;

    uint32 mask = 0;
    for (DispelType type : { DISPEL_MAGIC, DISPEL_CURSE, DISPEL_DISEASE, DISPEL_POISON })
        if (allowed & CureBitOf(type))
            mask |= SpellInfo::GetDispelMask(type);

    Player* pick = nullptr;
    std::uint8_t pickBit = 0;
    bool pickUrgent = false;
    auto look = [&](Player* member)
    {
        if (pickUrgent || !member->IsAlive() || !member->IsInWorld() || member->GetMap() != player->GetMap()
            || !player->IsWithinDist(member, 30.0f) || !player->IsValidAssistTarget(member))
            return;
        for (uint32 aura : state.plan.keepAuras)
            if (member->HasAura(aura))
                return;
        DispelChargesList auras;
        member->GetDispellableAuraList(player, mask, auras);
        for (DispelableAura const& dispel : auras)
        {
            SpellInfo const* info = dispel.GetAura()->GetSpellInfo();
            std::uint8_t const bit = CureBitOf(info->Dispel);
            bool const urgent = std::find(state.plan.cleanseNow.begin(), state.plan.cleanseNow.end(), info->Id) != state.plan.cleanseNow.end();
            if (!(bit & allowed) || (pick && !urgent))
                continue;
            pick = member;
            pickBit = bit;
            pickUrgent = urgent;
        }
    };
    look(player);
    if (Group const* group = player->GetGroup())
        for (GroupReference const& ref : group->GetMembers())
            if (Player* member = ref.GetSource(); member && member != player)
                look(member);
    if (!pick)
        return false;
    for (CureRule const& rule : kCures)
        if (rule.cls == player->GetClass() && (rule.mask & pickBit) && !HasNamedAura(pick, rule.unless))
            if (SpellInfo const* info = Known(state, rule.spell); info && TryCast(player, state, info, pick))
                return true;
    return false;
}

bool RaiseStep(Player* player, State& state, uint32 now)
{
    Unit* selected = player->GetSelectedUnit();
    Player* dead = selected ? selected->ToPlayer() : nullptr;
    if (!dead || dead == player || dead->IsAlive() || dead->IsResurrectRequested() || !player->GetGroup()
        || dead->GetGroup() != player->GetGroup() || !state.stillSince || now - state.stillSince < 1000)
        return false;
    if (state.offered == dead->GetGUID() && int32(state.offeredUntil - now) > 0)
        return false;
    for (RaiseRule const& rule : kRaises)
        if (rule.cls == player->GetClass())
            if (SpellInfo const* info = Known(state, rule.spell); info && TryCast(player, state, info, dead))
            {
                state.offered = dead->GetGUID();
                state.offeredUntil = now + 60000;
                return true;
            }
    return false;
}

bool KickStep(Player* player, State& state, Settings const& set, Unit* enemy, bool press)
{
    Spell const* cast = enemy->GetCurrentSpell(CURRENT_CHANNELED_SPELL);
    bool const channel = cast != nullptr;
    if (!cast)
        cast = enemy->GetCurrentSpell(CURRENT_GENERIC_SPELL);
    if (!cast || !cast->GetSpellInfo()->CanBeInterrupted(player, enemy))
        return false;
    SpellInfo const* kick = ReadyInterrupt(player, state, enemy);
    if (!kick)
        return false;
    if (!press && SharesKicks(set))
    {
        ObjectGuid const lead = KickLeadOf(player, enemy);
        if (!MayKick(player->GetGUID().GetCounter(), lead.GetCounter(), channel, uint32(std::max(0, cast->GetRemainingCastTime()))))
            return false;
    }
    return TryCast(player, state, kick, enemy);
}

bool PartyBuffStep(Player* player, State& state, Rule const& rule, SpellInfo const* top)
{
    auto give = [&](Player* member)
    {
        if (!member->IsAlive() || !member->IsInWorld() || member->GetMap() != player->GetMap() || !player->IsWithinDist(member, 28.0f)
            || NamedAura(member, rule.spell) || HasNamedAura(member, rule.unless) || !player->IsValidAssistTarget(member))
            return false;
        SpellInfo const* rank = top->GetAuraRankForLevel(member->GetLevel());
        return rank && TryCast(player, state, rank, member);
    };
    if (give(player))
        return true;
    if (Group const* group = player->GetGroup())
        for (GroupReference const& ref : group->GetMembers())
            if (Player* member = ref.GetSource(); member && member != player && group->SameSubGroup(player, member) && give(member))
                return true;
    return false;
}

bool SealStep(Player* player, State& state, Role role)
{
    for (auto const& [id, application] : player->GetAppliedAuras())
        if (std::string_view(TbSpellHelpers::SpellName(application->GetBase()->GetSpellInfo())).starts_with("Seal of "))
            return false;
    for (SealRule const& seal : kSeals)
        if (seal.roles & RoleMask(role))
            if (SpellInfo const* info = Known(state, seal.spell); info && TryCast(player, state, info, player))
                return true;
    return false;
}

void PetAttack(Player* player, Unit* enemy)
{
    Pet* pet = player->GetPet();
    // A pet with a target or an order to stay follows the player's own command.
    if (!pet || !pet->IsAlive() || pet->GetVictim() || pet->HasReactState(REACT_PASSIVE) || !pet->IsAIEnabled() || !pet->GetCharmInfo()
        || pet->GetCharmInfo()->IsAtStay() || !pet->IsValidAttackTarget(enemy))
        return;
    pet->GetCharmInfo()->SetIsCommandAttack(true);
    pet->GetCharmInfo()->SetIsFollowing(false);
    pet->GetCharmInfo()->SetIsCommandFollow(false);
    pet->AI()->AttackStart(enemy);
}

bool Contains(std::vector<ObjectGuid> const& list, ObjectGuid const& guid)
{
    return std::find(list.begin(), list.end(), guid) != list.end();
}

// One row of the class table; true when it was cast.
bool CastRule(Player* player, State& state, Rule const& rule, Facts const& facts, Unit* enemy)
{
    SpellInfo const* info = Known(state, rule.spell);
    if (!info)
        return false;
    Unit* onto = AtEnemy(rule) ? enemy : player;
    if (rule.kind == Kind::Pet)
    {
        Pet* pet = player->GetPet();
        bool const warlock = facts.cls == kWarlock;
        if (!pet || !pet->IsAlive() || pet->GetHealthPct() > (warlock ? 30.0f : 50.0f) || (warlock && facts.selfHp < 60)
            || NamedAura(pet, rule.spell))
            return false;
        return TryCast(player, state, info, pet);
    }
    if (rule.kind == Kind::PartyBuff)
        return PartyBuffStep(player, state, rule, info);
    if (HasNamedAura(onto, rule.unless))
        return false;
    switch (rule.kind)
    {
        case Kind::Dot:
            if (NamedAura(onto, rule.spell, player->GetGUID()))
                return false;
            break;
        case Kind::Debuff:
        case Kind::Threat:
            if (Aura const* aura = NamedAura(onto, rule.spell))
                if (!rule.stacks || (aura->GetStackAmount() >= rule.stacks && aura->GetDuration() > 8000))
                    return false;
            break;
        case Kind::Buff:
        case Kind::ThreatSelf:
        case Kind::Form:
            if (NamedAura(player, rule.spell))
                return false;
            break;
        default:
            break;
    }
    if ((rule.kind == Kind::Aoe || rule.kind == Kind::AoeThreat) && !rule.self)
    {
        // Asked only for a spell that could go off now.
        if (player->GetSpellHistory()->HasCooldown(info) || player->GetSpellHistory()->HasGlobalCooldown(info))
            return false;
        if (auto const it = state.blockedUntil.find(info->Id); it != state.blockedUntil.end() && int32(it->second - Now()) > 0)
            return false;
        if (!AreaIsClean(player, info->GetMaxRange() > 8.0f ? enemy : player))
        {
            state.blockedUntil[info->Id] = Now() + 2000;
            return false;
        }
    }
    return TryCast(player, state, info, onto, rule.ground);
}
}

Role RoleOf(Player* player, State const* state)
{
    if (state && state->set.role != Role::Auto)
        return state->set.role;
    return AutoRole(player, state && state->bookSize ? state->tree : TreeOf(player));
}

void RefreshBook(Player* player, State& state)
{
    if (state.bookSize == player->GetSpellMap().size() && state.bookLevel == player->GetLevel())
        return;
    state.book.clear();
    for (auto const& [id, known] : player->GetSpellMap())
    {
        if (known.state == PLAYERSPELL_REMOVED || known.disabled)
            continue;
        SpellInfo const* info = InfoOf(id);
        if (!info || info->IsPassive())
            continue;
        if (std::string_view const name = TbSpellHelpers::SpellName(info); !name.empty())
            state.book[name].push_back(id);
    }
    // Ranks of one spell differ in level; rank and id settle a tie.
    for (auto& [name, ranks] : state.book)
        std::sort(ranks.begin(), ranks.end(), [](uint32 a, uint32 b)
        {
            SpellInfo const* left = InfoOf(a);
            SpellInfo const* right = InfoOf(b);
            return std::make_tuple(left->SpellLevel, left->GetRank(), a) < std::make_tuple(right->SpellLevel, right->GetRank(), b);
        });
    state.tree = TreeOf(player);
    state.bookSize = player->GetSpellMap().size();
    state.bookLevel = player->GetLevel();
    state.blockedUntil.clear();
}

std::vector<uint32> const* Ranks(State const& state, std::string_view spell)
{
    auto const it = state.book.find(spell);
    return it == state.book.end() || it->second.empty() ? nullptr : &it->second;
}

SpellInfo const* Known(State const& state, std::string_view spell)
{
    std::vector<uint32> const* ranks = Ranks(state, spell);
    return ranks ? InfoOf(ranks->back()) : nullptr;
}

bool HasNamedAura(Unit const* unit, std::string_view names)
{
    if (names.empty())
        return false;
    for (auto const& [id, application] : unit->GetAppliedAuras())
        if (InList(names, TbSpellHelpers::SpellName(application->GetBase()->GetSpellInfo())))
            return true;
    return false;
}

bool TryCast(Player* player, State& state, SpellInfo const* info, Unit* target, bool ground)
{
    uint32 const now = Now();
    if (auto const it = state.blockedUntil.find(info->Id); it != state.blockedUntil.end() && int32(it->second - now) > 0)
        return false;
    SpellHistory const* history = player->GetSpellHistory();
    if (history->HasGlobalCooldown(info) || history->HasCooldown(info))
        return false;
    if (info->IsNextMeleeSwingSpell() && player->GetCurrentSpell(CURRENT_MELEE_SPELL))
        return false;
    if (player->isMoving() && (info->CalcCastTime() > 0 || info->IsChanneled() || info->IsAutoRepeatRangedSpell()))
        return false;
    auto refuse = [&](SpellCastResult result)
    {
        state.blockedUntil[info->Id] = now + BlockFor(result);
        return false;
    };
    for (SpellPowerCost const& cost : info->CalcPowerCost(player, info->GetSchoolMask()))
        if (cost.Power == POWER_HEALTH ? int64(player->GetHealth()) <= int64(cost.Amount) : player->GetPower(cost.Power) < cost.Amount)
            return false;
    if (target && target != player && !info->IsPositive()
        && (TbSpellHelpers::IsImmuneToSpell(target, info, false, player) || TbSpellHelpers::IsImmuneToDamage(target, info, player)))
        return refuse(SPELL_FAILED_IMMUNE);

    SpellCastTargets targets;
    if (ground && target)
        targets.SetDst(*target);
    else if (target)
        targets.SetUnitTarget(target);
    // Asked first, because a cast that fails shows the player a red error line.
    {
        Spell probe(player, info, TRIGGERED_NONE);
        probe.InitExplicitTargets(targets);
        SpellCastResult const result = probe.CheckCast(true);
        if (result != SPELL_CAST_OK)
            return refuse(result);
    }
    SpellCastResult const result = player->CastSpell(CastSpellTargetArg(std::move(targets)), info->Id, CastSpellExtraArgs(TRIGGERED_NONE));
    if (result != SPELL_CAST_OK)
        return refuse(result);
    if (info->StartRecoveryTime)
        state.gcdSpell = info->Id;
    NoteOwnCast(player);
    return true;
}

SpellInfo const* ReadyInterrupt(Player* player, State const& state, Unit* target)
{
    if (!player->IsAlive() || player->HasUnitState(UNIT_STATE_LOST_CONTROL))
        return nullptr;
    std::uint8_t const form = FormOf(player);
    for (Rule const& rule : kRules)
    {
        if (rule.cls != player->GetClass() || rule.kind != Kind::Interrupt || (rule.forms && !(rule.forms & form)))
            continue;
        SpellInfo const* info = Known(state, rule.spell);
        // An immune boss fails here for the stuns among them (Hammer of Justice, Bash).
        if (!info || player->GetSpellHistory()->HasCooldown(info) || info->CheckShapeshift(player->GetShapeshiftForm()) != SPELL_CAST_OK
            || !player->HasItemFitToSpellRequirements(info) || TbSpellHelpers::IsImmuneToSpell(target, info, false, player))
            continue;
        float const range = info->GetMaxRange(false, player);
        if (range <= 8.0f ? !player->IsWithinMeleeRange(target) : !player->IsWithinCombatRange(target, range))
            continue;
        return info;
    }
    return nullptr;
}

Unit* EnemyOf(Player* player, State const& state, std::uint32_t features, Role role, bool press)
{
    if (Unit* selected = player->GetSelectedUnit())
    {
        if (!Fightable(player, selected, press))
            return nullptr;
        return press || selected == player->GetVictim() || ((features & kEngage) && InGroupFight(player, selected)) ? selected : nullptr;
    }
    // Nothing is selected: the player's own fight goes on, the selection itself stays empty.
    if (!(features & kTargeting) || !player->IsInCombat())
        return nullptr;
    if (!state.plan.priority.IsEmpty())
        if (Unit* priority = ObjectAccessor::GetUnit(*player, state.plan.priority); priority && Fightable(player, priority, false))
            return priority;
    Unit* loose = nullptr;
    Unit* nearest = nullptr;
    auto closer = [player](Unit* unit, Unit* than) { return !than || player->GetDistance(unit) < player->GetDistance(than); };
    for (auto const& [guid, ref] : player->GetCombatManager().GetPvECombatRefs())
    {
        Unit* other = ref->GetOther(player);
        if (!other->GetVictim() || !Fightable(player, other, false))
            continue;
        if (other->GetVictim() == player)
        {
            if (closer(other, nearest))
                nearest = other;
        }
        else if (Player* on = other->GetVictim()->ToPlayer(); (!on || !IsTankMember(on)) && closer(other, loose))
            loose = other;   // what another tank holds is not loose
    }
    if (role == Role::Tank && loose && (features & (kAggro | kEngage)) == (kAggro | kEngage))
        return loose;
    if (Unit* victim = player->GetVictim())
        return Fightable(player, victim, false) ? victim : nullptr;
    return nearest;
}

bool Step(Player* player, State& state, Settings const& set, bool press)
{
    uint32 const now = Now();
    if (!player->IsAlive() || player->IsMounted() || player->IsInFlight() || player->GetVehicle() || player->IsCharmed()
        || player->HasUnitState(UNIT_STATE_LOST_CONTROL) || player->GetTradeData() || !player->GetLootGUID().IsEmpty())
        return false;
    // Whatever is being cast, by the player or by the step before, runs to its end.
    if (player->IsNonMeleeSpellCast(false, false, true))
        return false;
    // A wand the player started goes on; the hunter's shot runs beside other spells.
    if (!press && player->GetClass() != CLASS_HUNTER && player->GetCurrentSpell(CURRENT_AUTOREPEAT_SPELL) && !state.ownShoot)
        return false;
    if (!press && !player->IsInCombat() && !player->IsStandState())
        return false;
    if (state.plan.freeze)
        return false;
    RefreshBook(player, state);

    std::uint32_t const features = Effective(set.features);
    Facts facts;
    facts.cls = player->GetClass();
    facts.role = set.role != Role::Auto ? set.role : AutoRole(player, state.tree);
    facts.tree = state.tree;
    facts.form = FormOf(player);
    facts.features = features;
    facts.inCombat = player->IsInCombat();
    facts.selfHp = int(player->GetHealthPct());
    facts.mana = player->GetMaxPower(POWER_MANA) ? int(player->GetPowerPct(POWER_MANA)) : 100;
    facts.power = player->GetPowerType() == POWER_RAGE ? player->GetPower(POWER_RAGE) / 10 : player->GetPower(player->GetPowerType());
    facts.combo = player->GetPower(POWER_COMBO_POINTS);
    // Stealth is the player's own plan: only a key press opens from it.
    if (facts.form == kStealthed && !press)
        return false;

    Unit* enemy = (features & kCombat) ? EnemyOf(player, state, features, facts.role, press) : nullptr;
    if (!press && OptInActions(player, state, features, enemy))
        return true;

    bool const held = enemy && !press && Contains(state.plan.spare, enemy->GetGUID());
    if (enemy)
    {
        facts.hasTarget = true;
        facts.targetHp = int(enemy->GetHealthPct());
        facts.targetOnMe = enemy->GetVictim() == player;
        facts.targetOnOther = enemy->GetVictim() && enemy->GetVictim() != player;
        facts.enemies = EnemiesNear(player, enemy, 10.0f);
        facts.worthCooldown = press || facts.enemies >= 3 || enemy->GetHealth() > player->GetMaxHealth() * 2;
        if (!held && (features & kInterrupt) && KickStep(player, state, set, enemy, press))
            return true;
    }

    // A press cannot wait for a cast that the global cooldown holds back, so the form stays until a heal can go off.
    if (press && !GcdRunning(player, state))
        LeaveFormToHeal(player, state, facts);
    int const ownBelow = OwnHealBelow(facts.cls, facts.role, press && facts.form == kNoForm, kCriticalHp);
    if (facts.form != kStealthed)
    {
        if ((facts.role == Role::Healer || facts.selfHp < ownBelow) && HealStep(player, state, features, facts.role, ownBelow))
            return true;
        if (CureStep(player, state, features, now))
            return true;
        if (!facts.inCombat && !enemy && (features & kResurrect) && RaiseStep(player, state, now))
            return true;
    }

    bool const noMelee = held || (enemy && Contains(state.plan.noMelee, enemy->GetGUID()));
    bool const noSpell = held || (enemy && Contains(state.plan.noSpell, enemy->GetGUID()));
    if (enemy && !held && facts.form != kStealthed)
    {
        if ((features & kPet) && InGroupFight(player, enemy))
            PetAttack(player, enemy);
        bool const swings = facts.cls == kHunter || FightsInMelee(facts.cls, facts.tree, facts.form);
        if ((features & kAutoAttack) && !noMelee && swings && !player->GetVictim() && enemy->GetGUID() != state.noSwing
            && player->IsWithinMeleeRange(enemy))
            player->Attack(enemy, true);
        if ((features & kTrinkets) && facts.worthCooldown && UseTrinkets(player, state))
            return true;
        // A press counts as worth a cooldown; the racial waits for a fight that is.
        bool const big = facts.inCombat && (facts.enemies >= 3 || enemy->GetHealth() > player->GetMaxHealth() * 2);
        if ((features & kCooldowns) && big)
            RacialWeave(player, state, facts, enemy);
        if (facts.cls == kPaladin && SealStep(player, state, facts.role))
            return true;
        if (press && facts.cls == kShaman && facts.inCombat && (big || facts.targetHp > 50) && player->IsWithinDist(enemy, 30.0f)
            && TotemStep(player, state, facts))
            return true;
    }

    bool const buffPause = int32(now - state.nextBuff) < 0;
    for (Rule const& rule : kRules)
    {
        if (rule.kind == Kind::Interrupt || !Allows(rule, facts) || (held && NeedsEnemy(rule)))
            continue;
        if (rule.kind == Kind::Form && !press && int32(state.formHoldUntil - now) > 0)
            continue;
        bool const buff = rule.kind == Kind::Buff || rule.kind == Kind::PartyBuff || rule.kind == Kind::ThreatSelf;
        if (buff && (buffPause || (!facts.inCombat && player->isMoving()) || (rule.kind == Kind::PartyBuff && (facts.inCombat || press))))
            continue;
        if (AtEnemy(rule) && (noMelee || noSpell))
        {
            SpellInfo const* info = Known(state, rule.spell);
            if (!info || (info->DmgClass == SPELL_DAMAGE_CLASS_MAGIC ? noSpell : noMelee))
                continue;
        }
        if (CastRule(player, state, rule, facts, enemy))
        {
            state.ownForm = state.ownForm || rule.kind == Kind::Form;
            return true;
        }
    }
    if (!buffPause && !facts.inCombat)
        state.nextBuff = now + 2000;

    // The shot or the wand fills the pauses.
    if (enemy && !noSpell && (features & kAutoAttack) && !player->GetCurrentSpell(CURRENT_AUTOREPEAT_SPELL) && !player->isMoving()
        && !GcdRunning(player, state))
    {
        uint32 const shot = facts.cls == kHunter ? kAutoShot : facts.cls == kPriest || facts.cls == kMage || facts.cls == kWarlock ? kShoot : 0;
        if (shot && player->HasSpell(shot))
            if (SpellInfo const* info = InfoOf(shot); info && TryCast(player, state, info, enemy))
            {
                state.ownShoot = true;
                return true;
            }
    }
    if (press)
        SayWhy(player, state, facts, enemy);
    return false;
}
}

#endif
