#include "host/TbHostGuildOrderDeliver.h"
#include "host/TbHostGuildOrderAccess.h"
#include "host/TbHostGuildOrderFarm.h"
#include "host/TbHostTaxi.h"

#include "playerbot/PlayerbotAI.h"
#include "playerbot/strategy/AiObjectContext.h"
#include "playerbot/strategy/actions/ChooseTravelTargetAction.h"
#include "playerbot/TravelMgr.h"
#include "PlayerbotAIStorage.h"

#include "runtime/GuildOrderDeliveryPolicy.h"

#include "DatabaseEnv.h"
#include "host/TbWorldQueryHelpers.h"
#include "Guild.h"
#include "GuildMgr.h"
#include "GameTime.h"
#include "ObjectMgr.h"
#include "Player.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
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
// A point this close to hostile town guards is not a delivery point: the
// walk would cross their camp.
constexpr float kGuardedTownScanYd = 60.0f;
// A trip at least this long is one a real player would fly; below it the bot
// walks (the flight planner's own minimum, FlightErrandPolicy.h).
constexpr float kDeliveryFlyTripYd = 1500.0f;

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
};

class DeliveryDestination final : public ai::TravelDestination
{
public:
    DeliveryDestination(uint32_t purpose, ai::WorldPosition const& point)
        : purpose(purpose), point(point) {}

    std::string GetTitle() const override { return "guild order delivery"; }
    std::string GetShortName() const override
    {
        return purpose == uint32(ai::TravelDestinationPurpose::Mail) ? "mailbox" : "guild vault";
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
    TravelMode mode = TravelMode::Any;
    bool built = false;
    bool lentTravelOnce = false;
    // The walk to one candidate started here, in server uptime ms: a walk
    // that outlives the stall budget hands the stock over from where the bot
    // stands instead of walking the same hostile ground again.
    uint32_t armedAtMs = 0;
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

// ForeverCore's guild bank is a GAMEOBJECT_TYPE_GUILD_BANK vault, not a
// banker NPC: the item and money handlers only accept that gameobject within
// its interaction distance. Every vault spawn on the world map is a possible
// walk target; the list is read once and then distance-checked per tick.
struct VaultPoint
{
    uint32_t mapId = 0;
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
};

std::vector<VaultPoint> const& VaultPoints()
{
    static std::vector<VaultPoint> const points = []()
    {
        std::vector<VaultPoint> out;
        std::vector<uint32_t> entries;
        // Two guarded single-table reads: the module must never issue a raw
        // world query (test_addon_hint_wiring), and ForeverCore aborts on a
        // statement naming a missing column.
        if (QueryResult templates = WorldQueryCompat("SELECT `entry` FROM `gameobject_template` WHERE `type` = 34"))
        {
            do
                entries.push_back(templates->Fetch()[0].GetUInt32());
            while (templates->NextRow());
        }
        for (uint32_t entry : entries)
        {
            std::string const sql = "SELECT `map`, `position_x`, `position_y`, `position_z` FROM `gameobject` "
                "WHERE `id` = " + std::to_string(entry);
            if (QueryResult spawns = WorldQueryCompat(sql.c_str()))
            {
                do
                {
                    Field* fields = spawns->Fetch();
                    VaultPoint point;
                    point.mapId = fields[0].GetUInt32();
                    point.x = fields[1].GetFloat();
                    point.y = fields[2].GetFloat();
                    point.z = fields[3].GetFloat();
                    out.push_back(point);
                } while (spawns->NextRow());
            }
        }
        return out;
    }();
    return points;
}

// The nearest vaults on the bot's map, nearest first. A point in the opposing
// faction's home territory or beside its town guards is skipped, like a
// mailbox; a few are kept so an unreachable one does not strand the walk.
void CollectVaultPoints(Player* bot, std::vector<Candidate>& out)
{
    ai::WorldPosition const botPos(bot);
    std::vector<Candidate> found;
    for (VaultPoint const& vault : VaultPoints())
    {
        if (vault.mapId != bot->GetMapId())
            continue;
        ai::WorldPosition const point(vault.mapId, vault.x, vault.y, vault.z);
        if (point.IsEnemyHomeZoneFor(bot->GetTeam()))
            continue;
        if (point.IsGuardedHostileTownFor(bot, kGuardedTownScanYd, false))
            continue;
        Candidate candidate;
        candidate.mapId = vault.mapId;
        candidate.x = vault.x;
        candidate.y = vault.y;
        candidate.z = vault.z;
        candidate.sqDistance = point.sqDistance2d(botPos);
        candidate.banker = true;
        found.push_back(candidate);
    }
    std::sort(found.begin(), found.end(),
        [](Candidate const& a, Candidate const& b) { return a.sqDistance < b.sqDistance; });
    if (found.size() > 4)
        found.resize(4);
    out.insert(out.end(), found.begin(), found.end());
}

// One spawn point per destination entry, nearest first, on the bot's own
// continent. A point in the opposing faction's home territory or beside its
// town guards is skipped: a mailbox in an enemy camp is not worth the walk.
void CollectPoints(Player* bot, uint32_t purpose, size_t limit, std::vector<Candidate>& out)
{
    ai::PlayerTravelInfo const info(bot);
    ai::WorldPosition const botPos(bot);
    std::vector<Candidate> found;
    for (ai::TravelDestination* dest : sTravelMgr.GetDestinations(info, purpose, {}, false, 0.0f))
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
            if (point->IsGuardedHostileTownFor(bot, kGuardedTownScanYd, false))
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
            best.banker = false;
        }
        if (bestDistance < FLT_MAX)
            found.push_back(best);
    }

    std::sort(found.begin(), found.end(),
        [](Candidate const& a, Candidate const& b) { return a.sqDistance < b.sqDistance; });
    if (found.size() > limit)
        found.resize(limit);
    out.insert(out.end(), found.begin(), found.end());
}

// Whether the bot can fly to a point: it knows a taxi node near it and the
// taxi graph joins that node to the bot's own master. The nearest node to a
// mailbox is often one the bot never visited, so the nearest KNOWN node is
// what it can actually land on. A point at the bot's node is already there.
bool FlyableTo(Player* bot, uint32_t botTaxiNode, Candidate const& point)
{
    if (!bot)
        return false;
    uint32_t const node = tbhost::taxi::NearestKnownNode(bot, point.mapId, point.x, point.y, point.z);
    if (!node)
        return false;
    if (node == botTaxiNode)
        return true;
    if (!botTaxiNode)
        return false;
    return tbhost::taxi::NodeRoute(bot, botTaxiNode, node).size() >= 2;
}

void BuildCandidates(Player* bot, uint64_t guildId, TravelMode mode, std::vector<Candidate>& out)
{
    // The cap applies after the reachable filter: a nearer point the bot
    // cannot fly to must not push a flyable one out of the list.
    std::vector<Candidate> bankers;
    std::vector<Candidate> mail;
    bool const wantBank = mode != TravelMode::MailboxOnly &&
        (mode == TravelMode::BankerOnly ? HasWithdrawableBankTab(bot, guildId) : HasUsableBankTab(bot, guildId));
    bool const wantMail = mode != TravelMode::BankerOnly;
    if (wantBank)
        CollectVaultPoints(bot, bankers);
    if (wantMail)
        CollectPoints(bot, uint32(ai::TravelDestinationPurpose::Mail), 16, mail);
    out.clear();
    out.reserve(bankers.size() + mail.size());
    out.insert(out.end(), bankers.begin(), bankers.end());
    out.insert(out.end(), mail.begin(), mail.end());
    if (out.empty())
        return;

    // A far point the bot cannot fly to is a walk across hostile ground. Keep
    // it only when nothing better exists, so a delivery from a far zone uses
    // a mailbox on a flight route instead of dying on the road; with no
    // flyable point at all the nearest ones stay and the bot walks.
    Team const team = bot->GetTeam();
    uint32_t const botTaxiNode = sObjectMgr->GetNearestTaxiNode(bot->GetPositionX(), bot->GetPositionY(),
        bot->GetPositionZ(), bot->GetMapId(), team);
    auto reachable = [&](Candidate const& point)
    {
        return point.sqDistance < kDeliveryFlyTripYd * kDeliveryFlyTripYd ||
            FlyableTo(bot, botTaxiNode, point);
    };
    if (std::any_of(out.begin(), out.end(), reachable))
        out.erase(std::remove_if(out.begin(), out.end(), [&](Candidate const& point) { return !reachable(point); }),
            out.end());

    // Banker points first (the guild tab is preferred), then mailboxes; each
    // group stays nearest-first from CollectPoints.
    std::vector<Candidate> kept;
    kept.reserve(out.size());
    size_t bankerCount = 0;
    size_t mailbox = 0;
    for (Candidate const& point : out)
        if (point.banker ? bankerCount++ < 4 : mailbox++ < 6)
            kept.push_back(point);
    out.swap(kept);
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
    // The delivery row pins the engine's trip to its own phase, like the farm
    // leg's condition: the trip never idles out as a leisure stay, and no
    // other purpose's request takes the travel target while it runs. The
    // value caches for ten seconds; force it now, or a stale "working" answer
    // cools the trip down for a minute on its very first status check.
    std::vector<std::string> conditions;
    if (ai::Value<bool>* delivering = context->GetValue<bool>("has guild order delivery"))
    {
        delivering->Reset();
        if (delivering->Get())
            conditions.emplace_back("has guild order delivery");
    }
    // A working order walking to a banker for a reagent is not delivering:
    // the same leg must stay pinned under the working-order condition or the
    // travel layer idles it out as a leisure stay.
    if (conditions.empty())
        conditions.emplace_back("has guild travel order");
    target->SetConditions(conditions);
    if (ai::Value<std::string>* purpose = context->GetValue<std::string>("manual string", "future travel purpose"))
        purpose->Set("guild order");
    if (ai::Value<std::string>* detail = context->GetValue<std::string>("manual string", "future travel detail"))
        detail->Set(trip.candidates[trip.index].banker ? "guild vault" : "guild mail");
    // A far delivery point is a flight trip like any other long walk: the
    // flight master is the intermediate target and the bot flies instead of
    // crossing several hostile zones on foot.
    ai::DecideFlightPlanForTarget(ai, bot, target);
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

// The core gates withdrawals with the per-tab daily slots (a rank right with
// a positive limit), not with a separate right bit, so ask the same stored
// rows the startup grant writes.
bool HasWithdrawableBankTab(Player* bot, uint64_t guildId)
{
    if (!bot || !guildId)
        return false;
    Guild const* guild = sGuildMgr->GetGuildById(guildId);
    Guild::Member const* member = guild ? guild->GetMember(bot->GetGUID()) : nullptr;
    if (!member)
        return false;
    if (member->IsRank(GuildRankId::GuildMaster))
        return true;
    return tbhost::guild_order_access::RankMayWithdrawItems(uint32_t(guildId), uint32_t(member->GetRankId()));
}

HandOffDistances NearestHandOffDistances(Player* bot, uint64_t guildId)
{
    HandOffDistances out;
    if (!bot || !guildId)
        return out;
    std::vector<Candidate> points;
    BuildCandidates(bot, guildId, TravelMode::Any, points);
    for (Candidate const& point : points)
    {
        float const distance = std::sqrt(point.sqDistance);
        if (point.banker)
            out.bankYd = std::min(out.bankYd, distance);
        else
            out.mailYd = std::min(out.mailYd, distance);
    }
    return out;
}

bool StepTravel(Player* bot, uint32_t botGuidLow, uint64_t guildId, uint32_t itemId, std::string& outReason,
    TravelMode mode)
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
    if (tripPtr && (tripPtr->itemId != itemId || tripPtr->mode != mode))
    {
        DropTarget(bot, *tripPtr);
        tripPtr.reset();
    }
    if (!tripPtr)
        tripPtr = std::make_unique<Trip>();
    Trip& trip = *tripPtr;
    trip.itemId = itemId;
    trip.mode = mode;
    if (tbhost::guild_order_farm::LendTripMovement(bot, ai))
        trip.lentTravelOnce = true;

    if (!trip.built)
    {
        BuildCandidates(bot, guildId, mode, trip.candidates);
        trip.built = true;
    }
    if (trip.candidates.empty())
    {
        outReason = "cannot: travel";
        return false;
    }

    ai::WorldPosition const botPos(bot);

    // A walk that keeps fighting or dying at the same place never reaches the
    // box. The budget runs from the first arming of the current point (not
    // from the last tick: a bot that is only free of combat now and then
    // still spends it); on expiry the caller mails from where the bot stands.
    if (trip.armedAtMs)
    {
        uint32_t const onPointSec = (GameTime::GetGameTimeMS() - trip.armedAtMs) / 1000;
        if (TortoiseBots::GuildOrders::DeliveryWalkStalled(onPointSec))
        {
            DropTarget(bot, trip);
            trip.destination.reset();
            trip.armedAtMs = 0;
            outReason = "cannot: travel";
            return false;
        }
    }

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
            trip.armedAtMs = 0;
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
        bool const fresh = !trip.destination;
        if (fresh)
        {
            trip.destination = std::make_unique<DeliveryDestination>(
                candidate.banker ? uint32(ai::TravelDestinationPurpose::GenericRpg)
                                 : uint32(ai::TravelDestinationPurpose::Mail),
                ai::WorldPosition(candidate.mapId, candidate.x, candidate.y, candidate.z));
            trip.armedAtMs = GameTime::GetGameTimeMS();
        }

        ai::TravelTarget* target = TravelTargetFor(bot);
        if (!target)
        {
            outReason = "cannot: travel";
            return false;
        }

        // The travel target's clock is twice the straight walk; fights, a
        // death and the flight-master staging outlast it on a real trip. Its
        // expiry, and the cooldown the engine parks a destination in after a
        // stop, are re-armed rather than spent, so the walk stays on one
        // mailbox instead of jumping to a farther one. A point the engine
        // dropped after its failed-move budget is spent: retrying it walks
        // into the same wall.
        ai::TravelDestination* const held = target->GetDestination();
        bool const samePoint = held == trip.destination.get();
        bool const nullDestination = !held || dynamic_cast<ai::NullTravelDestination*>(held) != nullptr;
        bool const targetActive = target->IsActive() &&
            target->GetStatus() != ai::TravelStatus::TRAVEL_STATUS_COOLDOWN;
        TortoiseBots::GuildOrders::DeliveryTripAction const step =
            TortoiseBots::GuildOrders::DeliveryTripStep(samePoint, targetActive, nullDestination);
        // A fresh candidate is always armed; one the engine dropped for its
        // failed moves is replaced on the next pass.
        if (fresh || step == TortoiseBots::GuildOrders::DeliveryTripAction::ReArm)
        {
            if (!SetTarget(bot, trip))
            {
                outReason = "cannot: travel";
                return false;
            }
            break;
        }
        if (step == TortoiseBots::GuildOrders::DeliveryTripAction::Keep)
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
