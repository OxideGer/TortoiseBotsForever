// Shared by the remote verbs' files (host/ext/TbExtRemote*.cpp): the request a handler answers, the live lookups of bags, NPCs and
// vendor offers, and the one purchase path. The rules without the core are TbExtRemotePure.h and TbExtRemoteErrandPure.h.
//
// Threading: world thread only (the addon drain and the world tick). A Player*, Creature* or Item* never outlives the call.
#pragma once

#include "host/TbCoreGlue.h"
#include "host/ext/TbExt.h"
#include "host/ext/TbExtRemotePure.h"

#include "host/TbBackpackSlots.h"

#include "Bag.h"
#include "Creature.h"
#include "CreatureData.h"
#include "Item.h"
#include "ItemTemplate.h"
#include "ObjectGuid.h"
#include "Player.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace TortoiseBots::ext::remote
{
using WordList = std::vector<std::string_view>;

struct Request
{
    Player* caller = nullptr;
    Player* bot = nullptr;
    std::string verb;
    std::string name;      // the bot's name as the wire carries it
    WordList words;        // everything after the bot's name
};

// ---- answers (TbExtRemote.cpp) ----
std::uint64_t NowMs();
bool German(Player const* player);
std::string Pick(Player const* player, std::string_view english, std::string_view german);
// Answers TBM:ACTION_ERR in the player's language and returns false, so a check reads `return Fail(...)`.
bool Fail(Request const& r, std::string_view code, std::string_view english, std::string_view german);
void Done(Request const& r, std::string_view detail = "-");
void Send(Request const& r, std::string const& line);

// Admits one mutation per caller and request; a request that changed nothing is released when the scope ends without Keep().
class GuardScope
{
public:
    explicit GuardScope(Request const& r);
    ~GuardScope();
    GuardScope(GuardScope const&) = delete;
    GuardScope& operator=(GuardScope const&) = delete;
    bool Ok() const { return m_admitted; }
    void Keep() { m_keep = true; }
private:
    std::uint64_t m_caller = 0;
    std::string m_key;
    bool m_admitted = false;
    bool m_keep = false;
};
// The same as an answered check.
bool Admitted(Request const& r, GuardScope const& guard);

// ---- live lookups (TbExtRemote.cpp) ----
bool InBags(Player const* bot, std::uint8_t bag, std::uint8_t slot);
SlotRef RefOf(Item const* item);
// The item the reference names, or null after answering why (gone, replaced, held by a trade window).
Item* RequireItem(Request const& r, SlotRef const& at);
bool RequireActive(Request const& r);      // alive and not travelling
std::vector<Creature*> NpcsWithin(Player* bot, std::uint32_t npcFlag, float yards);
// Every NPC with the flag the bot may deal with from where it stands, nearest first.
std::vector<Creature*> NpcsInReach(Player* bot, std::uint32_t npcFlag);
// The caller's other live companions: own alts, own hires and the bots of the caller's group the caller may order.
std::vector<Player*> Companions(Player* caller, Player* bot);
// The line `sendmail` draws as well: what an unowned pool bot or a hire carries is not the player's to take or to spend on others.
bool PurseRestricted(Player const* caller, Player const* bot);

template <class Fn>
void ForEachBagSlot(Player* bot, Fn&& fn)
{
    for (std::uint8_t slot = INVENTORY_SLOT_ITEM_START; slot < BackpackSlotEnd(bot); ++slot)
        fn(bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot));
    for (std::uint8_t bagSlot = INVENTORY_SLOT_BAG_START; bagSlot < INVENTORY_SLOT_BAG_END; ++bagSlot)
        if (Bag* bag = bot->GetBagByPos(bagSlot))
            for (std::uint32_t slot = 0; slot < bag->GetBagSize(); ++slot)
                fn(bag->GetItemByPos(std::uint8_t(slot)));
}

// ---- vendors (TbExtRemoteSupply.cpp) ----
struct VendorOffer
{
    Creature* vendor = nullptr;
    std::uint32_t slot = 0;
    std::uint32_t item = 0;
    std::uint64_t basePrice = 0;
    std::uint32_t bundle = 1;
    bool limited = false;
    std::uint32_t stock = 0;
};

// Everything `vendor` sells to this bot for plain coin.
std::vector<VendorOffer> OffersOf(Player* bot, Creature* vendor);
// The first of `vendors` that sells `count` of the item (one bundle when 0).
bool FindOffer(Player* bot, std::vector<Creature*> const& vendors, std::uint32_t item, std::uint32_t count, VendorOffer& out);
// What the core will take for a purchase of that list price: the bot's discounts applied.
std::uint64_t Charge(Player* bot, Creature const* vendor, std::uint64_t listed);
bool CanCarry(Player* bot, std::uint32_t item, std::uint32_t count);

struct BuyResult
{
    bool ok = false;
    std::string code;
    std::string english;
    std::string german;
    std::uint32_t got = 0;
    std::uint64_t spent = 0;
};
// The one purchase path: price, stock, money, room and what the bot already carries are judged again here, then the core buys.
BuyResult Buy(Player* bot, VendorOffer const& offer, std::uint32_t count, std::uint32_t after, std::uint64_t quoted);

// What `sets` placements of a camp spell take.
std::vector<Need> NeedsOf(std::uint32_t spell, std::uint32_t sets);

// ---- handlers ----
void HandlePrep(Request const& r);       // TbExtRemoteItems.cpp
void HandleBag(Request const& r);
void HandleBank(Request const& r);
void HandleMail(Request const& r);       // TbExtRemoteMail.cpp
void HandleTakeItem(Request const& r);
void HandleTakeMoney(Request const& r);
void HandleSendStack(Request const& r);
void HandleSupply(Request const& r);     // TbExtRemoteSupply.cpp
void HandleBuy(Request const& r);
void HandleRoute(Request const& r);
void HandlePlan(Request const& r);       // TbExtRemotePlan.cpp
void HandleTeam(Request const& r);
void HandleCamp(Request const& r);       // TbExtRemoteCamp.cpp
void HandleCast(Request const& r);
void HandleKit(Request const& r);
void HandleEquip(Request const& r);
void HandleEnchant(Request const& r);
void TickEnchants();
void HandleErrand(Request const& r);     // TbExtRemoteErrand.cpp
void LoadErrandConfig();
void TickErrands(std::uint32_t diffMs);
void PrepareErrands();                   // once, with the core's stores loaded
bool AnyErrand();
// A chat line of the trip's owner that orders the bot about ends the trip. Any thread; taken up on the next world tick.
void NoteChatOrder(ObjectGuid const& speaker, ObjectGuid const& bot);
}
