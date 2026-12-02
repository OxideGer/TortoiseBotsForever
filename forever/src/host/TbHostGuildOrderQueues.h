#pragma once

// The guild order queues (TBF #155, #609): the world-thread banker pass of the
// gold refund queue. The sub-order placement tick runs beside it from the bot
// manager (TickSubOrderPlacement in TbHostGuildOrders.h). The refund rules are
// the pure policy in runtime/GuildOrderRefundPolicy.h; the sub-order queue and
// scan rules are runtime/GuildOrderSubOrderQueue.h and
// runtime/GuildOrderSubOrderPolicy.h.
#include <cstdint>

class Player;

namespace tbhost
{
namespace guild_orders
{

// World thread, from the bot manager's idle pass beside TickBotOrder: repay
// unspent guild gold at a guild banker in reach (walking to one within the
// order visit distance). A bot with nothing owed costs one store lookup.
void TickGuildOrderQueues(Player* bot);
// A bot left the world: its banker scan is forgotten, so a previous session
// never delays the next one.
void ForgetGuildOrderQueueSession(uint32_t botGuidLow);

} // namespace guild_orders
} // namespace tbhost
