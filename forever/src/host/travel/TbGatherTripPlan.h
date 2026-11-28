#pragma once

// The gathering node trip rule (issue #302), pure: no core header, so forever/tools/test_gather_trip_plan.cpp runs it.
// The world half (forever/src/host/TbHostTravelPurposes.cpp) reads the facts from the bot and the config, then asks here.
//
// Why the trip exists at all on this core: the bot brain cannot loot a node (UnportedFeatures GatheringLoot). The host
// gathers instead (tbhost::prof::TickFreeGather: a free bot standing still takes the best node within 150 yd) and only
// when TortoiseBots.World.Professions = 1. So the trip is offered only with that key on; with it off nothing changes.

#include <cstdint>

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

} // namespace travel
} // namespace tbhost
