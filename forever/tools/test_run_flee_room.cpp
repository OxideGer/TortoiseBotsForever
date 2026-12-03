// Standalone check of the automatic crowd control's fear room (forever/src/host/run/TbRunFactsPure.h FleeRoomYd,
// FearRoomFor, FillFleeRoomForPack and FillFleeRoomForFight): no game types, no server.
//   g++ -std=c++17 -O1 -Wall -Wextra -I. forever/tools/test_run_flee_room.cpp -o /tmp/test_run_flee_room && /tmp/test_run_flee_room
//
// The room is the 3D distance from a candidate to the nearest creature the nearby scan found that is not part of its own
// pack: before the pull the step's own entries are the pack, in a fight every unit the fight already reads is. A scan
// that found nothing else is open room (the policy's 35 yd threshold passes); a scan that was not read leaves the room
// -1 and no fear family is picked. Both crowd-control keys must be on and a fear family must fit the unit.
#include "forever/src/host/run/TbRunFactsPure.h"

#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <unordered_set>

using namespace TortoiseBots;
namespace fx = TortoiseBots::run::facts;
using DungeonRun::CcBit;
using DungeonRun::CcFamily;
using DungeonRun::Facts;
using DungeonRun::MemberFact;
using DungeonRun::Run;
using DungeonRun::UnitFact;

namespace
{
int checks = 0;

#define CHECK(x) do { \
    if (!(x)) { \
        std::cerr << "Assertion failed at line " << __LINE__ << ": " #x "\n"; \
        std::exit(1); \
    } \
    ++checks; \
} while (0)

bool Close(float a, float b)
{
    return std::fabs(a - b) < 0.01f;
}

UnitFact Unit(std::uint64_t guid, float x, float y, float z = 0.0f, std::uint32_t entry = 100,
    std::uint32_t creatureType = DungeonRun::kCreatureHumanoid)
{
    UnitFact u;
    u.guid = guid;
    u.entry = entry;
    u.x = x;
    u.y = y;
    u.z = z;
    u.creatureType = creatureType;
    return u;
}

fx::NearbyObs Nearby(std::uint64_t handle, float x, float y, float z = 0.0f, std::uint32_t entry = 999)
{
    fx::NearbyObs n;
    n.handle = handle;
    n.entry = entry;
    n.x = x;
    n.y = y;
    n.z = z;
    return n;
}

// A warlock whose only run family is Fear: no A/S family fits, so the risky pass is what can pick it.
MemberFact FearBot()
{
    MemberFact m;
    m.name = "Locky";
    m.cc = CcBit(CcFamily::Fear);
    m.level = 60;
    return m;
}

Facts RiskyFacts()
{
    Facts f;
    f.autoCc = true;
    f.autoCcRisky = true;
    f.members = {FearBot()};
    return f;
}

// A pull step's units (entry 100) with one nearby creature of another entry; the room is filled as the step read does.
float RoomForPack(float nearbyYd, float nearbyZ = 0.0f)
{
    Facts f = RiskyFacts();
    f.units = {Unit(1, 0.0f, 0.0f)};
    std::vector<fx::NearbyObs> nearby = {Nearby(2, nearbyYd, 0.0f, nearbyZ, 999)};
    fx::FillFleeRoomForPack(f, 0.0f, 0.0f, 0.0f, 10.0f, nearby, true);
    return f.units[0].fleeRoomYd;
}

bool PickedIn(std::vector<UnitFact> const& list, Facts const& f, std::uint64_t guid, CcFamily family)
{
    Run r;
    std::unordered_set<std::string> busy;
    for (UnitFact const& u : list)
        if (u.guid == guid)
        {
            std::size_t idx = 0;
            const MemberFact* const bot = DungeonRun::RunCcBotFor(r, f, u, busy, idx);
            return bot && DungeonRun::kRunCc[idx].family == family;
        }
    return false;
}

bool Picked(Facts const& f, std::uint64_t guid, CcFamily family)
{
    return PickedIn(f.units, f, guid, family);
}

// 40 yd of room to another pack: the pick is Fear. One yard under the threshold it is not, exactly at it it is.
void TestRoomAndPick()
{
    Facts f = RiskyFacts();
    f.units = {Unit(1, 0.0f, 0.0f)};
    std::vector<fx::NearbyObs> nearby = {Nearby(2, 40.0f, 0.0f)};   // entry 999: another pack
    fx::FillFleeRoomForPack(f, 0.0f, 0.0f, 0.0f, 10.0f, nearby, true);
    CHECK(Close(f.units[0].fleeRoomYd, 40.0f));
    CHECK(Picked(f, 1, CcFamily::Fear));

    nearby[0].x = 34.0f;
    fx::FillFleeRoomForPack(f, 0.0f, 0.0f, 0.0f, 10.0f, nearby, true);
    CHECK(Close(f.units[0].fleeRoomYd, 34.0f));
    CHECK(!Picked(f, 1, CcFamily::Fear));

    nearby[0].x = DungeonRun::kRunCcFleeRoomYd;
    fx::FillFleeRoomForPack(f, 0.0f, 0.0f, 0.0f, 10.0f, nearby, true);
    CHECK(Picked(f, 1, CcFamily::Fear));
}

// The distance is 3D: a creature 20 yd out and 20 yd up is about 28 yd off, under the threshold although its ground
// distance is over it.
void TestDistanceIsThreeDimensional()
{
    CHECK(Close(RoomForPack(20.0f, 20.0f), std::sqrt(20.0f * 20.0f + 20.0f * 20.0f)));
    CHECK(RoomForPack(36.0f) >= DungeonRun::kRunCcFleeRoomYd);
}

// The step's own pack is what it reads and what spawned inside its radius, pulled or not: those creatures never close the
// room, and a scan that found only them is open room (the tight pack the run is about to pull), so Fear is picked.
void TestOwnPackIsNoRoom()
{
    Facts f = RiskyFacts();
    f.units = {Unit(1, 0.0f, 0.0f), Unit(2, 5.0f, 0.0f)};
    std::vector<fx::NearbyObs> nearby = {Nearby(1, 0.0f, 0.0f, 0.0f, 100), Nearby(2, 5.0f, 0.0f, 0.0f, 100),
        Nearby(3, 8.0f, 0.0f, 0.0f, 100)};
    for (fx::NearbyObs& n : nearby)   // the step's own spawns: inside the radius
    {
        n.hasSpawn = true;
        n.spawnX = n.x;
        n.spawnY = n.y;
        n.spawnZ = n.z;
    }
    fx::FillFleeRoomForPack(f, 0.0f, 0.0f, 0.0f, 10.0f, nearby, true);
    CHECK(Close(f.units[0].fleeRoomYd, 1000.0f));
    CHECK(Picked(f, 1, CcFamily::Fear));

    nearby.push_back(Nearby(4, 10.0f, 0.0f, 0.0f, 999));
    fx::FillFleeRoomForPack(f, 0.0f, 0.0f, 0.0f, 10.0f, nearby, true);
    CHECK(Close(f.units[0].fleeRoomYd, 10.0f));
}

// Two adjacent packs may share one entry: the pack is the spawns inside the step's radius, not the entry, so the second
// pack (its DB spawn outside the step's radius) closes the room although its entry is the step's.
void TestAnotherPackOfTheSameEntryClosesTheRoom()
{
    Facts f = RiskyFacts();
    f.units = {Unit(1, 0.0f, 0.0f)};
    std::vector<fx::NearbyObs> nearby = {Nearby(1, 0.0f, 0.0f, 0.0f, 100), Nearby(9, 12.0f, 0.0f, 0.0f, 100)};
    nearby[0].hasSpawn = true;
    nearby[0].spawnX = 0.0f;
    nearby[0].spawnY = 0.0f;
    nearby[0].spawnZ = 0.0f;
    nearby[1].hasSpawn = true;   // the second pack's own spawn, 60 yd out: its unit walked into view
    nearby[1].spawnX = 60.0f;
    nearby[1].spawnY = 0.0f;
    nearby[1].spawnZ = 0.0f;
    fx::FillFleeRoomForPack(f, 0.0f, 0.0f, 0.0f, 10.0f, nearby, true);
    CHECK(Close(f.units[0].fleeRoomYd, 12.0f));
    CHECK(!Picked(f, 1, CcFamily::Fear));
}

// An unreachable or cut scan is not read: the room stays -1 and no fear family is picked, even with a far creature listed.
void TestUnreadScanIsNoRoom()
{
    Facts f = RiskyFacts();
    f.units = {Unit(1, 0.0f, 0.0f)};
    std::vector<fx::NearbyObs> nearby = {Nearby(2, 40.0f, 0.0f)};
    fx::FillFleeRoomForPack(f, 0.0f, 0.0f, 0.0f, 10.0f, nearby, false);
    CHECK(Close(f.units[0].fleeRoomYd, -1.0f));
    CHECK(!Picked(f, 1, CcFamily::Fear));
}

// Both keys must be on: nothing is filled and nothing is picked.
void TestKeysGateTheRead()
{
    Facts riskyOnly = RiskyFacts();
    riskyOnly.autoCc = false;
    riskyOnly.units = {Unit(1, 0.0f, 0.0f)};
    std::vector<fx::NearbyObs> nearby = {Nearby(2, 40.0f, 0.0f)};
    fx::FillFleeRoomForPack(riskyOnly, 0.0f, 0.0f, 0.0f, 10.0f, nearby, true);
    CHECK(Close(riskyOnly.units[0].fleeRoomYd, -1.0f));
    CHECK(!Picked(riskyOnly, 1, CcFamily::Fear));

    Facts autoCcOnly = RiskyFacts();
    autoCcOnly.autoCcRisky = false;
    autoCcOnly.units = {Unit(1, 0.0f, 0.0f)};
    fx::FillFleeRoomForPack(autoCcOnly, 0.0f, 0.0f, 0.0f, 10.0f, nearby, true);
    CHECK(Close(autoCcOnly.units[0].fleeRoomYd, -1.0f));
    CHECK(!Picked(autoCcOnly, 1, CcFamily::Fear));
}

// The room is only read for a unit a fear family fits: a beast gets it, a unit immune to both keeps -1, and an unread
// creature type fits only Polymorph.
void TestOnlyFittingUnitsReadTheRoom()
{
    Facts f = RiskyFacts();
    f.units = {Unit(1, 0.0f, 0.0f, 0.0f, 100, DungeonRun::kCreatureBeast)};
    std::vector<fx::NearbyObs> nearby = {Nearby(2, 40.0f, 0.0f)};
    fx::FillFleeRoomForPack(f, 0.0f, 0.0f, 0.0f, 10.0f, nearby, true);
    CHECK(Close(f.units[0].fleeRoomYd, 40.0f));

    f.units[0].ccImmune = CcBit(CcFamily::Fear) | CcBit(CcFamily::ScareBeast);
    fx::FillFleeRoomForPack(f, 0.0f, 0.0f, 0.0f, 10.0f, nearby, true);
    CHECK(Close(f.units[0].fleeRoomYd, -1.0f));

    f.units[0].ccImmune = 0;
    f.units[0].creatureType = 0;
    fx::FillFleeRoomForPack(f, 0.0f, 0.0f, 0.0f, 10.0f, nearby, true);
    CHECK(Close(f.units[0].fleeRoomYd, -1.0f));
}

// A fight candidate whose whole 35 yd the scan did not cover keeps -1 (not read): a pack just past the scan's edge is no
// clearance. Covered, the same candidate reads its room (open, here).
void TestFightCandidateOutsideTheScanIsNoRoom()
{
    Facts f = RiskyFacts();
    f.anyInCombat = true;
    f.partyAttackers = {Unit(1, 10.0f, 0.0f)};
    f.engagedUnits = {Unit(1, 10.0f, 0.0f)};
    std::vector<fx::NearbyObs> nearby;
    fx::FillFleeRoomForFight(f, 0.0f, 0.0f, 0.0f, 40.0f, nearby, true);   // 10 + 35 > 40
    CHECK(Close(f.partyAttackers[0].fleeRoomYd, -1.0f));
    CHECK(!PickedIn(f.partyAttackers, f, 1, CcFamily::Fear));
    fx::FillFleeRoomForFight(f, 0.0f, 0.0f, 0.0f, 46.0f, nearby, true);   // 10 + 35 <= 46
    CHECK(Close(f.partyAttackers[0].fleeRoomYd, 1000.0f));
    CHECK(PickedIn(f.partyAttackers, f, 1, CcFamily::Fear));
}

// The fight's own units (engaged, attacking, kill-first) are its pack and never close the room; a creature the fight does
// not hold does. A fight with nothing else near is open room.
void TestFightListsAreFilled()
{
    Facts f = RiskyFacts();
    f.anyInCombat = true;
    f.units = {Unit(1, 0.0f, 0.0f)};   // the pull step's units are still there
    f.partyAttackers = {Unit(1, 0.0f, 0.0f)};
    f.engagedUnits = {Unit(1, 0.0f, 0.0f), Unit(2, 5.0f, 0.0f)};
    std::vector<fx::NearbyObs> nearby = {Nearby(1, 0.0f, 0.0f, 0.0f, 100), Nearby(2, 5.0f, 0.0f, 0.0f, 100),
        Nearby(3, 50.0f, 0.0f, 0.0f, 100)};
    fx::FillFleeRoomForFight(f, 0.0f, 0.0f, 0.0f, 200.0f, nearby, true);
    CHECK(Close(f.partyAttackers[0].fleeRoomYd, 50.0f));
    // The step's unit list was not the fight's read: only the fight fill touched the attackers.
    CHECK(Close(f.units[0].fleeRoomYd, -1.0f));

    nearby.pop_back();   // only the fight's pack stands near
    fx::FillFleeRoomForFight(f, 0.0f, 0.0f, 0.0f, 200.0f, nearby, true);
    CHECK(Close(f.partyAttackers[0].fleeRoomYd, 1000.0f));
    CHECK(PickedIn(f.partyAttackers, f, 1, CcFamily::Fear));   // open room: the fight's joiner is picked
    CHECK(!Picked(f, 1, CcFamily::Fear));                      // the step's list was not this fill's target
}
}

int main()
{
    TestRoomAndPick();
    TestDistanceIsThreeDimensional();
    TestOwnPackIsNoRoom();
    TestAnotherPackOfTheSameEntryClosesTheRoom();
    TestUnreadScanIsNoRoom();
    TestKeysGateTheRead();
    TestOnlyFittingUnitsReadTheRoom();
    TestFightListsAreFilled();
    TestFightCandidateOutsideTheScanIsNoRoom();
    std::cout << "RESULT: PASS (" << checks << " checks)\n";
    return 0;
}
