// The shopping trip's rules without the core (`remote <bot> errand ...`): what to buy under the cap, when a trip ends and why,
// and the one step the host takes next. Tested standalone by forever/tools/test_ext_remote_errand.cpp; the live trip is
// host/ext/TbExtRemoteErrand.cpp.
#pragma once

#include "host/ext/TbExtRemotePure.h"

#include <cstdint>
#include <string_view>

namespace TortoiseBots::ext::errand
{
inline constexpr std::uint32_t kTickMs = 1000;
inline constexpr std::uint32_t kStallMs = 20000;        // no yard gained for this long: the way is blocked
inline constexpr float kProgressYd = 3.0f;
inline constexpr float kDisplacedYd = 60.0f;            // further than any ground mount goes in one tick: something moved the bot
inline constexpr float kHomeYd = 6.0f;
inline constexpr std::uint32_t kMaxStops = 3;           // vendor spawns tried before the trip gives up

inline constexpr std::uint32_t kDefaultDistanceYd = 300;
inline constexpr std::uint32_t kMinDistanceYd = 50;
inline constexpr std::uint32_t kMaxDistanceYd = 1000;
inline constexpr std::uint32_t kDefaultMinutes = 10;
inline constexpr std::uint32_t kMinMinutes = 1;
inline constexpr std::uint32_t kMaxMinutes = 60;

struct Order
{
    enum class Op : std::uint8_t { Start, Cancel, Status, Invalid };
    Op op = Op::Invalid;
    std::uint32_t item = 0;
    std::uint32_t count = 0;
    std::uint64_t maxCopper = 0;
};

// `words[at]` is the first word after `errand`.
inline Order Parse(std::vector<std::string_view> const& words, std::size_t at)
{
    Order out;
    if (words.size() == at + 1 && words[at] == "cancel")
        out.op = Order::Op::Cancel;
    else if (words.size() == at + 1 && words[at] == "status")
        out.op = Order::Op::Status;
    else if (words.size() == at + 3 && remote::ParseNumber32(words[at], out.item) && out.item &&
        remote::ParseNumber32(words[at + 1], out.count) && out.count && out.count <= remote::kMaxPurchase &&
        remote::ParseNumber(words[at + 2], out.maxCopper) && out.maxCopper)
        out.op = Order::Op::Start;
    return out;
}

enum class Phase : std::uint8_t { ToVendor, ToHome };

enum class Outcome : std::uint8_t
{
    Running,
    Bought,
    // at the vendor: nothing was bought, the bot walks back
    PriceAboveCap,
    OutOfStock,
    NoMoney,
    NoBagSpace,
    VendorGone,
    Refused,
    // the trip ends where the bot stands
    Cancelled,
    PlayerOrder,
    Combat,
    Dead,
    MapChanged,
    Unreachable,
    Timeout,
    OwnerGone,
    SwitchedOff,
};

inline char const* CodeOf(Outcome outcome)
{
    switch (outcome)
    {
        case Outcome::Running: return "running";
        case Outcome::Bought: return "bought";
        case Outcome::PriceAboveCap: return "price-above-cap";
        case Outcome::OutOfStock: return "out-of-stock";
        case Outcome::NoMoney: return "no-money";
        case Outcome::NoBagSpace: return "bags-full";
        case Outcome::VendorGone: return "vendor-gone";
        case Outcome::Refused: return "refused";
        case Outcome::Cancelled: return "cancelled";
        case Outcome::PlayerOrder: return "player-order";
        case Outcome::Combat: return "combat";
        case Outcome::Dead: return "dead";
        case Outcome::MapChanged: return "map-changed";
        case Outcome::Unreachable: return "unreachable";
        case Outcome::Timeout: return "timeout";
        case Outcome::OwnerGone: return "owner-gone";
        case Outcome::SwitchedOff: return "switched-off";
    }
    return "refused";
}

struct Trip
{
    Phase phase = Phase::ToVendor;
    Outcome outcome = Outcome::Running;   // what the vendor visit came to, kept while the bot walks home
    bool ended = false;
    std::uint64_t startedMs = 0;
    std::uint64_t progressMs = 0;
    float nearest = -1.0f;                // the closest the bot has been to the goal of this leg
};

inline void StartLeg(Trip& trip, Phase phase, std::uint64_t nowMs)
{
    trip.phase = phase;
    trip.progressMs = nowMs;
    trip.nearest = -1.0f;
}

inline Trip Begin(std::uint64_t nowMs)
{
    Trip trip;
    trip.startedMs = nowMs;
    StartLeg(trip, Phase::ToVendor, nowMs);
    return trip;
}

struct Observation
{
    bool enabled = true;
    bool ownerHere = true;
    bool alive = true;
    bool inCombat = false;
    bool sameMap = true;          // same map and instance as at the start
    bool teleporting = false;
    float movedYd = 0.0f;         // since the last tick
    bool takenByOrder = false;    // another order or a trade owns the bot
    bool pathOk = true;           // the last route asked for leads towards the goal
    bool atGoal = false;          // the vendor can be dealt with, or the bot is back
    float distance = 0.0f;        // to the goal of this leg
    std::uint64_t nowMs = 0;
};

enum class Step : std::uint8_t { Walk, Buy, End };

inline Step Finish(Trip& trip, Outcome outcome)
{
    // A trip that bought its goods stays a success when only the walk home was cut short.
    if (trip.outcome == Outcome::Running || outcome == Outcome::Cancelled || outcome == Outcome::PlayerOrder)
        trip.outcome = trip.outcome == Outcome::Bought ? Outcome::Bought : outcome;
    trip.ended = true;
    return Step::End;
}

inline Step Advance(Trip& trip, Observation const& now, std::uint64_t maxMs)
{
    if (trip.ended)
        return Step::End;
    if (!now.enabled)
        return Finish(trip, Outcome::SwitchedOff);
    if (!now.ownerHere)
        return Finish(trip, Outcome::OwnerGone);
    if (!now.alive)
        return Finish(trip, Outcome::Dead);
    if (!now.sameMap || now.teleporting || now.movedYd > kDisplacedYd)
        return Finish(trip, Outcome::MapChanged);
    if (now.inCombat)
        return Finish(trip, Outcome::Combat);
    if (now.takenByOrder)
        return Finish(trip, Outcome::PlayerOrder);
    if (now.nowMs - trip.startedMs >= maxMs)
        return Finish(trip, Outcome::Timeout);
    if (now.atGoal)
        return trip.phase == Phase::ToVendor ? Step::Buy : Finish(trip, Outcome::Bought);
    if (!now.pathOk)
        return Finish(trip, Outcome::Unreachable);
    if (trip.nearest < 0.0f || now.distance <= trip.nearest - kProgressYd)
    {
        trip.nearest = now.distance;
        trip.progressMs = now.nowMs;
    }
    else if (now.nowMs - trip.progressMs >= kStallMs)
        return Finish(trip, Outcome::Unreachable);
    return Step::Walk;
}

// The vendor visit is over: the bot walks back whatever came of it. A trip buys at most once.
inline void Visited(Trip& trip, Outcome outcome, std::uint64_t nowMs)
{
    if (trip.ended || trip.phase != Phase::ToVendor)
        return;
    trip.outcome = outcome;
    StartLeg(trip, Phase::ToHome, nowMs);
}

struct Offer
{
    std::uint64_t basePrice = 0;   // of one bundle
    std::uint32_t bundle = 1;
    bool limited = false;
    std::uint32_t stock = 0;
};

struct Purchase
{
    Outcome outcome = Outcome::Refused;
    std::uint32_t count = 0;
    std::uint64_t price = 0;
};

// Whole bundles, never more than asked for, never above the cap or the purse.
inline Purchase Size(Offer const& offer, std::uint32_t wanted, std::uint64_t maxCopper, std::uint64_t money)
{
    Purchase out;
    std::uint32_t const bundle = offer.bundle ? offer.bundle : 1;
    if (wanted < bundle || bundle > remote::kMaxPurchase)
        return out;
    if (remote::ListPrice(offer.basePrice, bundle, bundle) > maxCopper)
    {
        out.outcome = Outcome::PriceAboveCap;
        return out;
    }
    std::uint32_t count = remote::BundledCount(wanted, bundle, offer.limited, offer.stock, false);
    if (!count)
    {
        out.outcome = Outcome::OutOfStock;
        return out;
    }
    while (count && remote::ListPrice(offer.basePrice, bundle, count) > std::min(maxCopper, money))
        count -= bundle;
    if (!count)
    {
        out.outcome = Outcome::NoMoney;
        return out;
    }
    out.outcome = Outcome::Bought;
    out.count = count;
    out.price = remote::ListPrice(offer.basePrice, bundle, count);
    return out;
}

// A route the bot may follow: a real one, or one that is only too long for a single query and still gains ground.
inline bool RouteLeadsOn(bool calculated, bool noPath, bool straightLine, bool incomplete, float distance, float endGap)
{
    if (!calculated || noPath || straightLine)
        return false;
    return !incomplete || endGap < distance - kProgressYd || endGap <= kHomeYd;
}

// A party line that tells the bots what to do: it names the bot first, or starts with a word that moves the party.
inline bool IsPartyOrder(std::string_view lowerLine, std::string_view lowerBot)
{
    std::vector<std::string_view> const words = remote::Words(lowerLine);
    if (words.empty())
        return false;
    if (words[0] == lowerBot)
        return true;
    for (std::string_view word : { "follow", "stay", "attack", "flee", "summon", "guard", "free", "stop", "come", "wait", "runaway" })
        if (words[0] == word)
            return true;
    return false;
}
}
