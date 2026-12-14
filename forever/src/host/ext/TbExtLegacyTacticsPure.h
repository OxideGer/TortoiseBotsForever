// One player's plan for one boss, as the older panels word it, and how it is stored. Without the core; the live half is
// TbExtLegacyTactics.cpp. Tested standalone by forever/tools/test_ext_legacy.cpp.
#pragma once

#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>

namespace TortoiseBots::ext::legacy
{
enum class KillOrder : std::uint8_t { Any, Adds, Boss };

struct BossPlan
{
    KillOrder order = KillOrder::Any;
    bool noAoe = false;
    bool spot = false;            // the tank holds the boss at x, y, z
    std::uint32_t map = 0;
    float x = 0, y = 0, z = 0;

    bool Empty() const { return order == KillOrder::Any && !noAoe && !spot; }
};

// The words behind `tactics: `. False: none of them. `tank here` needs the spot set by the caller.
inline bool ApplyTactic(BossPlan& plan, std::string_view word)
{
    if (word == "adds first")
        plan.order = KillOrder::Adds;
    else if (word == "boss first")
        plan.order = KillOrder::Boss;
    else if (word == "any order")
        plan.order = KillOrder::Any;
    else if (word == "no aoe")
        plan.noAoe = true;
    else if (word == "aoe ok")
        plan.noAoe = false;
    else if (word == "clear")
        plan = BossPlan{};
    else if (word == "tank here")
        plan.spot = true;
    else
        return false;
    return true;
}

// "<order> <no aoe> <spot> <map> <x> <y> <z>"
inline std::string WritePlan(BossPlan const& plan)
{
    char out[110];
    std::snprintf(out, sizeof(out), "%u %u %u %u %.1f %.1f %.1f", unsigned(plan.order), unsigned(plan.noAoe), unsigned(plan.spot), plan.map,
        double(plan.x), double(plan.y), double(plan.z));
    return out;
}

inline bool ReadPlan(std::string const& text, BossPlan& plan)
{
    unsigned order = 0, noAoe = 0, spot = 0, map = 0;
    float x = 0, y = 0, z = 0;
    if (std::sscanf(text.c_str(), "%u %u %u %u %f %f %f", &order, &noAoe, &spot, &map, &x, &y, &z) != 7 || order > 2)
        return false;
    plan = { KillOrder(order), noAoe != 0, spot != 0, map, x, y, z };
    return true;
}
}
