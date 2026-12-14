// `remote <bot> errand <item> <count> <maxCopper>|cancel|status`: the owner's alt walks to a vendor on its map, buys under the cap and
// walks back. Off by default (TortoiseBots.Remote.Errand). The decisions are TbExtRemoteErrandPure.h; here are the live facts, the
// core's pathing and the purchase. One creature search per vendor, no database work, at most one step per trip and second.
#include "host/ext/TbExtRemoteErrand.h"
#include "host/ext/panel/PanelCompat.h"
#include "host/ext/TbExtRemote.h"

#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1

#include "host/ext/TbExtRemoteErrandPure.h"

#include "TbBotMgr.h"
#include "host/TbAddonChannel.h"
#include "host/TbHostAltBots.h"
#include "host/TbHostDowntime.h"
#include "host/TbHostGuildOrders.h"
#include "host/TbHostTown.h"
#include "runtime/HireLifecycle.h"

#include "CellImpl.h"
#include "Chat.h"
#include "Config.h"
#include "DB2Stores.h"
#include "GridNotifiers.h"
#include "GridNotifiersImpl.h"
#include "Log.h"
#include "Map.h"
#include "MotionMaster.h"
#include "ObjectAccessor.h"
#include "ObjectMgr.h"
#include "PathGenerator.h"
#include "WorldSession.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <list>
#include <mutex>
#include <unordered_map>

namespace TortoiseBots::ext::remote
{
namespace
{
using errand::Outcome;
using errand::Phase;
using errand::Step;

constexpr float kSearchYd = 20.0f;

struct Spawn
{
    std::uint32_t entry = 0;
    std::uint32_t faction = 0;
    Position at;
};

struct LiveTrip
{
    ObjectGuid bot;
    ObjectGuid owner;
    std::uint32_t ownerBnet = 0;
    std::string name;
    errand::Order order;
    errand::Trip state;
    std::uint32_t mapId = 0;
    std::uint32_t instanceId = 0;
    Position home;
    Position last;
    std::vector<Spawn> stops;        // nearest first; the front one is where the bot is heading
    ObjectGuid vendor;
    bool searched = false;
    std::uint32_t got = 0;
    std::uint64_t spent = 0;
};

// World thread only, but for the count, which the chat hook reads.
std::unordered_map<ObjectGuid, LiveTrip>& Trips()
{
    static std::unordered_map<ObjectGuid, LiveTrip> trips;
    return trips;
}

std::atomic<std::uint32_t> g_out{ 0 };
std::atomic<bool> g_enabled{ false };
std::atomic<std::uint32_t> g_maxDistance{ errand::kDefaultDistanceYd };
std::atomic<std::uint32_t> g_maxMinutes{ errand::kDefaultMinutes };

struct ChatOrder
{
    ObjectGuid speaker;
    ObjectGuid bot;
};
std::mutex g_chatLock;
std::vector<ChatOrder> g_chatOrders;

// mapId -> every vendor spawn of the open world. Built once.
std::unordered_map<std::uint32_t, std::vector<Spawn>> const& Vendors()
{
    static std::unordered_map<std::uint32_t, std::vector<Spawn>> const index = []
    {
        std::unordered_map<std::uint32_t, std::vector<Spawn>> out;
        for (auto const& [spawnId, data] : sObjectMgr->GetAllCreatureData())
        {
            CreatureTemplate const* proto = sObjectMgr->GetCreatureTemplate(data.id);
            if (!proto || !(data.npcflag.value_or(proto->npcflag) & UNIT_NPC_FLAG_VENDOR) || !sObjectMgr->GetNpcVendorItemList(data.id))
                continue;
            MapEntry const* map = sMapStore.LookupEntry(data.mapId);
            if (map && !map->Instanceable())
                out[data.mapId].push_back({ data.id, proto->faction, data.spawnPoint });
        }
        return out;
    }();
    return index;
}

bool ListsForCoin(std::uint32_t entry, std::uint32_t item)
{
    VendorItemData const* list = sObjectMgr->GetNpcVendorItemList(entry);
    return list && std::any_of(list->m_items.begin(), list->m_items.end(),
        [item](VendorItem const& row) { return row.item == item && row.Type == ITEM_VENDOR_TYPE_ITEM && !row.ExtendedCost; });
}

std::vector<Spawn> FindStops(Player* bot, std::uint32_t item)
{
    std::vector<Spawn> out;
    auto const onMap = Vendors().find(bot->GetMapId());
    if (onMap == Vendors().end())
        return out;
    float const reach = float(g_maxDistance.load(std::memory_order_relaxed));
    FactionTemplateEntry const* self = bot->GetFactionTemplateEntry();
    for (Spawn const& spawn : onMap->second)
    {
        if (bot->GetExactDist(spawn.at) > reach || !ListsForCoin(spawn.entry, item))
            continue;
        FactionTemplateEntry const* faction = sFactionTemplateStore.LookupEntry(spawn.faction);
        if (!faction || !self || !faction->IsHostileTo(self))
            out.push_back(spawn);
    }
    std::sort(out.begin(), out.end(),
        [bot](Spawn const& a, Spawn const& b) { return bot->GetExactDistSq(a.at) < bot->GetExactDistSq(b.at); });
    if (out.size() > errand::kMaxStops)
        out.resize(errand::kMaxStops);
    return out;
}

bool Reachable(Player* bot, Position const& goal)
{
    // The navigation mesh comes with the terrain of the grid.
    if (Map* map = bot->FindMap())
        map->LoadGrid(goal.GetPositionX(), goal.GetPositionY());
    PathGenerator path(bot);
    bool const calculated = path.CalculatePath(goal.GetPositionX(), goal.GetPositionY(), goal.GetPositionZ());
    PathType const type = path.GetPathType();
    G3D::Vector3 const& end = path.GetActualEndPosition();
    return errand::RouteLeadsOn(calculated, type & PATHFIND_NOPATH, type & (PATHFIND_SHORTCUT | PATHFIND_NOT_USING_PATH),
        type & (PATHFIND_INCOMPLETE | PATHFIND_SHORT), bot->GetExactDist(goal), goal.GetExactDist(end.x, end.y, end.z));
}

// The same stand-down as the downtime window's: a follow or chase generator left behind would start the bot again.
void StandDown(Player* bot)
{
    bot->StopMoving();
    if (MotionMaster* motion = bot->GetMotionMaster(); motion->GetCurrentMovementGeneratorType() != IDLE_MOTION_TYPE)
    {
        motion->Clear();
        motion->MoveIdle();
    }
}

bool Walking(Player* bot)
{
    return bot->GetMotionMaster()->GetCurrentMovementGeneratorType() == POINT_MOTION_TYPE;
}

std::string StatusRow(LiveTrip const& trip, char const* state)
{
    return Join("REMOTE_ERRAND", { trip.name, state, std::to_string(trip.order.item), std::to_string(trip.got),
        std::to_string(trip.order.count), std::to_string(trip.spent), std::to_string(trip.order.maxCopper) });
}

char const* StateOf(LiveTrip const& trip)
{
    return trip.state.phase == Phase::ToVendor ? "going" : "returning";
}

std::string EndText(Player* owner, LiveTrip const& trip)
{
    std::string const& bot = trip.name;
    switch (trip.state.outcome)
    {
        case Outcome::Bought:
            return bot + Pick(owner, " is done shopping: ", " ist fertig mit dem Einkauf: ") + std::to_string(trip.got) +
                Pick(owner, " bought for ", " gekauft, Kosten ") + std::to_string(trip.spent) + Pick(owner, " copper.", " Kupfer.");
        case Outcome::PriceAboveCap:
            return bot + Pick(owner, " bought nothing: the price is above your limit.", " hat nichts gekauft: Der Preis liegt \xC3\xBC" "ber deinem Limit.");
        case Outcome::OutOfStock:
            return bot + Pick(owner, " bought nothing: the vendor has run out of it.", " hat nichts gekauft: Der H\xC3\xA4ndler hat nichts mehr davon.");
        case Outcome::NoMoney:
            return bot + Pick(owner, " bought nothing: not enough money.", " hat nichts gekauft: Das Geld reicht nicht.");
        case Outcome::NoBagSpace:
            return bot + Pick(owner, " bought nothing: the bags are full.", " hat nichts gekauft: Die Taschen sind voll.");
        case Outcome::VendorGone:
            return bot + Pick(owner, " bought nothing: the vendor is not there.", " hat nichts gekauft: Der H\xC3\xA4ndler ist nicht da.");
        case Outcome::Cancelled:
        case Outcome::PlayerOrder:
            return bot + Pick(owner, " stopped the shopping trip on your order.", " hat den Einkauf auf deinen Befehl abgebrochen.");
        case Outcome::Combat:
            return bot + Pick(owner, " stopped the shopping trip: combat.", " hat den Einkauf abgebrochen: Kampf.");
        case Outcome::Dead:
            return bot + Pick(owner, " died on the shopping trip.", " ist beim Einkauf gestorben.");
        case Outcome::Unreachable:
            return bot + Pick(owner, " stopped the shopping trip: no way there.", " hat den Einkauf abgebrochen: kein Weg dorthin.");
        case Outcome::Timeout:
            return bot + Pick(owner, " stopped the shopping trip: it took too long.", " hat den Einkauf abgebrochen: Es hat zu lange gedauert.");
        default:
            return bot + Pick(owner, " broke off the shopping trip.", " hat den Einkauf abgebrochen.");
    }
}

// Takes the trip out first: the bot is the engine's again before anything else is told.
void Close(ObjectGuid const& guid, Outcome outcome)
{
    auto const it = Trips().find(guid);
    if (it == Trips().end())
        return;
    if (!it->second.state.ended)
        errand::Finish(it->second.state, outcome);
    LiveTrip const trip = std::move(it->second);
    Trips().erase(it);
    g_out.store(std::uint32_t(Trips().size()), std::memory_order_relaxed);

    if (Player* bot = ObjectAccessor::FindPlayer(guid); bot && Walking(bot))
        StandDown(bot);
    if (Player* owner = ObjectAccessor::FindConnectedPlayer(trip.owner); owner && owner->GetSession())
    {
        addon::Send(owner, StatusRow(trip, errand::CodeOf(trip.state.outcome)));
        ChatHandler(owner->GetSession()).SendSysMessage("TortoiseBots: " + EndText(owner, trip));
    }
    TC_LOG_INFO("tortoisebots", "[errand] end bot={} outcome={} item={} bought={} copper={}", trip.name,
        errand::CodeOf(trip.state.outcome), trip.order.item, trip.got, trip.spent);
}

bool NextStop(LiveTrip& trip, std::uint64_t now)
{
    if (trip.stops.size() < 2)
        return false;
    trip.stops.erase(trip.stops.begin());
    trip.vendor.Clear();
    trip.searched = false;
    errand::StartLeg(trip.state, Phase::ToVendor, now);
    return true;
}

Creature* VendorOf(Player* bot, LiveTrip& trip)
{
    if (trip.searched)
        return trip.vendor.IsEmpty() ? nullptr : ObjectAccessor::GetCreature(*bot, trip.vendor);
    if (trip.stops.empty() || bot->GetExactDist(trip.stops.front().at) > kSearchYd)
        return nullptr;
    trip.searched = true;
    std::list<Creature*> found;
    Trinity::AllCreaturesOfEntryInRange check(bot, trip.stops.front().entry, kSearchYd * 2);
    Trinity::CreatureListSearcher<Trinity::AllCreaturesOfEntryInRange> searcher(bot, found, check);
    Cell::VisitGridObjects(bot, searcher, kSearchYd * 2);
    Creature* best = nullptr;
    for (Creature* creature : found)
        if (creature->IsAlive() && creature->InSamePhase(bot) && creature->IsVendor() && !creature->IsHostileTo(bot) &&
            (!best || bot->GetDistance(creature) < bot->GetDistance(best)))
            best = creature;
    if (best)
        trip.vendor = best->GetGUID();
    return best;
}

Outcome Shop(Player* bot, Creature* vendor, LiveTrip& trip)
{
    VendorOffer offer;
    bool listed = false;
    for (VendorOffer const& candidate : OffersOf(bot, vendor))
        if (candidate.item == trip.order.item)
        {
            offer = candidate;
            listed = true;
            break;
        }
    if (!listed)
        return Outcome::OutOfStock;
    errand::Purchase plan = errand::Size({ offer.basePrice, offer.bundle, offer.limited, offer.stock }, trip.order.count,
        trip.order.maxCopper, bot->GetMoney());
    if (plan.outcome != Outcome::Bought)
        return plan.outcome;
    while (plan.count && !CanCarry(bot, offer.item, plan.count))
        plan.count -= offer.bundle;
    if (!plan.count)
        return Outcome::NoBagSpace;
    BuyResult const result = Buy(bot, offer, plan.count, bot->GetItemCount(offer.item, false) + plan.count,
        ListPrice(offer.basePrice, offer.bundle, plan.count));
    trip.got = result.got;
    trip.spent = result.spent;
    return result.ok ? Outcome::Bought : Outcome::Refused;
}

void TickTrip(ObjectGuid const& guid, std::uint64_t now)
{
    auto const it = Trips().find(guid);
    if (it == Trips().end())
        return;
    LiveTrip& trip = it->second;
    Player* bot = ObjectAccessor::FindPlayer(guid);
    if (!bot || !bot->FindMap() || !bot->GetSession())
    {
        Close(guid, Outcome::MapChanged);
        return;
    }

    errand::Observation seen;
    Player* owner = ObjectAccessor::FindConnectedPlayer(trip.owner);
    BotMgr const& manager = BotMgr::Instance();
    seen.nowMs = now;
    seen.enabled = g_enabled.load(std::memory_order_relaxed);
    seen.ownerHere = owner && owner->GetSession() && manager.IsOwnedBot(guid) && manager.AddingOwnerBnetOf(guid) == trip.ownerBnet;
    seen.alive = bot->IsAlive();
    seen.inCombat = bot->IsInCombat();
    seen.sameMap = bot->GetMapId() == trip.mapId && bot->GetInstanceId() == trip.instanceId;
    seen.teleporting = bot->IsBeingTeleported() || bot->IsInFlight();
    seen.movedYd = bot->GetExactDist(trip.last);
    seen.takenByOrder = bot->GetTrader() || tbhost::guild_orders::OrderLegDrivesBot(std::uint32_t(guid.GetCounter()));
    trip.last = bot->GetPosition();

    Position goal = trip.home;
    Creature* vendor = nullptr;
    if (trip.state.phase == Phase::ToVendor)
    {
        vendor = seen.sameMap && !seen.teleporting ? VendorOf(bot, trip) : nullptr;
        if (trip.searched && !vendor)
        {
            if (!NextStop(trip, now))
                errand::Visited(trip.state, Outcome::VendorGone, now);
            return;
        }
        goal = vendor ? vendor->GetPosition() : trip.stops.front().at;
        seen.atGoal = vendor && tbhost::town::NpcIfCanInteract(bot, vendor->GetGUID(), UNIT_NPC_FLAG_VENDOR);
    }
    else
        seen.atGoal = bot->GetExactDist(goal) <= errand::kHomeYd;
    seen.distance = bot->GetExactDist(goal);
    // A route is asked for only where a new one is walked, not on every tick.
    bool const walking = Walking(bot);
    bool const canWalk = seen.alive && seen.sameMap && !seen.teleporting && !seen.atGoal;
    seen.pathOk = walking || !canWalk || Reachable(bot, goal);

    switch (errand::Advance(trip.state, seen, std::uint64_t(g_maxMinutes.load(std::memory_order_relaxed)) * 60000))
    {
        case Step::Walk:
            if (!walking)
                bot->GetMotionMaster()->MovePoint(0, goal);
            return;
        case Step::Buy:
        {
            StandDown(bot);
            Outcome const outcome = Shop(bot, vendor, trip);
            if (outcome == Outcome::OutOfStock && NextStop(trip, now))
                return;
            errand::Visited(trip.state, outcome, now);
            return;
        }
        case Step::End:
            Close(guid, trip.state.outcome);
            return;
    }
}

bool Start(Request const& r, errand::Order const& order)
{
    if (!g_enabled.load(std::memory_order_relaxed))
        return Fail(r, "off", "Shopping trips are switched off on this server.", "Eink\xC3\xA4ufe sind auf diesem Server ausgeschaltet.");
    if (!RequireActive(r))
        return false;
    ObjectGuid const guid = r.bot->GetGUID();
    BotMgr const& manager = BotMgr::Instance();
    std::uint32_t const bnet = r.caller->GetSession()->GetBattlenetAccountId();
    if (!bnet || !manager.IsOwnedBot(guid) || manager.AddingOwnerBnetOf(guid) != bnet || manager.IsPoolBot(guid) ||
        HireLifecycle::Instance().IsHired(guid))
        return Fail(r, "not-your-alt", "Only your own alts go shopping.", "Nur deine eigenen Charaktere gehen einkaufen.");
    if (tbhost::altbots::IsAutonomous(guid))
        return Fail(r, "autonomous", "That alt lives its own life right now.", "Dieser Charakter ist gerade selbstst\xC3\xA4ndig unterwegs.");
    if (errand::IsOut(guid))
        return Fail(r, "already-out", "The bot is already on a shopping trip.", "Der Bot ist schon beim Einkauf.");
    if (tbhost::downtime::IsActive(guid) || r.bot->GetTrader() ||
        tbhost::guild_orders::OrderLegDrivesBot(std::uint32_t(guid.GetCounter())))
        return Fail(r, "busy", "The bot is busy.", "Der Bot ist besch\xC3\xA4" "ftigt.");
    if (r.bot->IsInCombat())
        return Fail(r, "combat", "The bot is in combat.", "Der Bot ist im Kampf.");
    if (r.bot->FindMap()->Instanceable())
        return Fail(r, "instance", "No shopping trips from inside an instance.", "Aus einer Instanz geht kein Einkauf.");

    ItemTemplate const* proto = sObjectMgr->GetItemTemplate(order.item);
    if (!proto)
        return Fail(r, "unknown-item", "There is no such item.", "Diesen Gegenstand gibt es nicht.");
    std::uint32_t const bundle = proto->GetBuyCount();
    if (order.count < bundle || bundle > kMaxPurchase)
        return Fail(r, "invalid", "The vendor sells that only in larger bundles.", "Beim H\xC3\xA4ndler gibt es das nur in gr\xC3\xB6\xC3\x9F" "eren Mengen.");
    std::uint64_t const price = ListPrice(proto->GetBuyPrice(), bundle, bundle);
    if (price > order.maxCopper)
        return Fail(r, "price-above-cap", "The price is above your limit.", "Der Preis liegt \xC3\xBC" "ber deinem Limit.");
    if (!r.bot->HasEnoughMoney(price))
        return Fail(r, "no-money", "The bot cannot pay for it.", "Der Bot kann das nicht bezahlen.");
    if (!CanCarry(r.bot, order.item, bundle))
        return Fail(r, "bags-full", "The bags have no room for it.", "In den Taschen ist kein Platz.");

    std::vector<Spawn> stops = FindStops(r.bot, order.item);
    if (stops.empty())
        return Fail(r, "no-vendor", "No vendor nearby sells that.", "Kein H\xC3\xA4ndler in der N\xC3\xA4he verkauft das.");
    std::erase_if(stops, [&](Spawn const& stop) { return !Reachable(r.bot, stop.at); });
    if (stops.empty())
        return Fail(r, "unreachable", "There is no way to that vendor.", "Es gibt keinen Weg zu diesem H\xC3\xA4ndler.");

    LiveTrip trip;
    trip.bot = guid;
    trip.owner = r.caller->GetGUID();
    trip.ownerBnet = bnet;
    trip.name = r.name;
    trip.order = order;
    trip.state = errand::Begin(NowMs());
    trip.mapId = r.bot->GetMapId();
    trip.instanceId = r.bot->GetInstanceId();
    trip.home = trip.last = r.bot->GetPosition();
    trip.stops = std::move(stops);
    if (r.bot->IsNonMeleeSpellCast(false))
        r.bot->InterruptNonMeleeSpells(false);
    StandDown(r.bot);
    r.bot->SetStandState(UNIT_STAND_STATE_STAND);
    TC_LOG_INFO("tortoisebots", "[errand] start bot={} owner={} item={} count={} cap={} npc={}", r.bot->GetName(), r.caller->GetName(),
        order.item, order.count, order.maxCopper, trip.stops.front().entry);
    Send(r, StatusRow(trip, "going"));
    Trips()[guid] = std::move(trip);
    g_out.store(std::uint32_t(Trips().size()), std::memory_order_relaxed);
    return true;
}
}

void HandleErrand(Request const& r)
{
    errand::Order const order = errand::Parse(r.words, 1);
    auto const it = Trips().find(r.bot->GetGUID());
    switch (order.op)
    {
        case errand::Order::Op::Start:
        {
            GuardScope guard(r);
            if (!Admitted(r, guard) || !Start(r, order))
                return;
            guard.Keep();
            Done(r, "errand");
            return;
        }
        case errand::Order::Op::Cancel:
            if (it == Trips().end())
            {
                Fail(r, "not-out", "The bot is on no shopping trip.", "Der Bot ist auf keinem Einkauf.");
                return;
            }
            Close(r.bot->GetGUID(), Outcome::Cancelled);
            Done(r, "errand");
            return;
        case errand::Order::Op::Status:
            Send(r, it == Trips().end() ? Join("REMOTE_ERRAND", { r.name, "idle", "0", "0", "0", "0", "0" })
                                        : StatusRow(it->second, StateOf(it->second)));
            Done(r, "errand");
            return;
        case errand::Order::Op::Invalid:
            break;
    }
    Fail(r, "usage", "Usage: remote <bot> errand <item> <count 1-255> <max copper>|cancel|status",
        "Aufruf: remote <Bot> errand <Gegenstand> <Anzahl 1-255> <max. Kupfer>|cancel|status");
}

void LoadErrandConfig()
{
    g_enabled.store(sConfigMgr->GetBoolDefault("TortoiseBots.Remote.Errand", false), std::memory_order_relaxed);
    g_maxDistance.store(std::uint32_t(std::clamp<int32>(sConfigMgr->GetIntDefault("TortoiseBots.Remote.Errand.MaxDistance",
        errand::kDefaultDistanceYd), errand::kMinDistanceYd, errand::kMaxDistanceYd)), std::memory_order_relaxed);
    g_maxMinutes.store(std::uint32_t(std::clamp<int32>(sConfigMgr->GetIntDefault("TortoiseBots.Remote.Errand.MaxMinutes",
        errand::kDefaultMinutes), errand::kMinMinutes, errand::kMaxMinutes)), std::memory_order_relaxed);
}

void PrepareErrands()
{
    if (g_enabled.load(std::memory_order_relaxed))
        (void)Vendors();
}

bool AnyErrand()
{
    return g_out.load(std::memory_order_relaxed) != 0;
}

void NoteChatOrder(ObjectGuid const& speaker, ObjectGuid const& bot)
{
    std::lock_guard<std::mutex> const lock(g_chatLock);
    g_chatOrders.push_back({ speaker, bot });
}

void TickErrands(std::uint32_t diffMs)
{
    static std::uint32_t since = 0;
    std::vector<ChatOrder> orders;
    {
        std::lock_guard<std::mutex> const lock(g_chatLock);
        orders.swap(g_chatOrders);
    }
    for (ChatOrder const& order : orders)
        if (auto const it = Trips().find(order.bot); it != Trips().end() && it->second.owner == order.speaker)
            Close(order.bot, Outcome::PlayerOrder);

    since += diffMs;
    if (since < errand::kTickMs)
        return;
    since = 0;
    if (Trips().empty())
        return;
    std::uint64_t const now = NowMs();
    std::vector<ObjectGuid> guids;
    guids.reserve(Trips().size());
    for (auto const& [guid, trip] : Trips())
        guids.push_back(guid);
    for (ObjectGuid const& guid : guids)
        TickTrip(guid, now);
}
}

namespace TortoiseBots::ext::errand
{
bool IsOut(ObjectGuid const& bot)
{
    return (remote::AnyErrand() && remote::Trips().contains(bot)) || Playerbot::V2::IsHeld(bot);
}

void EndForOrder(Player* bot)
{
    if (bot && IsOut(bot->GetGUID()))
        remote::Close(bot->GetGUID(), Outcome::PlayerOrder);
    if (bot)
        Playerbot::V2::LetGo(bot->GetGUID());      // the errand of a bot window ends at its next tick
}
}

#else

namespace TortoiseBots::ext::errand
{
bool IsOut(ObjectGuid const&) { return false; }
void EndForOrder(Player*) { }
}

#endif
