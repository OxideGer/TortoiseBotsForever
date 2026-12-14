// The duplicate guard of the companion suite, without the core: a mutating request (buy, hire, turn in) is admitted once per
// caller while it is in flight and for a short time after it, so a double click, a resent add-on message or two open windows
// cannot spend twice. Tested standalone by forever/tools/test_ext_guard.cpp.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_map>

namespace TortoiseBots::ext::pure
{
class MutationGuard
{
public:
    explicit MutationGuard(std::uint64_t holdMs) : m_holdMs(holdMs) { }

    // False while the same caller's same request is still held. `request` names the effect (bot, item, amount), not the click.
    bool Admit(std::uint64_t caller, std::string_view request, std::uint64_t nowMs)
    {
        Sweep(nowMs);
        std::string key = std::to_string(caller);
        key.push_back('|');
        key.append(request);
        return m_until.emplace(std::move(key), nowMs + m_holdMs).second;
    }

    // A request that changed nothing may be repeated at once.
    void Release(std::uint64_t caller, std::string_view request)
    {
        std::string key = std::to_string(caller);
        key.push_back('|');
        key.append(request);
        m_until.erase(key);
    }

    std::size_t Size() const { return m_until.size(); }

private:
    void Sweep(std::uint64_t nowMs)
    {
        for (auto it = m_until.begin(); it != m_until.end();)
            it = it->second <= nowMs ? m_until.erase(it) : std::next(it);
    }

    std::uint64_t m_holdMs;
    std::unordered_map<std::string, std::uint64_t> m_until;
};
}
