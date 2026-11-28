#pragma once

// The gathering node trip rule (issue #302), pure: no core header, so forever/tools/test_gather_trip_plan.cpp runs it.
// The world half (forever/src/host/TbHostTravelPurposes.cpp) reads the facts from the bot and the config, then asks here.
//
// Why the trip exists at all on this core: the bot brain cannot loot a node (UnportedFeatures GatheringLoot). The host
// gathers instead (tbhost::prof::TickFreeGather: a free bot standing still takes the best node within 150 yd) and only
// when TortoiseBots.World.Professions = 1. So the trip is offered only with that key on; with it off nothing changes.

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace tbhost
{
namespace travel
{

// ai::TravelDestinationPurpose bits (pinned against TravelValues.h in TbHostTravelPurposes.cpp).
constexpr uint32_t kGatherMiningPurpose = 1u << 15;
constexpr uint32_t kGatherHerbalismPurpose = 1u << 16;

// SkillLine ids of the two node skills (SKILL_MINING, SKILL_HERBALISM; pinned in TbHostTravelPurposes.cpp).
constexpr uint32_t kSkillMining = 186;
constexpr uint32_t kSkillHerbalism = 182;

// Turtle rule (NeedTravelPurposeValue): below level 10 every herb/ore errand was a walk through mobs the bot could not
// fight (147 errand deaths there); the nodes it passes are gathered by the host's own 150 yd scan anyway.
constexpr uint32_t kGatherTripMinLevel = 10;

// The search window for a free bot, the same local window the grind and trainer searches use above level 5 (2500 yd),
// not the Turtle 10000 yd: a node trip is a side errand, not a journey. Owned bots never ask (see GatherTripWorthProbing).
constexpr float kGatherRequestWindowYd = 2500.0f;

// The purpose a node's lock skill gives it: Mining or Herbalism, nothing for any other lock (chests, fishing pools, ...).
inline uint32_t GatherPurposeForLockSkill(uint32_t skillId)
{
    if (skillId == kSkillMining)
        return kGatherMiningPurpose;
    if (skillId == kSkillHerbalism)
        return kGatherHerbalismPurpose;
    return 0;
}

// The skill a gather purpose trains; 0 for every other purpose (skinning and fishing are never a node trip here).
inline uint32_t GatherSkillForPurpose(uint32_t purpose)
{
    if (purpose == kGatherMiningPurpose)
        return kSkillMining;
    if (purpose == kGatherHerbalismPurpose)
        return kSkillHerbalism;
    return 0;
}

// What the trip decision knows about one bot, read on the world thread.
struct GatherTripFacts
{
    uint32_t purpose = 0;          // the asked purpose bit
    bool professionsOn = false;    // TortoiseBots.World.Professions: the host gathers on arrival only then
    bool freeBot = false;          // sRandomBotFacade.IsFreeBot: a pool bot nobody owns (the host tick asks the same)
    bool realPlayerMaster = false; // a real player commands it
    uint32_t level = 0;
    bool hasSkill = false;         // the purpose's skill is known
    uint32_t skill = 0;            // its value
    uint32_t skillCap = 0;         // min(skill max, max for the bot's level): no skill-up past it
    bool nodeInReach = false;      // the shared search returns a node the pick would accept (see GatherProbePointAccepted)
};

// Everything but the reach: the reach probe (a destination search) is the costly part, so it only runs when this holds.
inline bool GatherTripWorthProbing(GatherTripFacts const& f)
{
    if (!GatherSkillForPurpose(f.purpose))
        return false;
    if (!f.professionsOn || !f.freeBot || f.realPlayerMaster)
        return false;
    if (f.level < kGatherTripMinLevel)
        return false;
    return f.hasSkill && f.skill < f.skillCap;
}

// "need travel purpose::32768/65536".
inline bool GatherTripNeeded(GatherTripFacts const& f)
{
    return GatherTripWorthProbing(f) && f.nodeInReach;
}

// A node the shared search returned counts for the probe only if the chooser's pick would take it too: active for the
// bot, and not refused by the bot's own memory, which the pick reads (SetBestTarget: an empty gather spot remembered,
// an errand the bot died on twice). Issue #460's first follow-up: a probe that approves what the pick drops raises the
// need for a search that ends empty, every minute.
inline bool GatherProbePointAccepted(bool active, bool emptySpotRemembered, bool errandParked)
{
    return active && !emptySpotRemembered && !errandParked;
}

// ---------------------------------------------------------------------------------------------------------------------
// The probe never searches on the bot's own thread (review of 1f1b0a71a, high: GetPartitions waits for one of the shared
// destination workers, GetPartitionsLock, and then walks every node destination; asked inline by every eligible bot
// whose 30 s answer ran out, that stalled the world update the way #387's stalls did). The search runs in the
// background instead, at most kGatherProbeBudget at a time over all bots; the bot keeps its last answer until the result
// is in and is collected on a later ask.
// ---------------------------------------------------------------------------------------------------------------------

// Times are monotonic milliseconds (steady clock), never the wall clock.
constexpr long long kGatherProbeTtlMs = 30000;        // a collected answer stands this long (as TravelProbeCache::kTtlSec)
constexpr long long kGatherResultMaxAgeMs = 60000;    // a search result older than this (from its request) is never used
constexpr float kGatherOriginDriftYd = 50.0f;         // nor once the bot is this far from where it was asked
constexpr long long kGatherSweepEveryMs = 10000;      // the reaper runs at most this often
constexpr long long kGatherReapAfterMs = 120000;      // a slot nobody asked for this long is dropped

// Background node searches allowed in flight over all bots. They bound the need's probes; the chooser never searches
// for a gather trip at all (it takes the probe's own validated candidates).
constexpr uint32_t kGatherProbeBudget = 2;

enum class ProbeStep
{
    UseAnswer,   // keep the answer the bot has (or false when it has none): fresh, or a search is still running
    Collect,     // the background search is done: evaluate its points now (on the bot's thread, cheap) and store the answer
    Launch,      // start a background search; the bot keeps its old answer meanwhile
    Defer,       // the budget is full: keep the old answer and ask again on a later tick
};

// One ask of the probe. Never "wait": a pending search is either collected (done) or left running.
inline ProbeStep NextProbeStep(bool haveAnswer, long long answerAgeMs, bool pending, bool pendingDone, uint32_t inFlight,
    uint32_t budget = kGatherProbeBudget)
{
    if (pending)
        return pendingDone ? ProbeStep::Collect : ProbeStep::UseAnswer;
    if (haveAnswer && answerAgeMs >= 0 && answerAgeMs < kGatherProbeTtlMs)
        return ProbeStep::UseAnswer;
    if (inFlight >= budget)
        return ProbeStep::Defer;
    return ProbeStep::Launch;
}

// A search result (and the answer built from it) belongs to the place and session it was asked from (review of
// 4eba29dd5, medium 1): a bot that changed map or instance, relogged (another session), walked off, or whose result is
// old gets nothing from it.
inline bool ResultUsable(bool sameMap, bool sameInstance, bool sameSession, float driftYd, long long ageMs)
{
    return sameMap && sameInstance && sameSession && driftYd <= kGatherOriginDriftYd && ageMs >= 0 &&
        ageMs <= kGatherResultMaxAgeMs;
}

// A slot the reaper drops: nothing running (or the run is done) and nobody asked for kGatherReapAfterMs.
inline bool SlotReapable(bool pending, bool pendingDone, long long idleMs)
{
    if (pending && !pendingDone)
        return false;
    return idleMs < 0 || idleMs >= kGatherReapAfterMs;
}

// ---------------------------------------------------------------------------------------------------------------------
// The node search's candidates (reviews of 1f1b0a71a and 4eba29dd5): a node destination is one template with all its
// spawns. GetPartitions keeps one point per destination and drops the whole template when its CLOSEST partition holds no
// spawn that passes the gates, so a nearer empty, refused or invalid spawn hid every other one. The search gates every
// spawn of the template first, keeps the nearest kGatherSpawnsPerEntry that pass, and files each under its own distance
// partition (the key GetCurrentPartition uses: the square of the first partition the distance fits under).
// ---------------------------------------------------------------------------------------------------------------------
constexpr std::size_t kGatherSpawnsPerEntry = 4;

struct SpawnCandidate
{
    float distance = 0.0f;   // from the search centre
    bool sameMap = false;
    bool levelValid = false; // TravelMgr::IsLocationLevelValid for the purpose
};

inline bool SpawnPasses(SpawnCandidate const& c, float window)
{
    return c.sameMap && c.levelValid && (window <= 0.0f || c.distance <= window);
}

// The indices of the nearest passing spawns, nearest first, at most kGatherSpawnsPerEntry.
inline std::vector<std::size_t> PickSpawns(std::vector<SpawnCandidate> const& candidates, float window)
{
    std::vector<std::size_t> out;
    for (std::size_t i = 0; i < candidates.size(); ++i)
        if (SpawnPasses(candidates[i], window))
            out.push_back(i);
    std::sort(out.begin(), out.end(), [&](std::size_t a, std::size_t b)
    {
        return candidates[a].distance < candidates[b].distance || (candidates[a].distance == candidates[b].distance && a < b);
    });
    if (out.size() > kGatherSpawnsPerEntry)
        out.resize(kGatherSpawnsPerEntry);
    return out;
}

// The partition key of a distance: partition * partition of the first partition above it; 0 past the last one.
template <typename Partitions>
inline uint32_t PartitionKeyFor(float distance, Partitions const& partitions)
{
    for (auto partition : partitions)
        if (distance < float(partition))
            return uint32_t(partition) * uint32_t(partition);
    return 0;
}

// The probe's answer over the points the search returned, in order: any point the pick would take.
struct ProbePoint
{
    bool active = false;
    bool emptySpotRemembered = false;
    bool errandParked = false;
};

template <typename Points>
inline bool AnyProbePointAccepted(Points const& points)
{
    for (ProbePoint const& p : points)
        if (GatherProbePointAccepted(p.active, p.emptySpotRemembered, p.errandParked))
            return true;
    return false;
}

} // namespace travel
} // namespace tbhost
