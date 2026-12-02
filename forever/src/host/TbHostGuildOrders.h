#pragma once

#include "runtime/GuildOrderContract.h"
#include "ObjectGuid.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

class Player;

namespace tbhost
{
namespace guild_orders
{

// Guarded characters-DB store for tortoise_bots_guild_order.
void LoadOrders();
// The order's own bag count: backpack and carried bags, never worn bags.
uint32_t BotBagItemCount(Player* bot, uint32_t itemId);
bool IsOrderStoreAvailable();
std::optional<TortoiseBots::GuildOrders::OrderRecord> FindOrder(uint32_t botGuidLow);
// A finished or cancelled order stays in the store until the giver collects it; only an open one keeps the bot busy.
bool HasOpenOrder(uint32_t botGuidLow);
// The bags filled up before the amount was reached: the next tick hands in
// what the bot carries instead of waiting for the order to reach its amount.
void NoteBagsFull(uint32_t botGuidLow);
std::vector<TortoiseBots::GuildOrders::OrderRecord> ListOrdersForGuild(uint32_t guildId);
bool GiveOrder(TortoiseBots::GuildOrders::OrderRecord record);
// A reassignment as one write: the destination row (and the refund carry a
// replaced target row needs), the children that follow it and the source's
// refund stub (or its removal) land in one transaction, and memory follows the
// rows only after they are read back as sent. A row the database cannot answer
// for is indeterminate, not "gone": the store reconciles the rows the move
// touched and answers from that second read.
enum class MoveRowResult : uint8_t
{
    Moved,      // the rows landed and read back as sent
    Refused,    // nothing was written (schema, input, refund ledger missing)
    Unresolved, // the write may have landed but the rows cannot be confirmed
};
MoveRowResult MoveOrderRow(TortoiseBots::GuildOrders::OrderRecord destination,
    std::optional<TortoiseBots::GuildOrders::OrderRecord> const& sourceStub,
    uint32_t sourceBotGuidLow, std::vector<TortoiseBots::GuildOrders::OrderRecord> const& children);
// An unresolved move may have left the source stub and the destination row in
// the table while memory still holds either bot's older row; a stale row pays
// its held guild gold again after a restart pays the stub. Drop every row the
// move touched and re-read the refund ledger, so nothing unconfirmed stays
// payable.
void ForgetUnconfirmedMove(uint32_t destinationBotGuidLow, uint32_t sourceBotGuidLow,
    std::vector<TortoiseBots::GuildOrders::OrderRecord> const& children);
bool CancelOrder(uint32_t botGuidLow);
// True when the guild withdraw-gold right marks a giver: the right is read
// when an order is created and stored on the row.
bool GiverMayDrawGuildGold(uint32_t guildId, uint32_t giverGuidLow);
// True when the characters database carries the refund ledger: a move that
// may need it asks before writing its first row.
bool OrderRefundStoreAvailable();
// Guild gold the order drew from the bank for an auction visit, still in the
// bot's purse: the refund pass returns whatever a purchase did not consume.
// Returns false when the row could not record the debt: the copper is then put
// back at `bankerGuid`, or parked in the refund ledger when that deposit fails,
// so the guild never loses a withdrawal that no row accounts for.
bool NoteGuildGoldWithdrawn(uint32_t botGuidLow, Player* bot, ObjectGuid const& bankerGuid, uint32_t copper);
// Park `copper` of guild gold the bot holds but no order row can carry: the
// refund pass repays it at the next banker visit. False when the ledger itself
// cannot be written.
bool ParkGuildGoldRefund(uint32_t botGuidLow, uint32_t guildId, uint32_t copper);
// Keep a freshly withdrawn guild-gold purse out of the refund pass until the
// auction purchase it funds runs or is released.
void ReserveGuildGoldForPurchase(uint32_t botGuidLow);
// One purchase the order paid for, read from the bot's purse: guild gold in
// hand pays first, the rest is the bot's own gold, and the whole price counts
// against the order's cap.
void RecordOrderPurchase(uint32_t botGuidLow, uint32_t copper);
// True when the bot's current order row may refund its held guild gold now
// (cancelled stubs, finished orders, or active orders without a pending auction
// purchase reservation).
bool CanRefundOrderHeldGold(uint32_t botGuidLow);
// Unspent guild gold owed by `botGuidLow` to `guildId` in the durable refund
// ledger (preserved when an earlier order or stub was replaced).
uint32_t PendingGuildGoldRefund(uint32_t botGuidLow, uint32_t guildId);
// Record `moved` copper repaid against the bot's durable refund ledger debt
// for `guildId`. Returns false if the store update could not be persisted.
bool RecordGuildGoldRefunded(uint32_t botGuidLow, uint32_t guildId, uint32_t moved);
// A spawned shop sells the item for gold without a stock limit and no spawn
// sells it in limited stock: a farm order has nothing to farm and is refused
// up front.
bool IsUnlimitedShopItem(uint32_t itemId);

// Fulfilment seams (Step 5): default implementations answer "cannot" (false)
// until W7 (gather/craft), W8 (auction buy), and W4 (travel/delivery) are wired.
class IGatherCraftProvider
{
public:
    virtual ~IGatherCraftProvider() = default;
    virtual bool CanGather(uint32_t botGuidLow, uint32_t itemId) const = 0;
    virtual bool CanCraft(uint32_t botGuidLow, uint32_t itemId) const = 0;
    virtual bool StepGatherOrCraft(uint32_t botGuidLow, uint32_t itemId, uint32_t wantCount, std::string& outReason,
        bool hasGoldCap = false, uint32_t remainingCopper = 0) = 0;
    // A farm order's own supply leg: bags, mailbox, fishing spot or a node in
    // sight. Never a craft, a vendor, the auction house or another bot.
    virtual bool CanFarm(uint32_t botGuidLow, uint32_t itemId) const = 0;
    virtual bool StepFarm(uint32_t botGuidLow, uint32_t itemId, std::string& outReason) = 0;
};

class IAuctionBuyProvider
{
public:
    virtual ~IAuctionBuyProvider() = default;
    virtual bool CanBuyOnAuction(uint32_t botGuidLow, uint32_t itemId, uint32_t maxCopper) const = 0;
    virtual bool StepBuyOnAuction(uint32_t botGuidLow, uint32_t itemId, uint32_t wantCount, uint32_t maxCopper, std::string& outReason) = 0;
};

class IDeliveryProvider
{
public:
    virtual ~IDeliveryProvider() = default;
    virtual bool CanDeliverToBank(uint32_t botGuidLow, uint64_t guildId) const = 0;
    virtual bool CanDeliverByMail(uint32_t botGuidLow, uint32_t recipientGuidLow) const = 0;
    virtual bool Deliver(uint32_t botGuidLow, uint64_t guildId, uint32_t recipientGuidLow, uint32_t itemId, uint32_t count, std::string& outReason) = 0;
};

IGatherCraftProvider& GatherCraft();
IAuctionBuyProvider& AuctionBuy();
IDeliveryProvider& Delivery();

void SetGatherCraftProvider(IGatherCraftProvider* provider);
void SetAuctionBuyProvider(IAuctionBuyProvider* provider);
void SetDeliveryProvider(IDeliveryProvider* provider);

// Per-tick order loop for `.tb guildorder work <bot> [id]`.
void SetOrderWorking(uint32_t botGuidLow, bool working);
bool IsOrderWorking(uint32_t botGuidLow);
void TickBotOrder(Player* bot);
void OnBotLogout(uint32_t botGuidLow);

// Sub-orders between guild bots: a craft order that cannot source a reagent
// asks another guild bot to make or farm it. Requests queue under the store
// lock and place on the world thread (TickSubOrderPlacement), which enforces
// the configured depth and the branch loop guard; a rejected request lands on
// the parent's need list through NoteSubOrderFailed.
// World thread only. Returns false when sub-orders are off, the parent is
// finished or guildless; true when a request is queued or a direct child for
// the item already runs.
bool RequestSupply(uint32_t parentBotGuidLow, uint32_t itemId, uint32_t count);
// The parent took a direct sub-order's delivered stock (a guild-bank
// withdrawal): its finished rows stop covering the item, so a later shortage
// may delegate it again. True once per delivered row.
bool SubOrderDelivered(uint32_t parentBotGuidLow, uint32_t itemId);
// A queued request could not be placed, a child ended without delivering, or
// a child was cancelled: the item joins the parent's need list, and a craft
// parent keeps working (its supplier is re-planned) while a farm or buy
// parent parks. World thread only.
void NoteSubOrderFailed(uint32_t parentBotGuidLow, uint32_t itemId, uint32_t count);
// The bot itself and every sub-order below it (depth first, cancelled refund
// stubs included so a live grandchild is never orphaned).
std::vector<uint32_t> BranchBots(uint32_t botGuidLow);
// The bot's depth in its branch, counting the top-level order as 1.
uint32_t OrderDepth(uint32_t botGuidLow);
// Items already delegated to direct sub-orders: running rows plus delivered
// rows not yet taken, and queued requests still inside their staleness window.
std::vector<uint32_t> CoveredSubOrderItems(uint32_t botGuidLow);
// Delivered direct sub-orders waiting for the parent's bank withdrawal.
std::vector<uint32_t> CollectableSubOrderItems(uint32_t botGuidLow);
// Items whose direct child is still working, or whose request still sits in
// the queue inside its staleness window: the craft ladder skips these while it
// sources the other components.
std::vector<uint32_t> UnfinishedSubOrderItems(uint32_t botGuidLow);
// Whether a live bot can take a sub-order for the item now: it knows the
// recipe, or can reach the item (farm it in sight, fish it, or take a delivery
// already waiting in its mailbox). `gathers` says the bot would farm it with
// its own gathering skill rather than craft it.
bool SubOrderCandidateUsable(Player* bot, uint32_t itemId, bool& canMake, bool& canFarm, bool& gathers);
// Wear off the reagent the craft leg just failed to source (set by the host
// provider); consumed once. World thread only.
bool TakeMissingReagentRequest(uint32_t botGuidLow, uint32_t& itemId, uint32_t& count);
// World thread, from the per-bot queue pass: place due sub-order requests on
// free guild bots, one roster scan slice and a bounded number of candidate
// evaluations per pass.
void TickSubOrderPlacement(uint32_t nowMs);

// W8 trade-good reserve helper: true if any open order in `guildId` needs `itemId` (directly or as a craft reagent).
bool IsItemNeededByGuildOrder(uint64_t guildId, uint32_t itemId);

} // namespace guild_orders
} // namespace tbhost
