#include "host/TbHostGuildOrderDeliver.h"
#include "host/TbHostGuildOrderAccess.h"
#include "host/TbHostGuildOrderFarm.h"

#include "host/travel/TbTravelCore.h"

#include "playerbot/PlayerbotAI.h"
#include "playerbot/strategy/AiObjectContext.h"
#include "playerbot/TravelMgr.h"
#include "PlayerbotAIStorage.h"

#include "Guild.h"
#include "GuildMgr.h"
#include "ObjectMgr.h"
#include "Player.h"

#include <algorithm>
#include <cfloat>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <vector>

namespace tbhost
{
namespace guild_order_deliver
{

namespace
{

// The travel target counts the point reached inside this radius and hands
// over to the local walk (the delivery provider reaches 300 yd).
constexpr float kDeliveryReachYd = 30.0f;

// One delivery point the walk may still use. Delivery points are taken from
// the boot destination map, so no database read runs here.
struct Candidate
{
    uint32_t mapId = 0;
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float sqDistance = 0.0f;
    bool banker = false;
    bool capital = false;
};

class DeliveryDestination final : public ai::TravelDestination
{
public:
    DeliveryDestination(uint32_t purpose, ai::WorldPosition const& point)
        : purpose(purpose), point(point) {}

    std::string GetTitle() const override { return "guild order delivery"; }
    std::string GetShortName() const override
    {
        return purpose == uint32(ai::TravelDestinationPurpose::Mail) ? "mailbox" : "guild banker";
    }
    int32_t GetEntry() const override { return 0; }
    ai::TravelDestinationPurpose GetPurpose() const override
    {
        return ai::TravelDestinationPurpose(purpose);
    }

    bool IsIn(ai::WorldPosition const& pos, float radius = 0.0f) const override
    {
        if (pos.GetMapId() != point.GetMapId())
            return false;
        float const reach = radius > 0.0f ? radius : kDeliveryReachYd;
        return point.sqDistance2d(pos) <= reach * reach;
    }
    bool IsPossible(ai::PlayerTravelInfo const&) const override { return true; }
    // Combat is not a reason to forget the trip: a bot that fights its way
    // through a zone must keep walking to the same point afterwards.
    bool IsActive(Player* bot, ai::PlayerTravelInfo const&) const override
    {
        return bot && bot->IsAlive();
    }

    ai::WorldPosition& Point() { return point; }
    ai::WorldPosition const& Point() const { return point; }

private:
    uint32_t purpose = 0;
    ai::WorldPosition point;
};

struct Trip
{
    uint32_t itemId = 0;
    bool built = false;
    bool lentTravelOnce = false;
    std::vector<Candidate> candidates;
    size_t index = 0;
    std::unique_ptr<DeliveryDestination> destination;
};

std::mutex& TripMutex()
{
    static std::mutex mutex;
    return mutex;
}

std::unordered_map<uint32_t, std::unique_ptr<Trip>>& Trips()
{
    static std::unordered_map<uint32_t, std::unique_ptr<Trip>> trips;
    return trips;
}

// Every guild banker template the client knows: the fixed service ids plus
// whatever gossip offers the guild bank. Built once; the entries only filter
// the destination map lookup.
std::vector<int32> const& GuildBankerEntries()
{
    static std::vector<int32> const entries = []()
    {
        std::vector<int32> found = { 62008, 62009, 62010, 62011, 62012, 80917, 80918 };
        for (auto const& [entry, info] : sObjectMgr->GetCreatureTemplates())
        {
            if (std::find(found.begin(), found.end(), int32(entry)) != found.end())
                continue;
            if (tbhost::travel::GuildBankerGossip(&info))
                found.push_back(int32(entry));
        }
        return found;
    }();
    return entries;
}

// One spawn point per destination entry, nearest first, on the bot's own
// continent. A capital point is preferred over a mailbox in a hostile camp,
// like the engine's own order travel search.
void CollectPoints(Player* bot, uint32_t purpose, std::vector<int32> const& entries, bool banker,
    size_t limit, std::vector<Candidate>& out)
{
    ai::PlayerTravelInfo const info(bot);
    ai::WorldPosition const botPos(bot);
    std::vector<Candidate> found;
    for (ai::TravelDestination* dest : sTravelMgr.GetDestinations(info, purpose, entries, false, 0.0f))
    {
        if (!dest)
            continue;
        Candidate best;
        float bestDistance = FLT_MAX;
        for (ai::WorldPosition* point : dest->GetPoints())
        {
            if (!point || point->GetMapId() != bot->GetMapId())
                continue;
            if (point->IsEnemyHomeZoneFor(bot->GetTeam()))
                continue;
            float const distance = point->sqDistance2d(botPos);
            if (distance >= bestDistance)
                continue;
            bestDistance = distance;
            best.mapId = point->GetMapId();
            best.x = point->getX();
            best.y = point->getY();
            best.z = point->getZ();
            best.sqDistance = distance;
            best.banker = banker;
            best.capital = point->HasAreaFlag(AreaFlags::LinkedChat);
        }
        if (bestDistance < FLT_MAX)
            found.push_back(best);
    }

    bool const capital = std::any_of(found.begin(), found.end(), [](Candidate const& c) { return c.capital; });
    found.erase(std::remove_if(found.begin(), found.end(),
        [capital](Candidate const& c) { return capital && !c.capital; }), found.end());
    std::sort(found.begin(), found.end(),
        [](Candidate const& a, Candidate const& b) { return a.sqDistance < b.sqDistance; });
    if (found.size() > limit)
        found.resize(limit);
    out.insert(out.end(), found.begin(), found.end());
}

void BuildCandidates(Player* bot, uint64_t guildId, std::vector<Candidate>& out)
{
    out.clear();
    if (HasUsableBankTab(bot, guildId))
        CollectPoints(bot, uint32(ai::TravelDestinationPurpose::GenericRpg), GuildBankerEntries(), true, 4, out);
    CollectPoints(bot, uint32(ai::TravelDestinationPurpose::Mail), {}, false, 6, out);
}

ai::TravelTarget* TravelTargetFor(Player* bot)
{
    PlayerbotAI* ai = PlayerbotAIStorage::Instance().GetAI(bot);
    if (!ai)
        return nullptr;
    ai::AiObjectContext* context = ai->GetAiObjectContext();
    if (!context)
        return nullptr;
    ai::Value<ai::TravelTarget*>* value = context->GetValue<ai::TravelTarget*>("travel target");
    return value ? value->Get() : nullptr;
}

void DropTarget(Player* bot, Trip& trip)
{
    ai::TravelTarget* target = TravelTargetFor(bot);
    if (!target || !trip.destination)
        return;
    if (target->GetDestination() == trip.destination.get())
        sTravelMgr.SetNullTravelTarget(target);
}

bool SetTarget(Player* bot, Trip& trip)
{
    if (!trip.destination || trip.index >= trip.candidates.size())
        return false;
    PlayerbotAI* ai = PlayerbotAIStorage::Instance().GetAI(bot);
    if (!ai)
        return false;
    ai::AiObjectContext* context = ai->GetAiObjectContext();
    if (!context)
        return false;
    ai::Value<ai::TravelTarget*>* value = context->GetValue<ai::TravelTarget*>("travel target");
    ai::TravelTarget* target = value ? value->Get() : nullptr;
    if (!target)
        return false;

    target->SetTarget(trip.destination.get(), &trip.destination->Point());
    target->SetRetry(true, 0);
    target->SetRetry(false, 0);
    target->SetConditions({});
    if (ai::Value<std::string>* purpose = context->GetValue<std::string>("manual string", "future travel purpose"))
        purpose->Set("guild order");
    if (ai::Value<std::string>* detail = context->GetValue<std::string>("manual string", "future travel detail"))
        detail->Set(trip.candidates[trip.index].banker ? "guild banker" : "guild mail");
    return true;
}

} // namespace

// A bought tab the bot's live rank may deposit into (the rank's tab rights,
// cached a minute); the deposit itself still answers through the provider,
// so a tab that fills up mid-walk falls back to mail.
bool HasUsableBankTab(Player* bot, uint64_t guildId)
{
    if (!bot || !guildId)
        return false;
    Guild const* guild = sGuildMgr->GetGuildById(guildId);
    Guild::Member const* member = guild ? guild->GetMember(bot->GetGUID()) : nullptr;
    if (!member)
        return false;
    return tbhost::guild_order_access::RankMayDepositItems(uint32_t(guildId), uint32_t(member->GetRankId()));
}

bool StepTravel(Player* bot, uint32_t botGuidLow, uint64_t guildId, uint32_t itemId, std::string& outReason)
{
    outReason.clear();
    if (!bot || !bot->IsInWorld() || !bot->FindMap())
    {
        outReason = "not-in-world";
        return false;
    }
    // A companion is lent the walk like the farm trip; a stay or guard is
    // the player's own order and the delivery does not fight it.
    PlayerbotAI* ai = PlayerbotAIStorage::Instance().GetAI(bot);
    if (!tbhost::guild_order_farm::CanDriveFarmTrip(ai))
    {
        outReason = "cannot: travel";
        return false;
    }
    if (!botGuidLow || !itemId)
    {
        outReason = "cannot: travel";
        return false;
    }

    std::lock_guard<std::mutex> lock(TripMutex());
    std::unique_ptr<Trip>& tripPtr = Trips()[botGuidLow];
    if (tripPtr && tripPtr->itemId != itemId)
    {
        DropTarget(bot, *tripPtr);
        tripPtr.reset();
    }
    if (!tripPtr)
        tripPtr = std::make_unique<Trip>();
    Trip& trip = *tripPtr;
    trip.itemId = itemId;
    if (tbhost::guild_order_farm::LendTripMovement(bot, ai))
        trip.lentTravelOnce = true;

    if (!trip.built)
    {
        BuildCandidates(bot, guildId, trip.candidates);
        trip.built = true;
    }
    if (trip.candidates.empty())
    {
        outReason = "cannot: travel";
        return false;
    }

    ai::WorldPosition const botPos(bot);

    // A point the bot already reached (but still could not hand in: the
    // spawn is gone, behind geometry, or across a zone line) is spent.
    if (trip.index < trip.candidates.size())
    {
        Candidate const& current = trip.candidates[trip.index];
        ai::WorldPosition const point(current.mapId, current.x, current.y, current.z);
        if (point.sqDistance2d(botPos) <= kDeliveryReachYd * kDeliveryReachYd)
        {
            DropTarget(bot, trip);
            trip.destination.reset();
            ++trip.index;
        }
    }

    for (;;)
    {
        if (trip.index >= trip.candidates.size())
        {
            outReason = "cannot: travel";
            return false;
        }
        Candidate const& candidate = trip.candidates[trip.index];
        if (!trip.destination)
            trip.destination = std::make_unique<DeliveryDestination>(
                candidate.banker ? uint32(ai::TravelDestinationPurpose::GenericRpg)
                                 : uint32(ai::TravelDestinationPurpose::Mail),
                ai::WorldPosition(candidate.mapId, candidate.x, candidate.y, candidate.z));

        ai::TravelTarget* target = TravelTargetFor(bot);
        if (!target)
        {
            outReason = "cannot: travel";
            return false;
        }
        if (target->GetDestination() != trip.destination.get())
        {
            if (!SetTarget(bot, trip))
            {
                outReason = "cannot: travel";
                return false;
            }
            break;
        }
        // Our own target expired on failed moves: the next point is closer
        // to a working delivery than restarting this one forever.
        if (target->IsActive())
            break;
        // The engine still holds this destination: let go of it before it is
        // freed, or the next read of the travel target uses freed memory.
        DropTarget(bot, trip);
        trip.destination.reset();
        ++trip.index;
    }

    outReason = "walking";
    return true;
}

void ClearTrip(Player* bot)
{
    if (!bot)
        return;
    uint32_t const botGuidLow = bot->GetGUID().GetCounter();
    std::lock_guard<std::mutex> lock(TripMutex());
    auto it = Trips().find(botGuidLow);
    if (it == Trips().end())
        return;
    if (it->second)
    {
        DropTarget(bot, *it->second);
        if (it->second->lentTravelOnce)
            if (PlayerbotAI* ai = PlayerbotAIStorage::Instance().GetAI(bot);
                ai && !ai->HasStrategy("travel", BotState::BOT_STATE_NON_COMBAT))
                ai->ChangeStrategy("-travel once", BotState::BOT_STATE_NON_COMBAT);
    }
    Trips().erase(it);
}

void ForgetTrip(uint32_t botGuidLow)
{
    if (!botGuidLow)
        return;
    std::lock_guard<std::mutex> lock(TripMutex());
    Trips().erase(botGuidLow);
}

} // namespace guild_order_deliver
} // namespace tbhost
