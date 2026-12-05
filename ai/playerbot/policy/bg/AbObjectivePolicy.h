#pragma once

// Arathi Basin objective play (BG4). Core-free: the host reads the five node states from the core's world-state table, the bot's
// side, role, position and the map's five node points, and gets back one step of the match. The step's action is what the bot
// does with `point` (stand near it, walk to it) and with `node` (use that node's banner when close).
//
// The roles are a guid split: one bot in five defends, the rest attack. A defender answers the nearest node an enemy is taking
// (also a neutral node the enemy has claimed), otherwise it stands at the nearest node its side still holds, and with none it
// takes its home node back. It keeps the answer it chose while the fight there lasts (both teams' attackers on one node flip
// the state between the two contested columns, so there is no stable answer without the memory the host passes in), but only
// up to one dwell after the enemy's last contest there, and it gives the node up at once when its banner is blocked or the
// enemy holds it; the node's own point is the step's point both while it clicks the enemy's contested banner and while it
// stands by. An attacker walks its side's order and uses the banner of the first node its side neither holds nor is already
// taking; a node it took stays held beside until it flips, and a node that has read contested in either column for
// kAbContestGiveUpMs (both teams clicking it keep the core's capture timer from ever running out) is left for the next node of
// the order until it settles. With every node of the order ours, it garrisons the nearest one. Whether an attacker's step
// clicks or waits at a node both teams contest is held the same way a defender's fallback to its home node is
// (AbContestClick): the column flickers once a second, so the answer changes only when the other has been the live one for
// kAbContestHoldMs, in either direction; the attacker's step keeps the answer's objective word and only stands by
// (AbClickAction) while the node reads as ours, because that banner refuses the click (a defender's stand-by shows the hold
// word). A node captured still moves the order on, and a node the enemy holds answers at once.
//
// The node state is the one state world state that reads 1 (BgIds.h kAbNodeStateWorldStates: +0 alliance held, +1 horde held,
// +2 alliance contested, +3 horde contested). Neutral is all four at 0. A node the host could not walk to (routeBlocked) and a
// node whose banner did not change the state after the bounded retries (clickBlocked) are skipped the way Alterac Valley skips
// them, so a bot goes to an objective it can reach instead of standing off one it cannot.

#include <array>
#include <cmath>
#include <cstdint>

#include "BgIds.h"
#include "BgLimits.h"

namespace TortoiseBots
{
namespace bg
{

enum class AbNodeState : std::uint8_t
{
    Neutral = 0,
    AllianceContested,
    HordeContested,
    AllianceOccupied,
    HordeOccupied,
};

enum class AbRole : std::uint8_t
{
    Attacker = 0,
    Defender,
};

// The role split (one in five defends), read off the bot's guid counter the way the AV round splits its roles.
inline constexpr bool AbDefends(std::uint32_t guidCounter)
{
    return guidCounter % 5 == 0;
}

inline constexpr char const* AbRoleWord(AbRole role)
{
    return role == AbRole::Defender ? "defender" : "attacker";
}

// The state a non-zero column of a node's four world states names. The column order is the core's table (BgIds.h).
inline constexpr AbNodeState AbNodeStateOfColumn(std::int32_t column)
{
    switch (column)
    {
        case 0: return AbNodeState::AllianceOccupied;
        case 1: return AbNodeState::HordeOccupied;
        case 2: return AbNodeState::AllianceContested;
        default: return AbNodeState::HordeContested;
    }
}

inline constexpr bool AbOursContested(AbNodeState state, BgSide side)
{
    return state == (side == BgSide::Alliance ? AbNodeState::AllianceContested : AbNodeState::HordeContested);
}

inline constexpr bool AbOursHeld(AbNodeState state, BgSide side)
{
    return state == (side == BgSide::Alliance ? AbNodeState::AllianceOccupied : AbNodeState::HordeOccupied);
}

inline constexpr bool AbEnemyHeld(AbNodeState state, BgSide side)
{
    return state == (side == BgSide::Alliance ? AbNodeState::HordeOccupied : AbNodeState::AllianceOccupied);
}

inline constexpr bool AbEnemyContested(AbNodeState state, BgSide side)
{
    return state == (side == BgSide::Alliance ? AbNodeState::HordeContested : AbNodeState::AllianceContested);
}

// A node either team is taking; the column names one team, then the other, every second while both fight there.
inline constexpr bool AbNodeContested(AbNodeState state)
{
    return state == AbNodeState::AllianceContested || state == AbNodeState::HordeContested;
}

// One node's contest clock. It starts on the first tick the node reads contested in either column and keeps running while the
// column still names either team, so a node whose column changes every second still reaches the give-up window. It clears only
// when the node settles: occupied by either side, or neutral.
inline constexpr std::uint32_t AbNextContestedSinceMs(AbNodeState previous, AbNodeState state, std::uint32_t sinceMs,
    std::uint32_t nowMs)
{
    if (!AbNodeContested(state))
        return 0;
    if (sinceMs == 0 || !AbNodeContested(previous))
        return nowMs != 0 ? nowMs : 1;   // 0 means "not contested"
    return sinceMs;
}

// A node our side reads as its own, whether it is still contested or already taken: the core refuses a click on that banner.
inline constexpr bool AbOurs(AbNodeState state, BgSide side)
{
    return AbOursContested(state, side) || AbOursHeld(state, side);
}

// The node a side reaches first from its start (Stables for the Alliance, Farm for the Horde), used as the defender's garrison
// when it holds nothing yet. It is also the first objective of that side's order.
inline constexpr std::int32_t AbHomeNode(BgSide side)
{
    return side == BgSide::Alliance ? 0 : 2;
}

// The two attack orders: the node nearest each side's start first, then across the map. Node indices are the core's NodeData
// order (BgIds.h).
inline constexpr std::array<std::int32_t, kAbNodeBannerCount> kAbAllianceOrder = { 0, 1, 3, 4, 2 };
inline constexpr std::array<std::int32_t, kAbNodeBannerCount> kAbHordeOrder = { 2, 1, 4, 0, 3 };

// The core's CaptureTime for a node (battleground_arathi_basin.cpp) is one minute, and every click restarts it. A node that has
// read contested in either column for this long, counted from its first contested tick, is one both teams keep re-clicking:
// the attacker gives it up and walks on to the next node of its order. A node that settles (occupied, or neutral) ends it.
inline constexpr std::uint32_t kAbContestGiveUpMs = 90000;

// The give-up test on one node's contest clock (AbNextContestedSinceMs; 0 = the node is not contested).
inline constexpr bool AbContestGivenUp(std::uint32_t contestedSinceMs, std::uint32_t nowMs)
{
    return contestedSinceMs != 0 && nowMs - contestedSinceMs >= kAbContestGiveUpMs;
}

struct AbPoint
{
    float x = 0;
    float y = 0;
    float z = 0;
};

struct AbDecodedNode
{
    std::int32_t node = -1;
    AbNodeState state = AbNodeState::Neutral;
};

// One world state id, as the node and the state it names. A value of 0 means the column is not the node's active state.
inline constexpr AbDecodedNode AbDecodeNodeWorldState(std::int32_t worldStateId, std::int32_t value)
{
    for (std::int32_t node = 0; node < std::int32_t(kAbNodeBannerCount); ++node)
        for (std::int32_t column = 0; column < 4; ++column)
            if (kAbNodeStateWorldStates[node] + column == worldStateId)
                return { node, value != 0 ? AbNodeStateOfColumn(column) : AbNodeState::Neutral };
    return {};
}

// The five node states, from the twenty world-state values in the table's order (node major, then the four columns). The core
// writes 1 on exactly one column, 0 on the other three; all four at 0 is a neutral node.
inline std::array<AbNodeState, kAbNodeBannerCount> AbDecodeNodes(
    std::array<std::int32_t, kAbNodeBannerCount * 4> const& values)
{
    std::array<AbNodeState, kAbNodeBannerCount> nodes{};
    for (std::int32_t node = 0; node < std::int32_t(kAbNodeBannerCount); ++node)
        for (std::int32_t column = 0; column < 4; ++column)
            if (values[std::size_t(node) * 4 + std::size_t(column)] != 0)
            {
                nodes[std::size_t(node)] = AbNodeStateOfColumn(column);
                break;
            }
    return nodes;
}

enum class AbAction : std::uint8_t
{
    None = 0,
    Hold,
    Click,
};

enum class AbWhy : std::uint8_t
{
    None = 0,
    Start,
    Assault,
    AssaultHold,
    Defend,
    Garrison,
};

struct AbObjective
{
    AbAction action = AbAction::None;
    std::int32_t node = -1;
    AbWhy why = AbWhy::None;
    AbPoint point;
};

struct AbObjectiveFacts
{
    BgSide side = BgSide::Alliance;
    bool inProgress = false;
    bool bound = false;
    bool attacker = true;                           // AbDefends(guid) is false
    AbPoint position;
    AbPoint start;                                  // the bot's side's start location
    std::array<AbNodeState, kAbNodeBannerCount> nodes{};
    std::array<AbPoint, kAbNodeBannerCount> nodePoints{};
    std::array<bool, kAbNodeBannerCount> holdExpired{};   // the node has read contested in either column for kAbContestGiveUpMs
    std::array<bool, kAbNodeBannerCount> clickBlocked{};  // bounded click retries exhausted without a state change
    std::array<bool, kAbNodeBannerCount> routeBlocked{};  // no walkable route to this node's objective for now
};

struct AbClickState
{
    std::int32_t pendingNode = -1;
    AbNodeState pendingState = AbNodeState::Neutral;
    std::uint8_t attempts = 0;
    std::array<bool, kAbNodeBannerCount> blocked{};
    std::array<AbNodeState, kAbNodeBannerCount> blockedState{};
    std::array<std::uint32_t, kAbNodeBannerCount> blockedAtMs{};
};

// The defender's current answer, so the choice survives the node state swinging under it: both teams' attackers on one node
// make the core's column alternate between the two contested states, and a defender that re-picked every tick walked from
// that node to its home and back once a second. `why` is Defend or Garrison, the choice this memory holds; `sinceMs` is when
// it was picked (a garrison is held kAbDefendHoldMs per choice) and `lastEnemyMs` the last tick the enemy was taking the node
// (the defence outlives that by the same window, then the picker answers anything newer).
struct AbDefendMemory
{
    AbWhy why = AbWhy::None;
    std::int32_t node = -1;
    std::uint32_t sinceMs = 0;
    std::uint32_t lastEnemyMs = 0;
};

// The answer at a node both teams' attackers fight on. The core's column names one team, then the other, every second there,
// so a fresh pick each tick made the step click, stand, click again. This holds the answer while the state flickers: `node`
// names the node it belongs to, `click` the answer (use the banner or stand by), `flipSinceMs` the tick the live answer first
// disagreed with it.
struct AbContestMemory
{
    std::int32_t node = -1;
    bool click = false;
    std::uint32_t flipSinceMs = 0;
};

// The held answer at `node`: true means use its banner, false means stand by. A flickering column names one team, then the
// other, every second, so the answer changes only after the other answer has been the live one for kAbContestHoldMs, in both
// directions: the wait answer is not taken back one tick after the click answer won the window. A different node and a node the
// enemy now holds (`lost`, where no contest is left to wait out) answer at once.
inline bool AbContestClick(AbContestMemory& memory, std::int32_t node, bool click, bool lost, std::uint32_t nowMs)
{
    if (memory.node != node)
    {
        memory = AbContestMemory{};
        memory.node = node;
        memory.click = click;
        return click;
    }
    if (click == memory.click)
    {
        memory.flipSinceMs = 0;
        return memory.click;
    }
    if (lost)
    {
        memory.click = click;
        memory.flipSinceMs = 0;
        return click;
    }
    if (!memory.flipSinceMs)
        memory.flipSinceMs = nowMs;
    if (nowMs - memory.flipSinceMs >= kAbContestHoldMs)
    {
        memory.click = click;
        memory.flipSinceMs = 0;
    }
    return memory.click;
}

// The step's action under a held answer: the banner is used only while the tick's node state allows it. A node that reads as
// ours (contested or taken) refuses the click, so the bot stands by for that tick without changing the answer; a banner whose
// retries are exhausted is not used either.
inline AbAction AbClickAction(bool click, AbNodeState state, BgSide side, bool clickBlocked)
{
    return click && !AbOurs(state, side) && !clickBlocked ? AbAction::Click : AbAction::Hold;
}

// One bot's step memory: the defender's answer, the answer at a node both teams contest, and the nearest reachable node the
// defender last took while its home node could not be reached.
struct AbMemory
{
    AbDefendMemory defence;
    AbContestMemory contest;
    std::int32_t fallbackNode = -1;
};

// Clears a click block whose node changed since it was set, or whose retry cooldown expired, and fills facts.clickBlocked.
inline void AbPrepareClickFacts(AbClickState& click, std::array<AbNodeState, kAbNodeBannerCount> const& nodes,
    std::uint32_t now, AbObjectiveFacts& facts)
{
    for (std::int32_t node = 0; node < std::int32_t(kAbNodeBannerCount); ++node)
    {
        std::size_t const index = std::size_t(node);
        if (click.blocked[index] &&
            (nodes[index] != click.blockedState[index] || now - click.blockedAtMs[index] >= kAbClickBlockMs))
            click.blocked[index] = false;
        facts.clickBlocked[index] = click.blocked[index];
    }
    if (click.pendingNode >= 0 && click.pendingNode < std::int32_t(kAbNodeBannerCount))
    {
        if (nodes[std::size_t(click.pendingNode)] != click.pendingState)
        {
            click.pendingNode = -1;
            click.attempts = 0;
        }
    }
}

// Records one click step; a later node-state change confirms it. After kAbMaxClickAttempts ticks at the node without a change,
// the node is blocked until its state changes or the cooldown passes. A click the core refused on our own banner says nothing
// about the node being unusable, so it never counts toward the block.
inline void AbRecordClickAttempt(AbClickState& click, std::int32_t node,
    std::array<AbNodeState, kAbNodeBannerCount> const& nodes, BgSide side, bool atNode, bool clickSent, std::uint32_t now)
{
    if (node < 0 || node >= std::int32_t(kAbNodeBannerCount))
    {
        click.pendingNode = -1;
        click.attempts = 0;
        return;
    }
    std::size_t const index = std::size_t(node);
    if (click.pendingNode != node)
    {
        click.pendingNode = node;
        click.pendingState = nodes[index];
        click.attempts = 0;
    }
    if (!clickSent && AbOurs(nodes[index], side))
        return;
    if (!atNode && !clickSent)
        return;
    if (click.attempts < kAbMaxClickAttempts)
        ++click.attempts;
    if (click.attempts >= kAbMaxClickAttempts)
    {
        click.blocked[index] = true;
        click.blockedState[index] = click.pendingState;
        click.blockedAtMs[index] = now;
        click.pendingNode = -1;
        click.attempts = 0;
    }
}

namespace detail
{

inline float AbDistance(AbPoint const& a, AbPoint const& b)
{
    float const dx = a.x - b.x;
    float const dy = a.y - b.y;
    float const dz = a.z - b.z;
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

// The point `radius` from `centre` on the line back to where the bot stands, and the bot's own position when it is already
// inside the radius: a bot that walks after it converges and then stands still instead of stepping past the node.
inline AbPoint AbHoldPoint(AbPoint const& centre, AbPoint const& position, float radius)
{
    float const dx = position.x - centre.x;
    float const dy = position.y - centre.y;
    float const dz = position.z - centre.z;
    float const distance = std::sqrt(dx * dx + dy * dy + dz * dz);
    if (distance <= radius || distance <= 0)
        return position;
    float const scale = radius / distance;
    return { centre.x + dx * scale, centre.y + dy * scale, centre.z + dz * scale };
}

inline AbObjective AbMake(AbAction action, AbWhy why, std::int32_t node, AbPoint const& point)
{
    AbObjective objective;
    objective.action = action;
    objective.why = why;
    objective.node = node;
    objective.point = point;
    return objective;
}

} // namespace detail

// The defender's step at the node it answers: the banner is used while the enemy's column is the answer (the core refuses
// that click on our own contested banner), otherwise the bot stands by the node. Both steps keep the node's own point, and the
// click/stand answer is held like an attacker's at the node (AbContestClick): on a node both teams fight on the answer also
// flipped every second, walking the bot to the live banner and back to the point.
inline AbObjective AbDefendStep(AbObjectiveFacts const& facts, AbContestMemory& contest, std::int32_t node,
    std::uint32_t nowMs)
{
    std::size_t const index = std::size_t(node);
    AbNodeState const state = facts.nodes[index];
    bool const click = AbContestClick(contest, node, AbEnemyContested(state, facts.side),
        AbEnemyHeld(state, facts.side), nowMs);
    return detail::AbMake(AbClickAction(click, state, facts.side, facts.clickBlocked[index]), AbWhy::Defend, node,
        facts.nodePoints[index]);
}

// Rule 2 without the defender's memory: the nearest node an enemy is taking, then the nearest node our side still holds, then
// the home node.
inline AbObjective AbChooseDefenderStep(AbObjectiveFacts const& facts, AbMemory& memory, std::uint32_t nowMs)
{
    using detail::AbMake;

    AbContestMemory& contest = memory.contest;
    // The fallback pick below keeps its node only while that pick is the answer; every other branch resolves it.
    std::int32_t const keptFallback = memory.fallbackNode;
    memory.fallbackNode = -1;

    // Rule 2: a defender saves the nearest node an enemy is taking. The node state does not say who held it before, so a
    // neutral node the enemy has just claimed counts too: contesting it is the defender's job either way.
    std::int32_t best = -1;
    float bestDistance = 0;
    for (std::int32_t node = 0; node < std::int32_t(kAbNodeBannerCount); ++node)
    {
        std::size_t const index = std::size_t(node);
        if (facts.clickBlocked[index] || facts.routeBlocked[index] ||
            !AbEnemyContested(facts.nodes[index], facts.side))
            continue;
        float const distance = detail::AbDistance(facts.position, facts.nodePoints[index]);
        if (best < 0 || distance < bestDistance)
        {
            best = node;
            bestDistance = distance;
        }
    }
    if (best >= 0)
        return AbDefendStep(facts, contest, best, nowMs);

    // With nothing to save, stand at the nearest node our side still holds.
    for (std::int32_t node = 0; node < std::int32_t(kAbNodeBannerCount); ++node)
    {
        std::size_t const index = std::size_t(node);
        if (facts.routeBlocked[index] || !AbOursHeld(facts.nodes[index], facts.side))
            continue;
        float const distance = detail::AbDistance(facts.position, facts.nodePoints[index]);
        if (best < 0 || distance < bestDistance)
        {
            best = node;
            bestDistance = distance;
        }
    }
    if (best >= 0)
        return AbMake(AbAction::Hold, AbWhy::Garrison, best,
            detail::AbHoldPoint(facts.nodePoints[std::size_t(best)], facts.position, kAbDefendStandYd));

    // Holding nothing yet: hold a home node we already contest, otherwise take it back. A home node whose route the host
    // refused takes no walk for the shared retry window, so the defender takes the nearest reachable node instead of re-pathing
    // to the same point every few seconds.
    std::int32_t const home = AbHomeNode(facts.side);
    std::size_t const homeIndex = std::size_t(home);
    if (!facts.routeBlocked[homeIndex])
    {
        AbNodeState const state = facts.nodes[homeIndex];
        bool const click = AbContestClick(contest, home, !AbOursContested(state, facts.side),
            AbEnemyHeld(state, facts.side), nowMs);
        if (!click)
            return detail::AbMake(AbAction::Hold, AbWhy::AssaultHold, home,
                detail::AbHoldPoint(facts.nodePoints[homeIndex], facts.position, kAbHoldYd));
        // A blocked banner falls through to the nearest reachable node below; the held click answer stands by for a tick the
        // node reads as ours.
        if (!facts.clickBlocked[homeIndex])
        {
            AbAction const action = AbClickAction(click, state, facts.side, false);
            return action == AbAction::Click
                ? detail::AbMake(AbAction::Click, AbWhy::Assault, home, facts.nodePoints[homeIndex])
                : detail::AbMake(AbAction::Hold, AbWhy::AssaultHold, home,
                    detail::AbHoldPoint(facts.nodePoints[homeIndex], facts.position, kAbHoldYd));
        }
    }

    best = -1;
    float bestDistance2d = 0;
    for (std::int32_t node = 0; node < std::int32_t(kAbNodeBannerCount); ++node)
    {
        std::size_t const index = std::size_t(node);
        if (facts.routeBlocked[index])
            continue;
        if (!AbOursContested(facts.nodes[index], facts.side) && facts.clickBlocked[index])
            continue;
        float const distance = detail::AbDistance(facts.position, facts.nodePoints[index]);
        if (best < 0 || distance < bestDistance2d)
        {
            best = node;
            bestDistance2d = distance;
        }
    }
    if (best >= 0)
    {
        // The pick keeps the node it took while that node still answers: the distance order of two reachable nodes swaps by a
        // few yards as the bot walks, and a fresh nearest pick each tick walked it between them. Another node takes over only
        // when it is clearly nearer (kAbNearestSwitchYd) or the current one stopped answering.
        std::int32_t const current = keptFallback;
        if (current >= 0 && current < std::int32_t(kAbNodeBannerCount) && current != best &&
            !facts.routeBlocked[std::size_t(current)] &&
            (AbOursContested(facts.nodes[std::size_t(current)], facts.side) || !facts.clickBlocked[std::size_t(current)]))
        {
            float const currentDistance = detail::AbDistance(facts.position, facts.nodePoints[std::size_t(current)]);
            if (currentDistance <= bestDistance2d + kAbNearestSwitchYd)
                best = current;
        }
        memory.fallbackNode = best;
        std::size_t const index = std::size_t(best);
        bool const click = AbContestClick(contest, best, !AbOursContested(facts.nodes[index], facts.side),
            AbEnemyHeld(facts.nodes[index], facts.side), nowMs);
        AbAction const action = AbClickAction(click, facts.nodes[index], facts.side, facts.clickBlocked[index]);
        return action == AbAction::Click
            ? AbMake(AbAction::Click, AbWhy::Assault, best, facts.nodePoints[index])
            : detail::AbMake(AbAction::Hold, AbWhy::AssaultHold, best,
                detail::AbHoldPoint(facts.nodePoints[index], facts.position, kAbHoldYd));
    }
    return AbMake(AbAction::Hold, AbWhy::Start, -1, facts.start);
}

// Adopts the defender's answer into its memory, restarting the dwell of the choice it just picked, and forgets it for any
// other step.
inline void AbRememberDefence(AbMemory& memory, std::uint32_t nowMs, AbObjective const& objective)
{
    if (objective.why != AbWhy::Defend && objective.why != AbWhy::Garrison)
    {
        memory.defence = AbDefendMemory{};
        return;
    }
    memory.defence.why = objective.why;
    memory.defence.node = objective.node;
    memory.defence.sinceMs = nowMs;
    if (objective.why == AbWhy::Defend)
        memory.defence.lastEnemyMs = nowMs;
}

inline AbObjective AbChooseObjective(AbObjectiveFacts const& facts, AbMemory& memory, std::uint32_t nowMs)
{
    using detail::AbMake;

    // Rule 0: a bot a human commands has no objective of its own.
    if (facts.bound)
        return AbObjective();

    // Rule 1: the match has not started yet.
    if (!facts.inProgress)
        return AbMake(AbAction::Hold, AbWhy::Start, -1, facts.start);

    // A node of ours that is occupied confirms the contest there: the click/wait answer is done, so the next contest at that
    // node starts fresh instead of inheriting the old answer's hold window.
    if (memory.contest.node >= 0 && memory.contest.node < std::int32_t(kAbNodeBannerCount) &&
        AbOursHeld(facts.nodes[std::size_t(memory.contest.node)], facts.side))
        memory.contest = AbContestMemory{};

    if (facts.attacker)
    {
        // Rule 3: the side's order; ours are skipped, a node our team already assaulted is held until it flips. Both teams'
        // attackers on one node flip its column every second, so the click or the hold the order picked there is kept
        // (AbContestClick) instead of re-deciding it every tick. The node is picked first and only its own memory is touched:
        // a node the order skips must not reset the answer the chosen one is holding.
        std::int32_t chosen = -1;
        for (std::int32_t node : (facts.side == BgSide::Alliance ? kAbAllianceOrder : kAbHordeOrder))
        {
            std::size_t const index = std::size_t(node);
            AbNodeState const state = facts.nodes[index];
            if (AbOursHeld(state, facts.side) || facts.routeBlocked[index])
                continue;
            if (AbOursContested(state, facts.side))
            {
                if (facts.holdExpired[index])
                    continue;
                chosen = node;
                break;
            }
            // A node both teams have kept contesting past the give-up window is no longer worth the fight, whichever column
            // is live this second: the order walks on to the next node.
            if (AbEnemyContested(state, facts.side) && facts.holdExpired[index])
                continue;
            if (facts.clickBlocked[index])
                continue;
            chosen = node;
            break;
        }
        if (chosen >= 0)
        {
            std::size_t const index = std::size_t(chosen);
            AbNodeState const state = facts.nodes[index];
            bool const click = AbContestClick(memory.contest, chosen, !AbOursContested(state, facts.side),
                AbEnemyHeld(state, facts.side), nowMs);
            AbAction const action = AbClickAction(click, state, facts.side, facts.clickBlocked[index]);
            return action == AbAction::Click
                ? AbMake(AbAction::Click, AbWhy::Assault, chosen, facts.nodePoints[index])
                : AbMake(AbAction::Hold, click ? AbWhy::Assault : AbWhy::AssaultHold, chosen,
                    detail::AbHoldPoint(facts.nodePoints[index], facts.position, kAbHoldYd));
        }

        // Every node of the order is ours: garrison the nearest one.
        std::int32_t best = -1;
        float bestDistance = 0;
        for (std::int32_t node = 0; node < std::int32_t(kAbNodeBannerCount); ++node)
        {
            std::size_t const index = std::size_t(node);
            if (facts.routeBlocked[index] || !AbOursHeld(facts.nodes[index], facts.side))
                continue;
            float const distance = detail::AbDistance(facts.position, facts.nodePoints[index]);
            if (best < 0 || distance < bestDistance)
            {
                best = node;
                bestDistance = distance;
            }
        }
        if (best >= 0)
            return AbMake(AbAction::Hold, AbWhy::Garrison, best,
                detail::AbHoldPoint(facts.nodePoints[std::size_t(best)], facts.position, kAbDefendStandYd));
        return AbMake(AbAction::Hold, AbWhy::Start, -1, facts.start);
    }

    // Rule 2: the defender keeps its answer while the fight at that node lasts. Both teams' attackers on one node make the
    // core's column alternate between the two contested states every second, so a fresh pick each tick walked the defender
    // between that node and its home. A defend choice outlives the enemy's last contest by kAbDefendHoldMs only: after that
    // the picker answers a newer assault, and a node the enemy holds, one whose route is refused or whose banner is blocked
    // ends it at once. A garrisoned node ends it as soon as it is contested, and after kAbDefendHoldMs.
    AbDefendMemory& defence = memory.defence;
    if (defence.node >= 0 && defence.node < std::int32_t(kAbNodeBannerCount))
    {
        std::size_t const index = std::size_t(defence.node);
        AbNodeState const state = facts.nodes[index];
        if (defence.why == AbWhy::Defend)
        {
            bool const enemy = AbEnemyContested(state, facts.side);
            if (enemy)
                defence.lastEnemyMs = nowMs;
            if (!facts.routeBlocked[index] && !facts.clickBlocked[index] &&
                (enemy || (!AbEnemyHeld(state, facts.side) && nowMs - defence.lastEnemyMs < kAbDefendHoldMs)))
            {
                memory.fallbackNode = -1;   // the memory answers, not last tick's fallback pick
                return AbDefendStep(facts, memory.contest, defence.node, nowMs);
            }
        }
        if (defence.why == AbWhy::Garrison && !facts.routeBlocked[index] && AbOursHeld(state, facts.side) &&
            nowMs - defence.sinceMs < kAbDefendHoldMs)
        {
            memory.fallbackNode = -1;
            return AbMake(AbAction::Hold, AbWhy::Garrison, defence.node,
                detail::AbHoldPoint(facts.nodePoints[index], facts.position, kAbDefendStandYd));
        }
    }

    AbObjective const objective = AbChooseDefenderStep(facts, memory, nowMs);
    AbRememberDefence(memory, nowMs, objective);
    return objective;
}

// A one-off choice with no memory behind it.
inline AbObjective AbChooseObjective(AbObjectiveFacts const& facts)
{
    AbMemory memory;
    return AbChooseObjective(facts, memory, 0);
}

inline constexpr char const* AbWhyWord(AbWhy why)
{
    switch (why)
    {
        case AbWhy::Start: return "start";
        case AbWhy::Assault: return "assault";
        case AbWhy::AssaultHold: return "assault-hold";
        case AbWhy::Defend: return "defend";
        case AbWhy::Garrison: return "garrison";
        default: return "-";
    }
}

// All twenty node world states must be scoped to map 529. The first failing id, or 0 when all pass.
template <typename IsScopedFn>
inline std::int32_t AbFirstUnscopedNodeWorldState(IsScopedFn&& isScoped)
{
    for (std::int32_t node = 0; node < std::int32_t(kAbNodeBannerCount); ++node)
        for (std::int32_t column = 0; column < 4; ++column)
        {
            std::int32_t const id = kAbNodeStateWorldStates[node] + column;
            if (!isScoped(id))
                return id;
        }
    return 0;
}

} // namespace bg
} // namespace TortoiseBots
