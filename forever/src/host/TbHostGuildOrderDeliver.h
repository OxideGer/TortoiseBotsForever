#pragma once

// Delivery travel leg for a guild order: a bot that holds the order's amount
// (or the bagful it hands in) but stands away from any guild bank or mailbox
// walks to the nearest delivery point on its own continent. The hand-in
// itself stays with IDeliveryProvider::Deliver once a point is in reach; this
// leg only chooses the walk, so a farm order filled in the wild can still
// deliver instead of ending no-source.
//
// World thread only: the order tick calls it, and the order store clears it on
// logout/stop. The candidate points come from the travel manager's
// destination map (built once at boot); the per-tick work is distance checks.

#include <cstdint>
#include <limits>
#include <string>

class Player;

namespace tbhost
{
namespace guild_order_deliver
{

// What the walk is allowed to use: a finished delivery picks the nearest
// banker or mailbox; an interim reagent has one known home.
enum class TravelMode : uint8_t
{
    Any = 0,        // a banker first, then a mailbox (finished delivery)
    BankerOnly = 1, // a reagent banked for the crafter
    MailboxOnly = 2 // a reagent that goes by mail
};

struct HandOffDistances
{
    // Yards to the nearest usable point on the bot's map; kNone when the guild
    // has no such point the bot could reach (or no usable tab at all).
    float bankYd = std::numeric_limits<float>::max();
    float mailYd = std::numeric_limits<float>::max();
};

// True when the guild has a bought tab the bot's live rank may deposit into.
// The delivery provider and the leg both read it, so the row only chooses a
// banker when the deposit can actually land.
bool HasUsableBankTab(Player* bot, uint64_t guildId);

// True when the bot's rank may take items out of a bought tab (the core's
// per-tab daily slots, never a separate right bit). A sub-order only banks a
// reagent when the crafting bot can withdraw it again.
bool HasWithdrawableBankTab(Player* bot, uint64_t guildId);

// Nearest banker and mailbox the delivery leg could reach on this map, for
// the interim hand-off's bank/mail distance choice. A guild with no usable
// deposit tab reports no banker.
HandOffDistances NearestHandOffDistances(Player* bot, uint64_t guildId);

// One tick of the leg: start or keep the walk to a delivery point. True while
// the bot is on its way (or stands at its point and the next tick hands in).
// False with a reason when no bank or mailbox exists on the bot's continent.
bool StepTravel(Player* bot, uint32_t botGuidLow, uint64_t guildId, uint32_t itemId,
    std::string& outReason, TravelMode mode = TravelMode::Any);

// The leg ended (order stopped, delivered, cancelled, or another leg owns the
// bot): drop the travel target and the per-bot trip state.
void ClearTrip(Player* bot);

// The bot left the world: forget the trip state without touching the engine.
void ForgetTrip(uint32_t botGuidLow);

} // namespace guild_order_deliver
} // namespace tbhost
