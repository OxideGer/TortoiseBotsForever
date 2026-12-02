// Standalone test of the PURE half of `.tb gearup` (forever/src/host/cmd/TbGearupPure.h):
//   g++ -std=c++17 -O1 -Wall -Wextra -I. forever/tools/test_gearup_pure.cpp -o /tmp/test_gearup_pure && /tmp/test_gearup_pure
//
// It pins the four choices the command makes without a server: the role stat weights, the class/level proficiency gate, the blue-before-
// green quality order and the item-id tie-break, and the level cap (stored and derived required level).
#include "forever/src/host/cmd/TbGearupPure.h"

#include <cstdio>
#include <string>
#include <vector>

namespace g = TortoiseBots::gearup;

namespace
{
int g_checks = 0;
int g_fail = 0;

#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_fail; std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)

// The core's values, kept local so this test stays a one-header build.
constexpr uint8_t kArmor = 4;
constexpr uint8_t kCloth = 1, kLeather = 2, kMail = 3, kPlate = 4, kShield = 6;
constexpr uint8_t kChest = 5, kOffhand = 16;
constexpr uint8_t kInvShield = 14, kInvHoldable = 23;

g::Candidate Make(uint32_t id, uint8_t quality, uint16_t ilvl, uint8_t required, uint8_t invType,
                  uint8_t itemClass, uint8_t subClass, int32_t score = 0)
{
    g::Candidate c;
    c.itemId = id;
    c.quality = quality;
    c.itemLevel = ilvl;
    c.requiredLevel = required;
    c.inventoryType = invType;
    c.itemClass = itemClass;
    c.subClass = subClass;
    c.score = score;
    return c;
}

g::Context Slot(uint8_t playerClass, g::Role role, uint32_t level, uint8_t slot, bool dual = false, bool twoHand = false)
{
    g::Context c;
    c.playerClass = playerClass;
    c.role = role;
    c.level = level;
    c.slot = slot;
    c.canDualWield = dual;
    c.mainHandIsTwoHanded = twoHand;
    return c;
}

void TestRoleWeights()
{
    g::ItemFacts stamina;
    stamina.Add(g::StatStamina, 20);
    g::ItemFacts intellect;
    intellect.Add(g::StatIntellect, 20);
    g::ItemFacts spirit;
    spirit.Add(g::StatSpirit, 20);
    g::ItemFacts strength;
    strength.Add(g::StatStrength, 20);
    g::ItemFacts spellPower;
    spellPower.Add(g::StatSpellPower, 20);
    g::ItemFacts defence;
    defence.Add(g::StatDefense, 20);

    // Tank: stamina and defence beat a damage stat.
    CHECK(g::ScoreItem(stamina, g::Role::Tank) > g::ScoreItem(strength, g::Role::Tank));
    CHECK(g::ScoreItem(defence, g::Role::Tank) > g::ScoreItem(strength, g::Role::Tank));
    // Healer: intellect and spirit, not strength.
    CHECK(g::ScoreItem(intellect, g::Role::Healer) > g::ScoreItem(stamina, g::Role::Healer));
    CHECK(g::ScoreItem(spirit, g::Role::Healer) > 0);
    CHECK(g::ScoreItem(strength, g::Role::Healer) == 0);
    // Melee: strength beats intellect.
    CHECK(g::ScoreItem(strength, g::Role::Melee) > g::ScoreItem(intellect, g::Role::Melee));
    // Caster: spell power beats strength.
    CHECK(g::ScoreItem(spellPower, g::Role::Caster) > g::ScoreItem(strength, g::Role::Caster));

    // Armour is the tank's own weight and nothing for the others.
    g::ItemFacts armour;
    armour.armour = 300;
    CHECK(g::ScoreItem(armour, g::Role::Tank) > 0);
    CHECK(g::ScoreItem(armour, g::Role::Caster) == 0);
}

void TestQualityAndDeterminism()
{
    // A blue beats a green even when the green carries the heavier stat line.
    {
        std::vector<g::Candidate> pool = {
            Make(1200, g::kQualityRare, 60, 55, kChest, kArmor, kPlate, 50),
            Make(1100, g::kQualityUncommon, 60, 55, kChest, kArmor, kPlate, 99),
        };
        CHECK(g::ChooseBest(pool, Slot(1, g::Role::Melee, 60, 4)) == 1200);
    }
    // Two equal blues: the lower id wins, whatever the pool order.
    {
        std::vector<g::Candidate> pool = {
            Make(1300, g::kQualityRare, 60, 55, kChest, kArmor, kPlate, 30),
            Make(1250, g::kQualityRare, 60, 55, kChest, kArmor, kPlate, 30),
        };
        CHECK(g::ChooseBest(pool, Slot(1, g::Role::Melee, 60, 4)) == 1250);
        std::swap(pool[0], pool[1]);
        CHECK(g::ChooseBest(pool, Slot(1, g::Role::Melee, 60, 4)) == 1250);
    }
    // A white or epic piece is not drawn at all, even if it scores highest.
    {
        std::vector<g::Candidate> pool = {
            Make(1400, 1, 60, 55, kChest, kArmor, kPlate, 999),
            Make(1401, 4, 60, 55, kChest, kArmor, kPlate, 999),
            Make(1402, g::kQualityUncommon, 60, 55, kChest, kArmor, kPlate, 1),
        };
        CHECK(g::ChooseBest(pool, Slot(1, g::Role::Melee, 60, 4)) == 1402);
    }
}

void TestReplacementRule()
{
    g::Candidate worn = Make(1700, g::kQualityRare, 60, 55, kChest, kArmor, kPlate, 50);
    g::Candidate same = Make(1600, g::kQualityRare, 60, 55, kChest, kArmor, kPlate, 50);
    CHECK(!g::Replaces(same, worn));   // equal piece stays even when its id is lower

    g::Candidate better = Make(1601, g::kQualityRare, 60, 55, kChest, kArmor, kPlate, 51);
    CHECK(g::Replaces(better, worn));

    g::Candidate blue = Make(1602, g::kQualityRare, 60, 55, kChest, kArmor, kPlate, 1);
    g::Candidate green = Make(1603, g::kQualityUncommon, 60, 55, kChest, kArmor, kPlate, 999);
    CHECK(g::Replaces(blue, green));    // blue before green, whatever the score
    CHECK(!g::Replaces(green, blue));
}

void TestProficiency()
{
    // A mage wears cloth only: the plate piece never wins, however heavy its stats.
    {
        std::vector<g::Candidate> pool = {
            Make(1500, g::kQualityRare, 60, 55, kChest, kArmor, kPlate, 900),
            Make(1501, g::kQualityRare, 60, 55, kChest, kArmor, kCloth, 10),
        };
        CHECK(g::ChooseBest(pool, Slot(8, g::Role::Caster, 60, 4)) == 1501);
    }
    // A warrior wears mail below 40 and plate from 40.
    {
        std::vector<g::Candidate> low = {
            Make(1510, g::kQualityRare, 12, 10, kChest, kArmor, kPlate, 900),
            Make(1511, g::kQualityRare, 12, 10, kChest, kArmor, kMail, 10),
        };
        CHECK(g::ChooseBest(low, Slot(1, g::Role::Melee, 10, 4)) == 1511);
        std::vector<g::Candidate> high = {
            Make(1510, g::kQualityRare, 30, 35, kChest, kArmor, kPlate, 900),
            Make(1511, g::kQualityRare, 30, 35, kChest, kArmor, kMail, 10),
        };
        CHECK(g::ChooseBest(high, Slot(1, g::Role::Melee, 40, 4)) == 1510);
    }
    // A tank warrior takes the shield; a mage cannot use one.
    {
        std::vector<g::Candidate> pool = {
            Make(1520, g::kQualityRare, 60, 55, kInvShield, kArmor, kShield, 10),
            Make(1521, g::kQualityRare, 60, 55, kInvHoldable, kArmor, 0, 900),
        };
        CHECK(g::ChooseBest(pool, Slot(1, g::Role::Tank, 60, kOffhand)) == 1520);
        std::vector<g::Candidate> shieldOnly = { Make(1520, g::kQualityRare, 60, 55, kInvShield, kArmor, kShield, 10) };
        CHECK(g::ChooseBest(shieldOnly, Slot(8, g::Role::Caster, 60, kOffhand)) == 0);
    }
    // A two-hander in the main hand leaves no off-hand pick.
    {
        std::vector<g::Candidate> pool = { Make(1530, g::kQualityRare, 60, 55, kInvShield, kArmor, kShield, 10) };
        CHECK(g::ChooseBest(pool, Slot(1, g::Role::Tank, 60, kOffhand, false, true)) == 0);
    }
}

void TestLevelCap()
{
    // At level 10 the rare that needs 30 loses to the green that needs 10.
    {
        std::vector<g::Candidate> low = {
            Make(1600, g::kQualityRare, 12, 30, kChest, kArmor, kMail, 900),
            Make(1601, g::kQualityUncommon, 12, 10, kChest, kArmor, kMail, 1),
        };
        CHECK(g::ChooseBest(low, Slot(1, g::Role::Melee, 10, 4)) == 1601);
        std::vector<g::Candidate> high = {
            Make(1600, g::kQualityRare, 20, 30, kChest, kArmor, kMail, 900),
            Make(1601, g::kQualityUncommon, 20, 10, kChest, kArmor, kMail, 1),
        };
        CHECK(g::ChooseBest(high, Slot(1, g::Role::Melee, 30, 4)) == 1600);
    }
    // A missing stored requirement is derived from the item level (ilvl - 5): ilvl 16 needs 11, so level 10 may not wear it.
    {
        std::vector<g::Candidate> pool = {
            Make(1610, g::kQualityRare, 16, 0, kChest, kArmor, kMail, 900),
            Make(1611, g::kQualityUncommon, 12, 0, kChest, kArmor, kMail, 1),
        };
        CHECK(g::ChooseBest(pool, Slot(1, g::Role::Melee, 10, 4)) == 1611);
        CHECK(g::ChooseBest(pool, Slot(1, g::Role::Melee, 11, 4)) == 1610);
    }
}

void TestWords()
{
    g::Role role = g::Role::None;
    CHECK(g::ParseRole("TANK", role) && role == g::Role::Tank);
    CHECK(g::ParseRole("heal", role) && role == g::Role::Healer);
    CHECK(g::ParseRole("dps", role) && role == g::Role::Melee);
    CHECK(g::ParseRole("spell", role) && role == g::Role::Caster);
    CHECK(!g::ParseRole("party", role));
    CHECK(g::DefaultRole(8) == g::Role::Caster);
    CHECK(g::DefaultRole(1) == g::Role::Melee);
    CHECK(g::SpecForRole(1, g::Role::Tank) == "prot");
    CHECK(g::SpecForRole(5, g::Role::Caster) == "shadow");
    CHECK(g::SpecForRole(11, g::Role::Tank) == "feraltank");
    CHECK(g::SpecForRole(7, g::Role::Tank) == "shamantank");
    CHECK(std::string(g::RoleName(g::Role::Healer)) == "healer");
}
} // namespace

int main()
{
    TestRoleWeights();
    TestQualityAndDeterminism();
    TestReplacementRule();
    TestProficiency();
    TestLevelCap();
    TestWords();

    if (g_fail)
    {
        std::printf("test_gearup_pure: %d checks, %d failed\n", g_checks, g_fail);
        return 1;
    }
    std::printf("test_gearup_pure: %d checks passed\n", g_checks);
    return 0;
}
