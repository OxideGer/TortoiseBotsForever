// The hurt log's only production entry: see TbRunHurtLog.h. Built with TORTOISEBOTS_SLICE1 only (the run facts are part of that build).
#include "host/run/TbRunHurtLog.h"

#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1

#include "host/run/TbRunFactsPure.h"

#include <mutex>

namespace TortoiseBots
{
namespace run
{
namespace hurtlog
{
namespace
{
std::mutex& LogMutex()
{
    static std::mutex mutex;
    return mutex;
}
facts::HurtLog& Log()
{
    static facts::HurtLog log;
    return log;
}
} // namespace

void Note(std::uint64_t attacker, std::uint32_t nowMs)
{
    std::lock_guard<std::mutex> lock(LogMutex());
    Log().Note(attacker, nowMs);
}

bool Within(std::uint64_t attacker, std::uint32_t nowMs)
{
    std::lock_guard<std::mutex> lock(LogMutex());
    return Log().Within(attacker, nowMs);
}

} // namespace hurtlog
} // namespace run
} // namespace TortoiseBots

#endif
