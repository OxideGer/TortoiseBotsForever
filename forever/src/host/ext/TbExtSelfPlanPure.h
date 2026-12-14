// The raid plan of the assistance, without the core: who heals whom, who interrupts, when damage waits for threat, and the
// encounter rules this server's ai_boss_tactic table lacks. Standalone test: forever/tools/test_ext_self_plan.cpp.
#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace TortoiseBots::ext::self
{
struct PlanTank
{
    std::uint64_t id = 0;
    bool main = false;
    int enemies = 0;       // creatures on this tank
};

// What one healer looks after first. Both empty: everybody.
struct HealDuty
{
    std::uint64_t healer = 0;
    std::uint64_t tank = 0;
    std::uint8_t groups = 0;   // bit 0 = subgroup 1
};

enum class HealPlan : std::uint8_t { Party, Raid, Patchwerk };

// `healers` and `tanks` in group order, the main tank marked. `groupsPresent` has one bit per subgroup with living members.
inline std::vector<HealDuty> Distribute(std::vector<std::uint64_t> const& healers, std::vector<PlanTank> tanks,
    std::uint8_t groupsPresent, HealPlan plan)
{
    std::vector<HealDuty> duties;
    for (std::uint64_t healer : healers)
        duties.push_back(HealDuty{ healer, 0, 0 });
    if (duties.empty())
        return duties;
    std::stable_sort(tanks.begin(), tanks.end(), [](PlanTank const& a, PlanTank const& b)
    {
        if (a.main != b.main)
            return a.main;
        return (a.enemies > 0) > (b.enemies > 0);
    });
    if (plan == HealPlan::Party)
    {
        if (!tanks.empty())
            duties[0].tank = tanks[0].id;
        return duties;
    }

    std::size_t const count = duties.size();
    std::size_t const share = plan == HealPlan::Patchwerk ? 6 : 3;
    // A raid with one or two healers keeps them on the main tank; from three on the group share is never empty.
    std::size_t const forGroups = tanks.empty() ? count : count < 3 ? 0 : std::max<std::size_t>(1, (count + share / 2) / share);
    std::size_t const forTanks = count - forGroups;
    std::size_t next = 0;
    if (!tanks.empty())
    {
        for (; next < forTanks && next < 2; ++next)
            duties[next].tank = tanks[0].id;
        if (tanks.size() > 1)
        {
            if (plan == HealPlan::Patchwerk)
            {
                // Hateful Strike meets the other tanks: they share every remaining tank healer.
                for (std::size_t i = 0; next < forTanks; ++next, ++i)
                    duties[next].tank = tanks[1 + i % (tanks.size() - 1)].id;
            }
            else
            {
                for (std::size_t i = 1; i < tanks.size() && next < forTanks; ++i, ++next)
                    duties[next].tank = tanks[i].id;
            }
        }
    }
    std::vector<int> groups;
    for (int g = 0; g < 8; ++g)
        if (groupsPresent & (1u << g))
            groups.push_back(g);
    std::size_t const left = count - next;
    if (!left || groups.empty())
        return duties;
    for (std::size_t i = 0; i < std::max(left, groups.size()); ++i)
        duties[next + i % left].groups |= std::uint8_t(1u << groups[i % groups.size()]);
    return duties;
}

inline std::string GroupsWord(std::uint8_t groups)
{
    if (!groups)
        return "-";
    std::string out = "G";
    for (int g = 0; g < 8; ++g)
        if (groups & (1u << g))
            out += char('1' + g);
    return out;
}

// One member in group order; ready: alive, spell known and off cooldown, in reach, same selected target.
struct Kicker
{
    std::uint64_t id = 0;
    bool ready = false;
};

inline std::uint64_t KickLead(std::vector<Kicker> const& kickers)
{
    for (Kicker const& kicker : kickers)
        if (kicker.ready)
            return kicker.id;
    return 0;
}

inline constexpr std::uint32_t kKickBackupMs = 700;

// The lead interrupts at once. Everybody else waits: a normal cast is theirs in its last 700 ms, a channel is not.
inline bool MayKick(std::uint64_t self, std::uint64_t lead, bool channel, std::uint32_t remainingMs)
{
    if (!lead || lead == self)
        return true;
    return !channel && remainingMs <= kKickBackupMs;
}

// Damage dealers start no new attack from 90 percent of the highest off-tank threat on.
inline bool ThreatHold(double own, double highestOffTank)
{
    return highestOffTank > 0.0 && own * 100.0 >= highestOffTank * 90.0;
}

enum class RuleKind : std::uint8_t
{
    KillFirst,     // `target`, lowest priority number first
    KeepAura,      // a member carrying `spell` is not cleansed
    CleanseNow,    // `spell` on a member goes before other cures
    HoldMelee,     // no new melee attack on a target wearing `spell`
    HoldSpell,     // no new harmful spell on a target wearing `spell`
    LeaveAlone,    // damage dealers spare `target` while the boss lives
    Freeze         // a member carrying `spell` does nothing
};

struct ExtraRule
{
    std::uint32_t map;
    std::uint32_t boss;
    RuleKind kind;
    std::uint32_t target;
    std::uint32_t spell;
    std::uint8_t priority;
    std::string_view source;
};

// Encounters without rows in forever/sql/world. Every entry names where the id comes from: `sql` files are data/sql/world (the
// upstream table, not applied on this core), `scripts` files src/server/scripts/Custom/Classic/instances unless a path says
// otherwise, `abilities` is data/boss/boss_abilities.csv. They live here and not in ai_boss_tactic, so no bot changes its
// behaviour.
inline constexpr ExtraRule kExtraRules[] = {
    // Molten Core
    { 409, 12118, RuleKind::KillFirst, 12119, 0, 1, "sql 20261028150000 (Flamewaker Protector, Dominate Mind)" },
    { 409, 12259, RuleKind::KillFirst, 11661, 0, 1, "scripts molten_core/classic_molten_core.h (Flamewaker)" },
    { 409, 12259, RuleKind::CleanseNow, 0, 19716, 0, "scripts molten_core/classic_boss_gehennas.cpp (Gehennas' Curse)" },
    { 409, 12057, RuleKind::KeepAura, 0, 19496, 0, "EasternKingdoms/BlackrockMountain/MoltenCore/boss_garr.cpp (Magma Shackles, back every 10-15 s)" },
    { 409, 12264, RuleKind::CleanseNow, 0, 19713, 0, "scripts molten_core/classic_boss_shazzrah.cpp (Shazzrah's Curse)" },
    { 409, 12098, RuleKind::KillFirst, 11662, 0, 1, "sql 20261028150000 (Flamewaker Priest, Dark Mending)" },
    { 409, 11988, RuleKind::LeaveAlone, 11672, 0, 0, "scripts molten_core/classic_molten_core.h (Core Rager)" },
    { 409, 12018, RuleKind::KillFirst, 11663, 0, 1, "sql 20261028150000 (Flamewaker Healer)" },
    { 409, 12018, RuleKind::KillFirst, 11664, 0, 2, "scripts molten_core/classic_molten_core.h (Flamewaker Elite)" },
    { 409, 12018, RuleKind::HoldSpell, 0, 20619, 0, "scripts molten_core/classic_boss_majordomo_executus.cpp (Magic Reflection)" },
    { 409, 12018, RuleKind::HoldMelee, 0, 21075, 0, "scripts molten_core/classic_boss_majordomo_executus.cpp (Damage Shield)" },
    { 409, 11502, RuleKind::KillFirst, 12143, 0, 1, "scripts molten_core/classic_boss_ragnaros.cpp (Son of Flame)" },
    // Blackwing Lair
    { 469, 11583, RuleKind::KillFirst, 14605, 0, 1, "abilities bwl 11583 (Bone Construct)" },
    { 469, 11583, RuleKind::CleanseNow, 0, 22687, 0, "scripts blackwing_lair/classic_boss_nefarian.cpp (Veil of Shadow)" },
    // Zul'Gurub
    { 309, 14507, RuleKind::KillFirst, 11373, 0, 1, "scripts zulgurub/classic_boss_venoxis.cpp (Razzashi Cobra)" },
    { 309, 14510, RuleKind::KillFirst, 15041, 0, 1, "sql 20261103020000 (Spawn of Marli)" },
    { 309, 14510, RuleKind::CleanseNow, 0, 24111, 0, "sql 20261103020000 (Corrosive Poison)" },
    { 309, 11382, RuleKind::Freeze, 0, 24314, 0, "sql 20261103020000 (Threatening Gaze)" },
    { 309, 11380, RuleKind::KillFirst, 14987, 0, 1, "sql 20261105234000 (Powerful Healing Ward)" },
    { 309, 11380, RuleKind::KillFirst, 15112, 0, 2, "sql 20261105234000 (Brain Wash Totem)" },
    { 309, 11380, RuleKind::CleanseNow, 0, 17172, 0, "sql 20261103020000 (Hex)" },
    { 309, 11380, RuleKind::KeepAura, 0, 24306, 0, "sql 20261103020000 (Delusions of Jin'do)" },
    { 309, 14834, RuleKind::KeepAura, 0, 24321, 0, "sql 20261103020000 (Poisonous Blood)" },
    { 309, 14834, RuleKind::CleanseNow, 0, 24687, 0, "sql 20261103020000 (Aspect of Jeklik)" },
    // Ruins of Ahn'Qiraj
    { 509, 15340, RuleKind::KillFirst, 15527, 0, 1, "sql 20261104150000 (Mana Fiend)" },
    { 509, 15369, RuleKind::KillFirst, 15555, 0, 1, "sql 20261028120000 (Hive'Zara Larva)" },
    { 509, 15369, RuleKind::KillFirst, 15934, 0, 2, "sql 20261104150000 (Hive'Zara Hornet)" },
    // Temple of Ahn'Qiraj
    { 531, 15516, RuleKind::KillFirst, 15984, 0, 1, "abilities aq40 15516 (Sartura's Royal Guard)" },
    { 531, 15589, RuleKind::KillFirst, 15726, 0, 1, "abilities aq40 15589 (Eye Tentacle)" },
    { 531, 15727, RuleKind::KillFirst, 15334, 0, 1, "abilities aq40 15727 (Giant Eye Tentacle)" },
    { 531, 15727, RuleKind::KillFirst, 15726, 0, 2, "abilities aq40 15727 (Eye Tentacle)" },
    // Naxxramas
    { 533, 15952, RuleKind::KillFirst, 16486, 0, 1, "scripts naxxramas/classic_boss_maexxna.cpp (Web Wrap)" },
    { 533, 15952, RuleKind::KillFirst, 17055, 0, 2, "scripts naxxramas/classic_boss_maexxna.cpp (Spiderling)" },
};

// Patchwerk's threat rule is a server row; only the healer split asks for him.
inline constexpr std::uint32_t kPatchwerk = 16028;
}
