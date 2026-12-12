#pragma once

#include "Combat/LazyKey.h"
#include "TbSelfControlPure.h"

namespace TortoiseBots::self
{
// Apply opt-outs before ranking actions, including off-GCD weaves. The normal picker can then select its next legal action.
inline void ApplyFeatures(LazyKey::Input& in, Features const& options)
{
    using namespace LazyKey::Id;
    auto skip = [&](std::initializer_list<std::uint32_t> ids)
    {
        in.unusable.insert(in.unusable.end(), ids.begin(), ids.end());
    };
    if (!options.healself)
        skip({LayOnHands, FrenziedRegeneration});
    if (!options.heal)
        skip({MendPet, HolyLight, FlashOfLight, LayOnHands, Renew, LesserHeal, Heal, FlashHeal, GreaterHeal,
              PrayerOfHealing, HealingWave, LesserHealingWave, ChainHeal, Rejuvenation, HealingTouch, Regrowth, Swiftmend});
    if (!options.autobuff)
        skip({BattleShout, BlessingOfMight, BlessingOfWisdom, DevotionAura, RetributionAura, AspectOfTheHawk,
              AspectOfTheMonkey, TrueshotAura, InnerFire, PowerWordFortitude, LightningShield, RockbiterWeapon,
              FlametongueWeapon, WindfuryWeapon, ArcaneIntellect, FrostArmor, IceArmor, MageArmor, MarkOfTheWild, Thorns});
    if (!options.autodefense)
        skip({ShieldBlock, LastStand, HolyShield, DivineShield, Evasion, PsychicScream, IceBarrier, FrostNova, FrenziedRegeneration});
    if (!options.combat)
        skip({Bloodrage, BattleStance, DefensiveStance, Shadowform, SearingTotem, PsychicScream, FrostNova,
              CatForm, BearForm, DireBearForm, MoonkinForm, Enrage, RighteousFury});
    if (!options.cooldowns)
        skip({SweepingStrikes, RapidFire, BestialWrath, AdrenalineRush, BladeFlurry, ColdBlood, ElementalMastery,
              ShamanSwiftness, Combustion, ArcanePower, PresenceOfMind, DruidSwiftness});
    if (!options.manamanagement)
        skip({Evocation, ManaSpringTotem});
    if (!options.threat)
        skip({RighteousFury, SunderArmor, Revenge, ShieldSlam});
    if (!options.aoeaggro && in.role == LazyKey::Role::Tank)
        skip({DemoralizingShout, DemoralizingRoar, ThunderClap, Consecration, Swipe, Cleave});
    if (!options.dotmanagement)
        skip({Rend, SerpentSting, Rupture, ShadowWordPain, HolyFire, FlameShock, Moonfire, Rake, Rip, InsectSwarm});
    if (!options.autoattack)
        skip({Shoot, AutoShot, HeroicStrike, Cleave, Maul, RaptorStrike});
    if (!options.pet)
        skip({MendPet, BestialWrath});
    in.allow_self_heal = options.heal && options.healself;
    if (!options.healgroup || !options.healself)
        skip({PrayerOfHealing, ChainHeal});
    if (!options.healraid)
        skip({ChainHeal});
    if (!options.taunt)
        skip({Taunt, Growl});
    if (!options.interrupt && (in.target_casting || in.target_interruptible))
    {
        in.target_interruptible = false;
        skip({Kick, Bash, Pummel, ShieldBash, Silence, EarthShock, Counterspell, HammerOfJustice});
    }
    if (!options.aoe)
        skip({Cleave, Whirlwind, ThunderClap, SweepingStrikes, DemoralizingShout, Consecration, MultiShot,
              BladeFlurry, PsychicScream, ChainLightning, ArcaneExplosion, FrostNova, Swipe, DemoralizingRoar});
}
}
