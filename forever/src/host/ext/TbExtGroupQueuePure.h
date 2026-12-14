// The `lfg` verb without the core: its words and the order the waiting players are served in. Tested by
// forever/tools/test_ext_group_queue.cpp.
#pragma once

#include "host/ext/TbExtWirePure.h"

#include <algorithm>
#include <cstdint>
#include <string_view>
#include <utility>
#include <vector>

namespace TortoiseBots::ext::groupqueue
{
enum class Action : std::uint8_t
{
    None,
    Join,
    Status,
    Leave
};

struct Request
{
    Action action = Action::None;
    std::uint32_t dungeon = 0;
    std::string_view role;
};

inline Request Parse(std::string_view args)
{
    Request request;
    std::vector<std::string_view> const words = pure::Words(args);
    if (words.size() == 1 && words[0] == "status")
        request.action = Action::Status;
    else if (words.size() == 1 && words[0] == "leave")
        request.action = Action::Leave;
    else if (words.size() == 3 && words[0] == "join" && (words[2] == "tank" || words[2] == "healer" || words[2] == "dps"))
    {
        request.dungeon = static_cast<std::uint32_t>(pure::PositiveNumber(words[1], 4294967295ull));
        request.role = words[2];
        if (request.dungeon)
            request.action = Action::Join;
    }
    return request;
}

// First come, first served: the keys by the number drawn when each player joined. The store is keyed by character, so its own
// order would hand the only free tank to the older character instead of the earlier request.
inline std::vector<std::uint64_t> ServeOrder(std::vector<std::pair<std::uint64_t, std::uint64_t>> joinedAndKey)
{
    std::sort(joinedAndKey.begin(), joinedAndKey.end());
    std::vector<std::uint64_t> keys;
    keys.reserve(joinedAndKey.size());
    for (auto const& [joined, key] : joinedAndKey)
        keys.push_back(key);
    return keys;
}

// The queue fills parties of five. 0 = the size is unknown and the core decides.
inline bool FitsParty(std::uint32_t maxPlayers)
{
    return maxPlayers <= 5;
}
}
