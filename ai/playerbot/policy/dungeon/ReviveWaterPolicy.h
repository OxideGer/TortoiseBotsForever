#pragma once

#include <cstdint>

// When the dungeon run may put a revived member that is stuck in the water beside the lead (TbRun.cpp,
// TeleportStuckRevived). A follow cannot swim a route the navmesh does not bridge, so a member revived behind the party can
// stand in the pool forever while the regroup waits for it. The teleport is a last resort and must never move a member that
// is fighting, holding a boss tactic or coming up for air: with the swim mode on, it fires only for a bot in its post-revive
// run-back on the lead's own map and in water, out of combat, with no boss movement claim and no breath surfacing under way, and only after 30 s
// in which its distance to the lead has not shrunk by 5 yd. Distance to the lead is the measure, so bobbing on the surface
// cannot look like progress, and the clock is not restarted by a fight, a boss claim or a surfacing that merely blocks the
// teleport for a while; only real progress restarts it. A member that reached the lead once (BotMgr::RunningBack ends at
// 20 yd) is not watched until its next death.
//
// Pure rule on plain values, no core include: tools/test_revive_water_policy.cpp runs it standalone.

namespace ai
{
namespace revwater
{

constexpr std::uint32_t kWindowMs = 30000u;  // no progress for this long and the teleport is due
constexpr float kProgressYd = 5.0f;          // closer to the lead than the window's start by this much is progress

// What the run must see this tick.
struct Gate
{
    bool swimOn = false;              // AiPlayerbot.DungeonRunSwim: the swim mode the rescue exists for
    bool runningBack = false;         // revived and not yet back within 20 yd of the lead (BotMgr::RunningBack)
    bool sameMap = false;             // on the lead's own map instance (a distance across maps measures nothing)
    bool inWater = false;             // in or under water
    bool inCombat = false;            // its own fight, or a fight the run is in
    bool bossMovementOwner = false;   // BossMovementOwnerOf holds its movement (boss tactics)
    bool surfacingForBreath = false;  // the breath watchdog owns its movement
};

// The member is in the state the teleport exists for: the swim mode is on, the bot is on its run-back, on the lead's map and
// in the water. Anything else drops its clock (another death or a leave starts over, and with the swim option off the run
// behaves as it always did).
inline bool Tracked(Gate const& gate)
{
    return gate.swimOn && gate.runningBack && gate.sameMap && gate.inWater;
}

// Nothing owns or needs the member right now, so putting it beside the lead is safe: it is not fighting, no boss tactic
// holds its movement and it is not surfacing for breath. A blocked tick keeps the clock (progress is the only restart).
inline bool MayFire(Gate const& gate)
{
    return Tracked(gate) && !gate.inCombat && !gate.bossMovementOwner && !gate.surfacingForBreath;
}

// The stall clock of one member: the distance to the lead when the window opened and when that was.
struct Watch
{
    float leadYd = 0.0f;        // distance to the lead at the window's start
    std::uint32_t sinceMs = 0;  // 0 = not watching
};

enum class Step
{
    Waiting,  // no teleport this tick (the clock started or moved on)
    Fire      // 30 s without 5 yd of progress: put the member beside the lead
};

// One tick of the clock. `leadYd` must be the member's distance to the lead this tick. A window opens at the first call,
// and again whenever the distance has shrunk by kProgressYd from the window's start (only real progress restarts it: a
// vertical bob moves the 3D distance by about a yard and cannot), so the member is given a full window after each 5 yd.
inline Step Tick(Watch& watch, float leadYd, std::uint32_t nowMs)
{
    if (!watch.sinceMs || leadYd <= watch.leadYd - kProgressYd)
    {
        watch.leadYd = leadYd;
        watch.sinceMs = nowMs ? nowMs : 1u;
        return Step::Waiting;
    }
    return nowMs - watch.sinceMs >= kWindowMs ? Step::Fire : Step::Waiting;
}

}  // namespace revwater
}  // namespace ai
