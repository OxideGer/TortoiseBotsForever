// Standalone regression test for the pet recovery gates
// (runtime/PetRevivePolicy.h): the 10s Revive Pet channel only starts with a
// dead pet, zero attackers on the bot, and the bot unmounted; Call Pet fires
// for a pet that is neither out nor dead, but not for a slot that still
// names a pet inside the load window or for a summoned minion.
//
// Build and run:
//   g++ -std=c++17 -Wall -Wextra tools/test_pet_revive_policy.cpp -o /tmp/test_pet_revive
//   /tmp/test_pet_revive

#include "../runtime/PetRevivePolicy.h"

#include <cstdio>
#include <cstdlib>

using namespace TortoiseBots;

static int checks = 0;
#define CHECK(cond) do { \
    ++checks; \
    if (!(cond)) { \
        std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        std::exit(1); \
    } \
} while (0)

static PetReviveGateInputs Inputs(bool dead, uint8_t attackers, bool mounted)
{
    PetReviveGateInputs inputs;
    inputs.petDead = dead;
    inputs.attackerCount = attackers;
    inputs.mounted = mounted;
    return inputs;
}

// The one case the combat node exists for: dead pet, nobody hitting the bot.
static void TestSafeReviveFires()
{
    CHECK(CanRevivePetNow(Inputs(true, 0, false)));
}

static void TestLivePetStaysQuiet()
{
    CHECK(!CanRevivePetNow(Inputs(false, 0, false)));
}

// Any attacker on the bot vetoes the 10s channel.
static void TestAttackersVeto()
{
    CHECK(!CanRevivePetNow(Inputs(true, 1, false)));
    CHECK(!CanRevivePetNow(Inputs(true, 3, false)));
}

static void TestMountedStaysQuiet()
{
    CHECK(!CanRevivePetNow(Inputs(true, 0, true)));
}

static HunterPetCallInputs CallInputs(bool petOut, bool petDead, bool slotNamesPet, bool slotNamesMinion, bool mounted, uint32_t slotAgeMs)
{
    HunterPetCallInputs inputs;
    inputs.petOut = petOut;
    inputs.petDead = petDead;
    inputs.slotNamesPet = slotNamesPet;
    inputs.slotNamesMinion = slotNamesMinion;
    inputs.mounted = mounted;
    inputs.slotAgeMs = slotAgeMs;
    return inputs;
}

// Nothing is out and nothing is stored: the hunter has no pet to call.
// (Covered by the trigger's own use: Call Pet on an empty stable fails.)
static void TestNoPetAtAllCalls()
{
    CHECK(ShouldCallPet(CallInputs(false, false, false, false, false, 0)));
}

// The pet that is not out but whose slot still names it: a load in flight
// gets the window, a slot older than it is stale and gets the call.
static void TestStaleSlotCallsOnlyAfterGrace()
{
    CHECK(!ShouldCallPet(CallInputs(false, false, true, false, false, 0)));
    CHECK(!ShouldCallPet(CallInputs(false, false, true, false, false, kHunterPetCallGraceMs - 1)));
    CHECK(ShouldCallPet(CallInputs(false, false, true, false, false, kHunterPetCallGraceMs)));
    CHECK(ShouldCallPet(CallInputs(false, false, true, false, false, 600000)));
}

// A live pet, a pet corpse and a dead pet in the stable are not Call Pet's
// case: the first needs nothing, the other two are Revive Pet's.
static void TestLiveAndDeadPetsStayQuiet()
{
    CHECK(!ShouldCallPet(CallInputs(true, false, true, false, false, 0)));
    CHECK(!ShouldCallPet(CallInputs(true, true, true, false, false, 0)));
    CHECK(!ShouldCallPet(CallInputs(false, true, false, false, false, 0)));
    CHECK(!ShouldCallPet(CallInputs(false, true, true, false, false, 600000)));
}

// A summoned minion rides the same slot; calling a pet would replace it.
static void TestSummonedMinionStaysQuiet()
{
    CHECK(!ShouldCallPet(CallInputs(false, false, false, true, false, 600000)));
}

static void TestMountedCallStaysQuiet()
{
    CHECK(!ShouldCallPet(CallInputs(false, false, false, false, true, 0)));
    CHECK(!ShouldCallPet(CallInputs(false, false, true, false, true, 600000)));
}

int main()
{
    TestSafeReviveFires();
    TestLivePetStaysQuiet();
    TestAttackersVeto();
    TestMountedStaysQuiet();
    TestNoPetAtAllCalls();
    TestStaleSlotCallsOnlyAfterGrace();
    TestLiveAndDeadPetsStayQuiet();
    TestSummonedMinionStaysQuiet();
    TestMountedCallStaysQuiet();
    std::printf("test_pet_revive_policy: %d checks passed\n", checks);
    return 0;
}
