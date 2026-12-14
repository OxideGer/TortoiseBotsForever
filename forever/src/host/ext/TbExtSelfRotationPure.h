// The rotation of the assistance as data: per class an ordered list of spells with the conditions under which each is worth
// casting. The host walks the list, asks Allows() and then the core whether the cast is possible right now; the first spell
// that starts the global cooldown ends the step. Names are the English spell names of forever/data/spell-audit/class-spells.csv;
// the host casts the highest rank the character knows. Standalone test: forever/tools/test_ext_self_rotation.cpp.
#pragma once

#include "host/ext/TbExtSelfPure.h"

#include <cstdint>
#include <string_view>

namespace TortoiseBots::ext::self
{
enum class Kind : std::uint8_t
{
    Attack,       // direct damage
    Dot,          // damage over time, skipped while the own aura runs
    Debuff,       // weakening aura on the enemy, skipped while any such aura runs
    Aoe,
    AoeThreat,    // an area spell a tank holds several enemies with
    Threat,       // single-target threat (Sunder Armor)
    ThreatSelf,   // a threat aura on oneself (Righteous Fury)
    ThreatDrop,   // Feint, Fade
    Taunt,
    Interrupt,
    Cooldown,     // offensive cooldown on oneself
    Defensive,
    Buff,         // class buff on oneself
    PartyBuff,    // class buff on oneself and the subgroup
    Form,         // stance or form of the role
    Mana,         // mana recovery
    Pet
};

enum RoleBit : std::uint8_t { kRTank = 1, kRHeal = 2, kRDps = 4, kRAny = 7 };
enum TreeBit : std::uint8_t { kT1 = 1, kT2 = 2, kT3 = 4, kTAny = 7 };
enum FormBit : std::uint8_t
{
    kFAny = 0, kNoForm = 1, kCat = 2, kBear = 4, kMoonkin = 8, kShadow = 16, kStealthed = 32, kOtherForm = 64
};

struct Rule
{
    ClassId cls;
    Kind kind;
    std::string_view spell;
    std::uint8_t roles = kRAny;
    std::uint8_t trees = kTAny;
    std::uint8_t forms = kFAny;        // the forms it is tried in; 0: any but stealth
    std::uint8_t minEnemies = 0;
    std::uint8_t targetBelow = 0;      // target health percent
    std::uint8_t targetAbove = 0;
    std::uint8_t selfBelow = 0;        // own health percent
    std::uint8_t manaBelow = 0;
    std::uint8_t manaAbove = 0;
    std::uint8_t powerAbove = 0;       // rage or energy as the client shows it
    std::uint8_t combo = 0;            // combo points needed
    std::uint8_t stacks = 0;           // Debuff, Threat: recast until that many
    bool ground = false;               // placed under the target
    bool self = false;                 // an attack row cast on oneself (Slice and Dice)
    bool onOther = false;              // only while the enemy attacks somebody else
    bool onMe = false;                 // only while the enemy attacks the caster
    std::string_view unless = {};      // ';' list: skipped while the recipient wears one of these auras
};

// What the host knows before it looks at single spells.
struct Facts
{
    std::uint8_t cls = 0;
    Role role = Role::Dps;             // resolved, never Auto
    std::uint8_t tree = 0;
    std::uint8_t form = kNoForm;
    std::uint32_t features = 0;        // effective
    bool inCombat = false;
    bool hasTarget = false;
    bool targetOnMe = false;
    bool targetOnOther = false;
    bool worthCooldown = false;        // a fight long enough for a cooldown
    int enemies = 0;                   // around the target, fighting the group
    int targetHp = 100;
    int selfHp = 100;
    int mana = 100;
    int power = 0;                     // rage or energy shown
    int combo = 0;
};

inline std::uint32_t FeaturesOf(Rule const& rule, Role role)
{
    switch (rule.kind)
    {
        case Kind::Attack: return kCombat;
        case Kind::Dot: return kCombat | kDotManagement;
        case Kind::Debuff: return kCombat;
        case Kind::Aoe: return kCombat | kAoe | (role == Role::Tank ? std::uint32_t(kAoeAggro) : 0u);
        case Kind::AoeThreat: return kCombat | kAoeAggro;
        case Kind::Threat: return kCombat | kThreat;
        case Kind::ThreatSelf:
        case Kind::ThreatDrop: return kThreat;
        case Kind::Taunt: return kCombat | kTaunt;
        case Kind::Interrupt: return kCombat | kInterrupt;
        case Kind::Cooldown: return kCombat | kCooldowns;
        case Kind::Defensive: return kAutoDefense;
        case Kind::Buff:
        case Kind::PartyBuff: return kAutoBuff;
        case Kind::Form: return kCombat;
        case Kind::Mana: return kManaManagement;
        case Kind::Pet: return kPet;
    }
    return 0xFFFFFFFFu;
}

// Whether the row is cast at the enemy.
inline bool AtEnemy(Rule const& rule)
{
    switch (rule.kind)
    {
        case Kind::Attack: case Kind::Dot: case Kind::Debuff: case Kind::Aoe: case Kind::AoeThreat: case Kind::Threat:
        case Kind::Taunt: case Kind::Interrupt:
            return !rule.self;
        default:
            return false;
    }
}

// Whether the row is a part of the fight with the current target.
inline bool NeedsEnemy(Rule const& rule)
{
    return AtEnemy(rule) || rule.self || rule.kind == Kind::Cooldown || rule.kind == Kind::Form;
}

inline std::uint8_t RoleMask(Role role)
{
    return role == Role::Tank ? kRTank : role == Role::Healer ? kRHeal : kRDps;
}

inline bool Allows(Rule const& rule, Facts const& f)
{
    if (rule.cls != f.cls || !(rule.roles & RoleMask(f.role)) || !(rule.trees & (1u << f.tree)))
        return false;
    std::uint32_t const need = FeaturesOf(rule, f.role);
    if ((f.features & need) != need)
        return false;
    if (rule.forms ? !(rule.forms & f.form) : f.form == kStealthed)
        return false;
    if (NeedsEnemy(rule))
    {
        if (!f.hasTarget)
            return false;
    }
    else if (!f.inCombat && rule.kind != Kind::Buff && rule.kind != Kind::PartyBuff && rule.kind != Kind::ThreatSelf)
        return false;
    if (rule.kind == Kind::Cooldown && !f.worthCooldown)
        return false;
    if (rule.minEnemies && f.enemies < rule.minEnemies)
        return false;
    if (rule.targetBelow && f.targetHp >= rule.targetBelow)
        return false;
    if (rule.targetAbove && f.targetHp <= rule.targetAbove)
        return false;
    if (rule.selfBelow && f.selfHp >= rule.selfBelow)
        return false;
    if (rule.manaBelow && f.mana >= rule.manaBelow)
        return false;
    if (rule.manaAbove && f.mana <= rule.manaAbove)
        return false;
    if (rule.powerAbove && f.power < rule.powerAbove)
        return false;
    if (rule.combo && f.combo < rule.combo)
        return false;
    if (rule.onOther && !f.targetOnOther)
        return false;
    if (rule.onMe && !f.targetOnMe)
        return false;
    return true;
}

// The party buffs go out of combat; a fight only keeps the caster's own ones up.
inline constexpr Rule kRules[] = {
    // ---- Warrior
    { .cls = kWarrior, .kind = Kind::Interrupt, .spell = "Pummel" },
    { .cls = kWarrior, .kind = Kind::Interrupt, .spell = "Shield Bash" },
    { .cls = kWarrior, .kind = Kind::Defensive, .spell = "Last Stand", .selfBelow = 25 },
    { .cls = kWarrior, .kind = Kind::Defensive, .spell = "Shield Wall", .roles = kRTank, .selfBelow = 30 },
    { .cls = kWarrior, .kind = Kind::Defensive, .spell = "Shield Block", .roles = kRTank, .selfBelow = 85, .powerAbove = 10, .onMe = true },
    { .cls = kWarrior, .kind = Kind::Form, .spell = "Defensive Stance", .roles = kRTank, .unless = "Defensive Stance" },
    { .cls = kWarrior, .kind = Kind::Form, .spell = "Berserker Stance", .roles = kRDps, .trees = kT2, .unless = "Berserker Stance" },
    { .cls = kWarrior, .kind = Kind::Taunt, .spell = "Taunt", .roles = kRTank, .onOther = true },
    { .cls = kWarrior, .kind = Kind::Taunt, .spell = "Mocking Blow", .roles = kRTank, .onOther = true },
    { .cls = kWarrior, .kind = Kind::Cooldown, .spell = "Bloodrage" },
    { .cls = kWarrior, .kind = Kind::Buff, .spell = "Battle Shout" },
    { .cls = kWarrior, .kind = Kind::Cooldown, .spell = "Death Wish", .roles = kRDps },
    { .cls = kWarrior, .kind = Kind::Cooldown, .spell = "Recklessness", .roles = kRDps, .targetBelow = 25 },
    { .cls = kWarrior, .kind = Kind::Aoe, .spell = "Sweeping Strikes", .minEnemies = 2, .self = true, .unless = "Sweeping Strikes" },
    { .cls = kWarrior, .kind = Kind::AoeThreat, .spell = "Thunder Clap", .roles = kRTank, .minEnemies = 2, .unless = "Thunder Clap" },
    { .cls = kWarrior, .kind = Kind::AoeThreat, .spell = "Demoralizing Shout", .roles = kRTank, .minEnemies = 2, .unless = "Demoralizing Shout;Demoralizing Roar" },
    { .cls = kWarrior, .kind = Kind::Attack, .spell = "Execute", .targetBelow = 20 },
    { .cls = kWarrior, .kind = Kind::Attack, .spell = "Overpower", .roles = kRDps },
    { .cls = kWarrior, .kind = Kind::Attack, .spell = "Shield Slam", .roles = kRTank },
    { .cls = kWarrior, .kind = Kind::Attack, .spell = "Revenge", .roles = kRTank },
    { .cls = kWarrior, .kind = Kind::Aoe, .spell = "Whirlwind", .minEnemies = 2 },
    { .cls = kWarrior, .kind = Kind::Attack, .spell = "Mortal Strike" },
    { .cls = kWarrior, .kind = Kind::Attack, .spell = "Bloodthirst" },
    { .cls = kWarrior, .kind = Kind::Attack, .spell = "Whirlwind", .roles = kRDps },
    { .cls = kWarrior, .kind = Kind::Attack, .spell = "Victory Rush" },
    { .cls = kWarrior, .kind = Kind::Threat, .spell = "Sunder Armor", .roles = kRTank, .stacks = 5 },
    { .cls = kWarrior, .kind = Kind::Dot, .spell = "Rend", .targetAbove = 40 },
    { .cls = kWarrior, .kind = Kind::Debuff, .spell = "Demoralizing Shout", .roles = kRTank, .targetAbove = 30, .unless = "Demoralizing Roar" },
    { .cls = kWarrior, .kind = Kind::Aoe, .spell = "Cleave", .minEnemies = 2, .powerAbove = 40 },
    { .cls = kWarrior, .kind = Kind::Attack, .spell = "Slam", .roles = kRDps, .trees = kT1, .powerAbove = 45 },
    { .cls = kWarrior, .kind = Kind::Attack, .spell = "Heroic Strike", .powerAbove = 45 },

    // ---- Paladin
    { .cls = kPaladin, .kind = Kind::Interrupt, .spell = "Rebuke" },
    { .cls = kPaladin, .kind = Kind::Interrupt, .spell = "Hammer of Justice" },
    { .cls = kPaladin, .kind = Kind::Defensive, .spell = "Divine Shield", .roles = kRHeal | kRDps, .selfBelow = 18, .unless = "Forbearance" },
    { .cls = kPaladin, .kind = Kind::Defensive, .spell = "Divine Protection", .roles = kRHeal | kRDps, .selfBelow = 18, .unless = "Forbearance" },
    { .cls = kPaladin, .kind = Kind::ThreatSelf, .spell = "Righteous Fury", .roles = kRTank },
    { .cls = kPaladin, .kind = Kind::Buff, .spell = "Devotion Aura", .roles = kRTank, .unless = "Retribution Aura;Concentration Aura;Fire Resistance Aura;Frost Resistance Aura;Shadow Resistance Aura" },
    { .cls = kPaladin, .kind = Kind::Buff, .spell = "Concentration Aura", .roles = kRHeal, .unless = "Retribution Aura;Devotion Aura;Fire Resistance Aura;Frost Resistance Aura;Shadow Resistance Aura" },
    { .cls = kPaladin, .kind = Kind::Buff, .spell = "Retribution Aura", .roles = kRDps, .unless = "Devotion Aura;Concentration Aura;Fire Resistance Aura;Frost Resistance Aura;Shadow Resistance Aura" },
    { .cls = kPaladin, .kind = Kind::Buff, .spell = "Blessing of Wisdom", .roles = kRHeal, .unless = "Greater Blessing of Wisdom;Blessing of Kings;Greater Blessing of Kings;Blessing of Might;Greater Blessing of Might" },
    { .cls = kPaladin, .kind = Kind::Buff, .spell = "Blessing of Kings", .roles = kRTank, .unless = "Greater Blessing of Kings;Blessing of Might;Greater Blessing of Might;Blessing of Wisdom;Greater Blessing of Wisdom" },
    { .cls = kPaladin, .kind = Kind::Buff, .spell = "Blessing of Might", .roles = kRDps | kRTank, .unless = "Greater Blessing of Might;Blessing of Kings;Greater Blessing of Kings;Blessing of Wisdom;Greater Blessing of Wisdom" },
    { .cls = kPaladin, .kind = Kind::Cooldown, .spell = "Avenging Wrath", .roles = kRDps, .unless = "Forbearance" },
    { .cls = kPaladin, .kind = Kind::AoeThreat, .spell = "Consecration", .roles = kRTank, .manaAbove = 25 },
    { .cls = kPaladin, .kind = Kind::Attack, .spell = "Judgement", .roles = kRTank | kRDps, .manaAbove = 10 },
    { .cls = kPaladin, .kind = Kind::Attack, .spell = "Hammer of Wrath", .targetBelow = 20 },
    { .cls = kPaladin, .kind = Kind::Threat, .spell = "Holy Shield", .roles = kRTank, .self = true },
    { .cls = kPaladin, .kind = Kind::Attack, .spell = "Holy Strike", .roles = kRTank | kRDps },
    { .cls = kPaladin, .kind = Kind::Attack, .spell = "Exorcism", .manaAbove = 30 },
    { .cls = kPaladin, .kind = Kind::Aoe, .spell = "Consecration", .roles = kRDps, .minEnemies = 3, .manaAbove = 40 },
    { .cls = kPaladin, .kind = Kind::Aoe, .spell = "Holy Wrath", .minEnemies = 3, .manaAbove = 50 },
    { .cls = kPaladin, .kind = Kind::Attack, .spell = "Holy Shock", .roles = kRDps, .manaAbove = 50 },

    // ---- Hunter
    { .cls = kHunter, .kind = Kind::Defensive, .spell = "Deterrence", .selfBelow = 30, .onMe = true },
    { .cls = kHunter, .kind = Kind::ThreatDrop, .spell = "Feign Death", .selfBelow = 25, .onMe = true },
    { .cls = kHunter, .kind = Kind::Buff, .spell = "Trueshot Aura" },
    { .cls = kHunter, .kind = Kind::Buff, .spell = "Aspect of the Hawk", .unless = "Aspect of the Monkey;Aspect of the Cheetah;Aspect of the Pack;Aspect of the Wild;Aspect of the Beast;Aspect of the Viper;Aspect of the Falcon" },
    { .cls = kHunter, .kind = Kind::Debuff, .spell = "Hunter's Mark", .targetAbove = 30 },
    { .cls = kHunter, .kind = Kind::Pet, .spell = "Mend Pet" },
    { .cls = kHunter, .kind = Kind::Cooldown, .spell = "Rapid Fire" },
    { .cls = kHunter, .kind = Kind::Cooldown, .spell = "Bestial Wrath", .trees = kT1 },
    { .cls = kHunter, .kind = Kind::Attack, .spell = "Mongoose Bite" },
    { .cls = kHunter, .kind = Kind::Attack, .spell = "Counterattack" },
    { .cls = kHunter, .kind = Kind::Attack, .spell = "Raptor Strike" },
    { .cls = kHunter, .kind = Kind::Aoe, .spell = "Multi-Shot", .minEnemies = 2 },
    { .cls = kHunter, .kind = Kind::Attack, .spell = "Aimed Shot", .manaAbove = 15 },
    { .cls = kHunter, .kind = Kind::Dot, .spell = "Serpent Sting", .targetAbove = 30, .manaAbove = 20 },
    { .cls = kHunter, .kind = Kind::Attack, .spell = "Arcane Shot", .manaAbove = 35 },

    // ---- Rogue
    { .cls = kRogue, .kind = Kind::Interrupt, .spell = "Kick" },
    { .cls = kRogue, .kind = Kind::Defensive, .spell = "Evasion", .selfBelow = 35, .onMe = true },
    { .cls = kRogue, .kind = Kind::Attack, .spell = "Ambush", .forms = kStealthed },
    { .cls = kRogue, .kind = Kind::Dot, .spell = "Garrote", .forms = kStealthed },
    { .cls = kRogue, .kind = Kind::Attack, .spell = "Cheap Shot", .forms = kStealthed },
    { .cls = kRogue, .kind = Kind::Cooldown, .spell = "Blade Flurry", .minEnemies = 2 },
    { .cls = kRogue, .kind = Kind::Cooldown, .spell = "Adrenaline Rush" },
    { .cls = kRogue, .kind = Kind::Attack, .spell = "Riposte" },
    { .cls = kRogue, .kind = Kind::Attack, .spell = "Slice and Dice", .targetAbove = 25, .combo = 2, .self = true, .unless = "Slice and Dice" },
    { .cls = kRogue, .kind = Kind::Dot, .spell = "Rupture", .trees = kT1 | kT3, .targetAbove = 40, .combo = 5 },
    { .cls = kRogue, .kind = Kind::Attack, .spell = "Eviscerate", .combo = 5 },
    { .cls = kRogue, .kind = Kind::Attack, .spell = "Eviscerate", .targetBelow = 25, .combo = 3 },
    { .cls = kRogue, .kind = Kind::Attack, .spell = "Ghostly Strike" },
    { .cls = kRogue, .kind = Kind::Attack, .spell = "Mutilate" },
    { .cls = kRogue, .kind = Kind::Attack, .spell = "Backstab", .onOther = true },
    { .cls = kRogue, .kind = Kind::Attack, .spell = "Hemorrhage" },
    { .cls = kRogue, .kind = Kind::Attack, .spell = "Sinister Strike" },

    // ---- Priest
    { .cls = kPriest, .kind = Kind::Interrupt, .spell = "Silence" },
    { .cls = kPriest, .kind = Kind::Defensive, .spell = "Desperate Prayer", .selfBelow = 30 },
    { .cls = kPriest, .kind = Kind::Defensive, .spell = "Power Word: Shield", .selfBelow = 45, .unless = "Weakened Soul;Power Word: Shield" },
    { .cls = kPriest, .kind = Kind::ThreatDrop, .spell = "Fade", .onMe = true },
    { .cls = kPriest, .kind = Kind::PartyBuff, .spell = "Power Word: Fortitude", .unless = "Prayer of Fortitude" },
    { .cls = kPriest, .kind = Kind::PartyBuff, .spell = "Divine Spirit", .unless = "Prayer of Spirit" },
    { .cls = kPriest, .kind = Kind::Buff, .spell = "Inner Fire" },
    { .cls = kPriest, .kind = Kind::Form, .spell = "Shadowform", .roles = kRDps, .trees = kT3, .forms = kNoForm },
    { .cls = kPriest, .kind = Kind::Dot, .spell = "Vampiric Embrace", .roles = kRDps },
    { .cls = kPriest, .kind = Kind::Dot, .spell = "Shadow Word: Pain", .targetAbove = 20, .manaAbove = 20 },
    { .cls = kPriest, .kind = Kind::Dot, .spell = "Devouring Plague", .targetAbove = 30, .manaAbove = 30 },
    { .cls = kPriest, .kind = Kind::Attack, .spell = "Mind Blast", .roles = kRDps, .manaAbove = 20 },
    { .cls = kPriest, .kind = Kind::Dot, .spell = "Holy Fire", .trees = kT1 | kT2, .forms = kNoForm, .targetAbove = 40, .manaAbove = 60 },
    { .cls = kPriest, .kind = Kind::Aoe, .spell = "Holy Nova", .forms = kNoForm, .minEnemies = 4, .manaAbove = 60 },
    { .cls = kPriest, .kind = Kind::Attack, .spell = "Mind Flay", .roles = kRDps, .trees = kT3 },
    { .cls = kPriest, .kind = Kind::Attack, .spell = "Smite", .forms = kNoForm, .manaAbove = 50 },

    // ---- Shaman
    { .cls = kShaman, .kind = Kind::Interrupt, .spell = "Earth Shock" },
    { .cls = kShaman, .kind = Kind::Buff, .spell = "Lightning Shield", .roles = kRDps },
    { .cls = kShaman, .kind = Kind::Attack, .spell = "Stormstrike" },
    { .cls = kShaman, .kind = Kind::Dot, .spell = "Flame Shock", .targetAbove = 30, .manaAbove = 30 },
    { .cls = kShaman, .kind = Kind::Aoe, .spell = "Chain Lightning", .minEnemies = 2, .manaAbove = 30 },
    { .cls = kShaman, .kind = Kind::Attack, .spell = "Earth Shock", .roles = kRDps, .manaAbove = 40 },
    { .cls = kShaman, .kind = Kind::Attack, .spell = "Lightning Bolt", .trees = kT1 | kT3, .manaAbove = 40 },

    // ---- Mage
    { .cls = kMage, .kind = Kind::Interrupt, .spell = "Counterspell" },
    { .cls = kMage, .kind = Kind::Defensive, .spell = "Ice Block", .selfBelow = 15 },
    { .cls = kMage, .kind = Kind::Defensive, .spell = "Ice Barrier", .selfBelow = 80, .unless = "Ice Barrier" },
    { .cls = kMage, .kind = Kind::Defensive, .spell = "Mana Shield", .selfBelow = 35, .manaAbove = 40, .unless = "Mana Shield;Ice Barrier" },
    { .cls = kMage, .kind = Kind::PartyBuff, .spell = "Arcane Intellect", .unless = "Arcane Brilliance" },
    { .cls = kMage, .kind = Kind::Buff, .spell = "Mage Armor", .trees = kT1 | kT2, .unless = "Ice Armor;Frost Armor" },
    { .cls = kMage, .kind = Kind::Buff, .spell = "Ice Armor", .unless = "Mage Armor;Frost Armor" },
    { .cls = kMage, .kind = Kind::Buff, .spell = "Frost Armor", .unless = "Mage Armor;Ice Armor" },
    { .cls = kMage, .kind = Kind::Mana, .spell = "Evocation", .manaBelow = 10 },
    { .cls = kMage, .kind = Kind::Cooldown, .spell = "Arcane Power", .trees = kT1 },
    { .cls = kMage, .kind = Kind::Cooldown, .spell = "Combustion", .trees = kT2 },
    { .cls = kMage, .kind = Kind::Cooldown, .spell = "Presence of Mind" },
    { .cls = kMage, .kind = Kind::Aoe, .spell = "Blast Wave", .minEnemies = 3 },
    { .cls = kMage, .kind = Kind::Aoe, .spell = "Blizzard", .minEnemies = 4, .manaAbove = 30, .ground = true },
    { .cls = kMage, .kind = Kind::Aoe, .spell = "Arcane Explosion", .minEnemies = 4 },
    { .cls = kMage, .kind = Kind::Attack, .spell = "Fire Blast", .targetBelow = 15 },
    { .cls = kMage, .kind = Kind::Attack, .spell = "Fireball", .trees = kT2 },
    { .cls = kMage, .kind = Kind::Attack, .spell = "Frostbolt", .trees = kT1 | kT3 },
    { .cls = kMage, .kind = Kind::Attack, .spell = "Fireball" },
    { .cls = kMage, .kind = Kind::Attack, .spell = "Fire Blast" },

    // ---- Warlock
    { .cls = kWarlock, .kind = Kind::Defensive, .spell = "Death Coil", .selfBelow = 30 },
    { .cls = kWarlock, .kind = Kind::Buff, .spell = "Demon Armor", .unless = "Fel Armor" },
    { .cls = kWarlock, .kind = Kind::Buff, .spell = "Demon Skin", .unless = "Demon Armor;Fel Armor" },
    { .cls = kWarlock, .kind = Kind::Pet, .spell = "Health Funnel" },
    { .cls = kWarlock, .kind = Kind::Mana, .spell = "Life Tap", .manaBelow = 25 },
    { .cls = kWarlock, .kind = Kind::Aoe, .spell = "Rain of Fire", .minEnemies = 4, .manaAbove = 30, .ground = true },
    { .cls = kWarlock, .kind = Kind::Attack, .spell = "Shadowburn", .targetBelow = 10 },
    { .cls = kWarlock, .kind = Kind::Dot, .spell = "Curse of Agony", .targetAbove = 30, .unless = "Curse of the Elements;Curse of Recklessness;Curse of Tongues;Curse of Weakness;Curse of Doom;Curse of Exhaustion" },
    { .cls = kWarlock, .kind = Kind::Dot, .spell = "Corruption", .targetAbove = 25 },
    { .cls = kWarlock, .kind = Kind::Dot, .spell = "Siphon Life", .targetAbove = 40 },
    { .cls = kWarlock, .kind = Kind::Dot, .spell = "Immolate", .targetAbove = 25 },
    { .cls = kWarlock, .kind = Kind::Attack, .spell = "Conflagrate" },
    { .cls = kWarlock, .kind = Kind::Attack, .spell = "Shadow Bolt" },

    // ---- Druid
    { .cls = kDruid, .kind = Kind::Interrupt, .spell = "Bash", .forms = kBear },
    { .cls = kDruid, .kind = Kind::Defensive, .spell = "Barkskin", .forms = kNoForm | kMoonkin, .selfBelow = 40 },
    { .cls = kDruid, .kind = Kind::Defensive, .spell = "Frenzied Regeneration", .forms = kBear, .selfBelow = 40, .powerAbove = 20 },
    { .cls = kDruid, .kind = Kind::PartyBuff, .spell = "Mark of the Wild", .forms = kNoForm | kMoonkin, .unless = "Gift of the Wild" },
    { .cls = kDruid, .kind = Kind::Buff, .spell = "Thorns", .roles = kRTank | kRDps, .forms = kNoForm | kMoonkin },
    { .cls = kDruid, .kind = Kind::Buff, .spell = "Omen of Clarity", .forms = kNoForm | kMoonkin },
    { .cls = kDruid, .kind = Kind::Mana, .spell = "Innervate", .roles = kRHeal, .forms = kNoForm, .manaBelow = 20 },
    { .cls = kDruid, .kind = Kind::Form, .spell = "Dire Bear Form", .roles = kRTank, .forms = kNoForm },
    { .cls = kDruid, .kind = Kind::Form, .spell = "Bear Form", .roles = kRTank, .forms = kNoForm },
    { .cls = kDruid, .kind = Kind::Form, .spell = "Cat Form", .roles = kRDps, .trees = kT2, .forms = kNoForm },
    { .cls = kDruid, .kind = Kind::Form, .spell = "Moonkin Form", .roles = kRDps, .trees = kT1, .forms = kNoForm },
    { .cls = kDruid, .kind = Kind::Taunt, .spell = "Growl", .roles = kRTank, .forms = kBear, .onOther = true },
    { .cls = kDruid, .kind = Kind::Cooldown, .spell = "Enrage", .roles = kRTank, .forms = kBear, .targetAbove = 50 },
    { .cls = kDruid, .kind = Kind::AoeThreat, .spell = "Demoralizing Roar", .roles = kRTank, .forms = kBear, .minEnemies = 2, .unless = "Demoralizing Roar;Demoralizing Shout" },
    { .cls = kDruid, .kind = Kind::AoeThreat, .spell = "Swipe", .roles = kRTank, .forms = kBear, .minEnemies = 2 },
    { .cls = kDruid, .kind = Kind::Debuff, .spell = "Faerie Fire", .targetAbove = 50 },
    { .cls = kDruid, .kind = Kind::Attack, .spell = "Maul", .forms = kBear, .powerAbove = 15 },
    { .cls = kDruid, .kind = Kind::Attack, .spell = "Ravage", .forms = kStealthed },
    { .cls = kDruid, .kind = Kind::Dot, .spell = "Rip", .forms = kCat, .targetAbove = 35, .combo = 5 },
    { .cls = kDruid, .kind = Kind::Attack, .spell = "Ferocious Bite", .forms = kCat, .combo = 5 },
    { .cls = kDruid, .kind = Kind::Dot, .spell = "Rake", .forms = kCat, .targetAbove = 25 },
    { .cls = kDruid, .kind = Kind::Attack, .spell = "Shred", .forms = kCat, .onOther = true },
    { .cls = kDruid, .kind = Kind::Attack, .spell = "Claw", .forms = kCat },
    { .cls = kDruid, .kind = Kind::Dot, .spell = "Insect Swarm", .forms = kNoForm | kMoonkin, .targetAbove = 30, .manaAbove = 40 },
    { .cls = kDruid, .kind = Kind::Dot, .spell = "Moonfire", .forms = kNoForm | kMoonkin, .targetAbove = 20, .manaAbove = 40 },
    { .cls = kDruid, .kind = Kind::Aoe, .spell = "Hurricane", .forms = kNoForm | kMoonkin, .minEnemies = 4, .manaAbove = 40, .ground = true },
    { .cls = kDruid, .kind = Kind::Attack, .spell = "Starfire", .roles = kRDps, .forms = kNoForm | kMoonkin, .targetAbove = 30, .manaAbove = 20 },
    { .cls = kDruid, .kind = Kind::Attack, .spell = "Wrath", .forms = kNoForm | kMoonkin, .manaAbove = 40 },
};

// The seal a paladin keeps up: the first known one of the role.
struct SealRule
{
    std::uint8_t roles;
    std::string_view spell;
};

inline constexpr SealRule kSeals[] = {
    { kRTank, "Seal of Fury" },
    { kRDps, "Seal of Command" },
    { kRHeal, "Seal of Wisdom" },
    { kRTank | kRDps, "Seal of Righteousness" },
};

enum class HealKind : std::uint8_t { Direct, Hot, Shield, Group, Emergency };

// In order of preference; `below` is the health percent of the one to heal.
struct HealRule
{
    ClassId cls;
    HealKind kind;
    std::string_view spell;
    std::uint8_t below;
    std::uint8_t hurt = 0;             // Group: how many members below `below` it needs
    std::string_view unless = {};
    bool cooldown = false;
};

inline constexpr HealRule kHeals[] = {
    { kPriest, HealKind::Shield, "Power Word: Shield", 40, 0, "Weakened Soul;Power Word: Shield" },
    { kPriest, HealKind::Direct, "Flash Heal", 40 },
    { kPriest, HealKind::Group, "Prayer of Healing", 70, 3 },
    { kPriest, HealKind::Direct, "Greater Heal", 60 },
    { kPriest, HealKind::Hot, "Renew", 88, 0, "Renew" },
    { kPriest, HealKind::Direct, "Flash Heal", 70 },
    { kPriest, HealKind::Direct, "Heal", 75 },
    { kPriest, HealKind::Direct, "Lesser Heal", 75 },

    { kPaladin, HealKind::Emergency, "Lay on Hands", 12, 0, "", true },
    { kPaladin, HealKind::Direct, "Holy Shock", 45 },
    { kPaladin, HealKind::Direct, "Holy Light", 50 },
    { kPaladin, HealKind::Direct, "Flash of Light", 88 },
    { kPaladin, HealKind::Direct, "Holy Light", 70 },

    { kShaman, HealKind::Direct, "Lesser Healing Wave", 40 },
    { kShaman, HealKind::Group, "Chain Heal", 75, 2 },
    { kShaman, HealKind::Direct, "Healing Wave", 75 },

    { kDruid, HealKind::Emergency, "Swiftmend", 45 },
    { kDruid, HealKind::Hot, "Regrowth", 55, 0, "Regrowth" },
    { kDruid, HealKind::Hot, "Rejuvenation", 88, 0, "Rejuvenation" },
    { kDruid, HealKind::Direct, "Healing Touch", 70 },
};

// Bits of the dispel kinds a cure removes.
enum CureBit : std::uint8_t { kCureMagic = 1, kCureCurse = 2, kCureDisease = 4, kCurePoison = 8 };

struct CureRule
{
    ClassId cls;
    std::uint8_t mask;
    std::string_view spell;
    std::string_view unless = {};
};

inline constexpr CureRule kCures[] = {
    { kPriest, kCureMagic, "Dispel Magic" },
    { kPriest, kCureDisease, "Abolish Disease", "Abolish Disease" },
    { kPriest, kCureDisease, "Cure Disease", "Abolish Disease" },
    { kPaladin, kCureMagic | kCureDisease | kCurePoison, "Cleanse" },
    { kPaladin, kCureDisease | kCurePoison, "Purify" },
    { kShaman, kCurePoison, "Cure Poison" },
    { kShaman, kCureDisease, "Cure Disease" },
    { kMage, kCureCurse, "Remove Lesser Curse" },
    { kDruid, kCureCurse, "Remove Curse" },
    { kDruid, kCurePoison, "Abolish Poison", "Abolish Poison" },
    { kDruid, kCurePoison, "Cure Poison", "Abolish Poison" },
};

// Which dispel kinds the two switches allow.
inline std::uint8_t CureMask(std::uint32_t features)
{
    return std::uint8_t(((features & kDispel) ? kCureMagic : 0)
        | ((features & kCleanse) ? (kCureCurse | kCureDisease | kCurePoison) : 0));
}

struct RaiseRule
{
    ClassId cls;
    std::string_view spell;
};

inline constexpr RaiseRule kRaises[] = {
    { kPriest, "Resurrection" }, { kPaladin, "Redemption" }, { kShaman, "Ancestral Spirit" }, { kDruid, "Revive" },
};

// The index of the smallest rank whose heal covers the deficit, never below a third of the strongest; `heals` ascending by
// rank. Without mana management the highest rank.
template <class Heals>
int FittingRank(Heals const& heals, int deficit, bool fit)
{
    int const last = int(heals.size()) - 1;
    if (!fit || last < 0)
        return last;
    for (int i = 0; i <= last; ++i)
        if (heals[i] >= deficit && heals[i] * 3 >= heals[last])
            return i;
    return last;
}

// One member a healer looks at. The lowest score is healed first; a life in danger goes before every duty.
// What a shaman's key press puts down where no totem stands. The host asks the spell itself for its slot, so any totem the
// player chose keeps its place.
struct TotemRule
{
    std::string_view spell;
    std::uint8_t roles = kRAny;
    std::uint8_t trees = kTAny;
};

inline constexpr TotemRule kTotems[] = {
    { "Strength of Earth Totem", kRAny, kT2 },
    { "Stoneskin Totem" },
    { "Mana Spring Totem" },
    { "Healing Stream Totem" },
    { "Searing Totem", kRTank | kRDps },
    { "Windfury Totem", kRAny, kT2 },
    { "Grace of Air Totem", kRAny, kT2 },
};

// Below how much health of the one in need a key press leaves the form to heal; 0: the form stays.
inline int LeaveFormBelow(std::uint8_t cls, Role role, std::uint8_t form)
{
    if (role == Role::Tank)
        return 0;
    if (cls == kPriest)
        return form == kShadow ? 51 : 0;
    if (cls == kDruid && form != kNoForm && form != kStealthed)
        return role == Role::Healer ? 75 : 51;
    return 0;
}

// Below how much health a character that is no healer looks after itself.
inline int OwnHealBelow(std::uint8_t cls, Role role, bool press, int critical)
{
    return press && role == Role::Dps && (cls == kPriest || cls == kDruid) ? 51 : critical;
}

struct HurtMember
{
    int hp = 100;          // percent
    bool duty = false;     // the plan gave this healer to the member or its subgroup
    bool tank = false;
};

inline constexpr int kCriticalHp = 30;

inline int HealScore(HurtMember const& m)
{
    if (m.hp < kCriticalHp)
        return m.hp - 1000 - (m.tank ? 15 : 0);
    return m.hp - (m.duty ? 25 : 0) - (m.tank ? 8 : 0);
}
}
