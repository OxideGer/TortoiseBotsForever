// The guild order travel conditions ("has guild travel order", "has guild order delivery").
//
// The host's order legs put these names on the travel target they set, and the travel layer reads them to keep the
// order trip alive (no leisure idle-out, no other purpose taking over). Unregistered, they read false and the travel
// layer dropped every farm trip before the bot moved. Here they answer from the host's order row: the legs already
// decide when a trip is allowed, so the value only says whether the order is still in that phase.

#include "playerbot/playerbot.h"
#include "playerbot/strategy/values/GuildValues.h"
#include "host/TbHostGuildOrders.h"
#include "runtime/GuildOrderContract.h"

using namespace ai;
using TortoiseBots::GuildOrders::OrderState;

namespace
{
bool OrderInState(Player* bot, OrderState state)
{
    if (!bot || !bot->IsAlive())
        return false;
    auto const row = tbhost::guild_orders::FindOrder(bot->GetGUID().GetCounter());
    return row && row->state == state;
}
} // namespace

bool HasGuildTravelOrderValue::Calculate()
{
    return OrderInState(bot, OrderState::Working);
}

bool HasGuildOrderDeliveryValue::Calculate()
{
    return OrderInState(bot, OrderState::Delivering);
}

namespace ai
{
bool GuildOrderKeepsBotActive(Player* bot)
{
    if (!bot)
        return false;
    auto const row = tbhost::guild_orders::FindOrder(bot->GetGUID().GetCounter());
    return row && !row->cancelled && !TortoiseBots::GuildOrders::IsFinished(row->state);
}
} // namespace ai
