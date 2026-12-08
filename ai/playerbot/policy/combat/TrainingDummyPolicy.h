#pragma once

// TrainingDummyPolicy - pure rules for the training dummies bots must leave alone.
//
// A dummy is a stationary target that never dies (or takes a very long time to): a bot that picks one on its own
// stands in a capital and hits it for good. The rule is simple: bots never pick a dummy as an attacker, a target
// or a grind target by themselves; it is attacked only on an explicit order (a GM or commander `attack`, or the
// bench's spell trial, which orders its bot onto a dummy it summoned).
//
// What a dummy is on Forever (read-only DB check on a test box, creature_template + creature):
//   176443 "Dummy"                  Stormwind gate, Orgrimmar, Eastern Kingdoms / Kalimdor; unit_flags 0, attackable
//   177469 "Boss Dummy"             Stormwind (and Kalimdor); unit_flags 0, attackable
//   5652   "Practice Dummy"         Undercity; unit_flags IMMUNE_TO_PC (256), SmartAI, idle movement
//   4952   "Theramore Combat Dummy" Dustwallow; script npc_training_dummy
//   16211  "Naxxramas Combat Dummy" Naxxramas
// Every spawn has MovementType 0 (idle) and no movement template. The old list held 190013-190015 (cmangos) and
// 50514-50516 (Turtle); on Forever those are Ruby Dragon Egg, Initiate Radiya, Ohn Meluun, Demolitions Tester,
// Garon Grey and Gilnean Refugee, ordinary retail NPCs, so they are no dummies here and are gone.
//
// Unit* glue lives in AttackersValue.cpp (IsTrainingDummyUnit, IgnoreTarget); everything here is plain data so it is
// tested on its own (tools/test_training_dummy_policy.cpp).

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace ai
{
    // Creature entries that are dummies whatever their name or movement says.
    inline constexpr uint32_t kTrainingDummyEntries[] = { 176443, 177469, 5652, 4952, 16211 };

    inline bool TrainingDummyListed(uint32_t entry)
    {
        for (uint32_t const listed : kTrainingDummyEntries)
            if (listed == entry)
                return true;
        return false;
    }

    // True when `name` holds `needle`, ignoring ASCII case.
    inline bool TrainingDummyNameHas(std::string_view name, std::string_view needle)
    {
        if (needle.empty() || name.size() < needle.size())
            return false;
        for (size_t start = 0; start + needle.size() <= name.size(); ++start)
        {
            size_t i = 0;
            for (; i < needle.size(); ++i)
            {
                char a = name[start + i];
                char b = needle[i];
                if (a >= 'A' && a <= 'Z')
                    a = char(a - 'A' + 'a');
                if (b >= 'A' && b <= 'Z')
                    b = char(b - 'A' + 'a');
                if (a != b)
                    break;
            }
            if (i == needle.size())
                return true;
        }
        return false;
    }

    // The template name says "dummy" in one of the three trainer spellings.
    inline bool TrainingDummyNameMatches(std::string_view name)
    {
        return TrainingDummyNameHas(name, "Training Dummy") || TrainingDummyNameHas(name, "Target Dummy") ||
            TrainingDummyNameHas(name, "Boss Dummy");
    }

    // A creature is a training dummy when its entry is listed, or when its name says so AND it cannot move
    // (`immobile`: stationary by default movement, rooted, or a dummy script). A named creature that walks is a mob.
    inline bool IsTrainingDummy(uint32_t entry, std::string_view name, bool immobile)
    {
        if (TrainingDummyListed(entry))
            return true;
        return immobile && TrainingDummyNameMatches(name);
    }

    // True when bots must pass over this unit on their own: a dummy nobody ordered them onto. `orderedTarget` is
    // the bot's explicit attack target (set by every attack order, AttackAction.cpp CommitExplicitAttackTarget).
    inline bool IgnoreTrainingDummy(bool isDummy, bool orderedTarget)
    {
        return isDummy && !orderedTarget;
    }
}
