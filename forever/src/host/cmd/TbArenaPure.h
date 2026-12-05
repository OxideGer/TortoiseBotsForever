// #902 combat arena: the pure half of `.tb arena` (host/cmd/TbArena.cpp). When a fight is over and what it is called. No core
// header; tested by forever/tools/test_arena_pure.cpp (g++ -std=c++17 -I. forever/tools/test_arena_pure.cpp).
#pragma once

#include <cstdint>

namespace TortoiseBots
{
namespace arena
{
enum class Outcome { Running, Won, Died, Broke, Timeout };

inline char const* OutcomeName(Outcome o)
{
    switch (o)
    {
        case Outcome::Won: return "won";
        case Outcome::Died: return "died";
        case Outcome::Broke: return "broke";
        case Outcome::Timeout: return "timeout";
        default: return "running";
    }
}

constexpr std::uint32_t kTimeoutMs = 120000;
// No living spawn has fought the bot for this long: the bot ran away or the spawns gave up (evade).
constexpr std::uint32_t kBrokeMs = 10000;
constexpr int kMaxCount = 5;

// One update of a running fight. mobsAlive counts the spawns still alive; noContactMs is how long no living spawn has had the bot
// as its victim or been the bot's victim.
inline Outcome Judge(bool botDead, int mobsAlive, std::uint32_t elapsedMs, std::uint32_t noContactMs)
{
    if (botDead)
        return Outcome::Died;
    if (mobsAlive <= 0)
        return Outcome::Won;
    if (elapsedMs >= kTimeoutMs)
        return Outcome::Timeout;
    if (noContactMs >= kBrokeMs)
        return Outcome::Broke;
    return Outcome::Running;
}
} // namespace arena
} // namespace TortoiseBots
