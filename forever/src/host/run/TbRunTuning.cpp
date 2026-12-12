// Slice 6, host package C6: see TbRunTuning.h. Built with TORTOISEBOTS_SLICE1 only.
#include "host/run/TbRunTuning.h"

#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1

#include "runtime/DungeonRunTuning.h"

#include "Config.h"
#include "Log.h"

#include <algorithm>
#include <cstdint>
#include <sstream>
#include <string>

namespace TortoiseBots
{
namespace run
{
namespace tuning
{

using DungeonRun::RestLines;
using DungeonRun::RunTuning;
using DungeonRun::SetTuning;

namespace
{

// One value in its range; a value outside it is clamped to the nearer end and named in the load's one log line.
template <typename T>
T Bounded(char const* key, T value, T lo, T hi, std::string& clamped)
{
    T const bounded = std::clamp(value, lo, hi);
    if (bounded == value)
        return bounded;
    if (!clamped.empty())
        clamped += ", ";
    clamped += std::string(key) + "=" + std::to_string(value) + " (" + std::to_string(lo) + "-" + std::to_string(hi) + ")";
    return bounded;
}

std::string RestLinesText(RestLines const& lines)
{
    return std::to_string(lines.startHealth) + " " + std::to_string(lines.startHealerMana) + " " +
        std::to_string(lines.startMana) + " " + std::to_string(lines.endHealth) + " " +
        std::to_string(lines.endHealerMana) + " " + std::to_string(lines.endMana);
}

// The six lines ("start health, start healer mana, start mana, end health, end healer mana, end mana"), each percent
// clamped to 1-100 and an end line raised to its start line (an end under its start never rests). A text that is not
// six numbers keeps the fallback and is named in the log line.
void ReadRestLines(char const* key, RestLines const& fallback, RestLines& out, std::string& clamped)
{
    std::string const text = sConfigMgr->GetStringDefault(key, RestLinesText(fallback));
    std::uint32_t raw[6] = {};
    std::istringstream in(text);
    std::size_t got = 0;
    while (got < 6 && (in >> raw[got]))
        ++got;
    if (got != 6)
    {
        if (!clamped.empty())
            clamped += ", ";
        clamped += std::string(key) + "=\"" + text + "\" (not six numbers, none kept)";
        out = fallback;
        return;
    }
    std::uint32_t pct[6] = {};
    for (std::size_t i = 0; i < 6; ++i)
        pct[i] = std::clamp<std::uint32_t>(raw[i], 1u, 100u);
    RestLines lines{pct[0], pct[1], pct[2], pct[3], pct[4], pct[5]};
    lines.endHealth = std::max(lines.endHealth, lines.startHealth);
    lines.endHealerMana = std::max(lines.endHealerMana, lines.startHealerMana);
    lines.endMana = std::max(lines.endMana, lines.startMana);
    bool const changed = pct[0] != raw[0] || pct[1] != raw[1] || pct[2] != raw[2] || pct[3] != raw[3] ||
        pct[4] != raw[4] || pct[5] != raw[5] || lines.endHealth != pct[3] ||
        lines.endHealerMana != pct[4] || lines.endMana != pct[5];
    if (changed)
    {
        if (!clamped.empty())
            clamped += ", ";
        clamped += std::string(key) + "=\"" + text + "\" (each 1-100, an end at least its start)";
    }
    out = lines;
}

// A key in seconds, kept in milliseconds like the run's own clocks.
std::uint32_t SecondsOf(char const* key, std::uint32_t fallbackMs, std::int32_t lo, std::int32_t hi, std::string& clamped)
{
    std::int32_t const sec = Bounded<std::int32_t>(key, sConfigMgr->GetIntDefault(key, std::int32_t(fallbackMs / 1000u)),
        lo, hi, clamped);
    return std::uint32_t(sec) * 1000u;
}

} // namespace

void LoadConfig()
{
    RunTuning const defaults{};
    RunTuning tuning = defaults;
    std::string clamped;

    tuning.restCapMs = SecondsOf("TortoiseBots.Run.RestCapSec", defaults.restCapMs, 10, 600, clamped);
    tuning.patrolWaitMs = SecondsOf("TortoiseBots.Run.PatrolWaitSec", defaults.patrolWaitMs, 5, 600, clamped);
    tuning.patrolPullCycleMs = SecondsOf("TortoiseBots.Run.PatrolLapSec", defaults.patrolPullCycleMs, 10, 600, clamped);
    tuning.patrolLapMaxWaitMs = SecondsOf("TortoiseBots.Run.PatrolWaitCapSec", defaults.patrolLapMaxWaitMs, 60, 3600, clamped);
    tuning.pullStallMs = SecondsOf("TortoiseBots.Run.PullStallSec", defaults.pullStallMs, 30, 1800, clamped);
    tuning.idleStallMs = SecondsOf("TortoiseBots.Run.IdleStallSec", defaults.idleStallMs, 30, 1800, clamped);
    tuning.walkMovingCapMs = SecondsOf("TortoiseBots.Run.WalkMovingCapSec", defaults.walkMovingCapMs, 30, 1800, clamped);
    tuning.walkFloorHealthPct = std::uint32_t(Bounded<std::int32_t>("TortoiseBots.Run.WalkFloorHealthPct",
        sConfigMgr->GetIntDefault("TortoiseBots.Run.WalkFloorHealthPct", std::int32_t(defaults.walkFloorHealthPct)), 1, 100, clamped));
    tuning.deepUnitYd = Bounded<float>("TortoiseBots.Run.DeepUnitYd",
        sConfigMgr->GetFloatDefault("TortoiseBots.Run.DeepUnitYd", defaults.deepUnitYd), 1.0f, 20.0f, clamped);
    tuning.wadeDepthYd = Bounded<float>("TortoiseBots.Run.WadeDepthYd",
        sConfigMgr->GetFloatDefault("TortoiseBots.Run.WadeDepthYd", defaults.wadeDepthYd), 0.5f, 5.0f, clamped);
    ReadRestLines("TortoiseBots.Run.RestLines", defaults.restLines, tuning.restLines, clamped);
    ReadRestLines("TortoiseBots.Run.LightRestLines", defaults.lightRestLines, tuning.lightRestLines, clamped);

    if (!clamped.empty())
        TC_LOG_WARN("tortoisebots", "TortoiseBots: run tuning clamped ({}); a value outside its range is clamped, never refused", clamped);
    SetTuning(tuning);
}

} // namespace tuning
} // namespace run
} // namespace TortoiseBots

#endif
