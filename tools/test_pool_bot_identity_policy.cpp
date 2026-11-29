#include "../runtime/PoolBotIdentityPolicy.h"

#include <cstdlib>
#include <iostream>

#define CHECK(x) do { \
    if (!(x)) { \
        std::cerr << "Assertion failed at line " << __LINE__ << ": " #x "\n"; \
        std::exit(1); \
    } \
} while (0)

using TortoiseBots::BotIdentityFlags;
using TortoiseBots::EngineAnswersPoolBot;

namespace
{
BotIdentityFlags Flags(bool bot, bool pool, bool owned = false, bool free = false, bool master = false, bool hired = false)
{
    BotIdentityFlags flags;
    flags.bot = bot;
    flags.pool = pool;
    flags.owned = owned;
    flags.free = free;
    flags.master = master;
    flags.hired = hired;
    return flags;
}
}

int main()
{
    std::cout << "Starting TortoiseBots pool-bot identity tests...\n";

    // The only yes: a bot the pool scheduler logged in, masterless or bound.
    CHECK(EngineAnswersPoolBot(Flags(true, true)));
    CHECK(EngineAnswersPoolBot(Flags(true, true, false, true)));

    // A hire, an owner's alt, a console login and a free bot the pool did not start answer no.
    CHECK(!EngineAnswersPoolBot(Flags(true, false, false, false, true, true)));   // hire, master bound
    CHECK(!EngineAnswersPoolBot(Flags(true, false, true, false, true, false)));   // owned alt
    CHECK(!EngineAnswersPoolBot(Flags(true, false, true, true, false, false)));   // alt playing on its own
    CHECK(!EngineAnswersPoolBot(Flags(true, false, false, true, false, false)));  // free bot, not the pool's
    CHECK(!EngineAnswersPoolBot(Flags(true, false, false, false, true, false)));  // console login with a master
    CHECK(!EngineAnswersPoolBot(Flags(true, false, false, false, false, false))); // a bot with no pool flag

    // A real player and a character the host does not run are never pool bots, whatever the flags say.
    CHECK(!EngineAnswersPoolBot(Flags(false, false)));
    CHECK(!EngineAnswersPoolBot(Flags(false, true)));

    std::cout << "  [PASS] only a pool-scheduled bot is a pool bot\n";
    std::cout << "All pool-bot identity checks PASSED!\n";
    return 0;
}
