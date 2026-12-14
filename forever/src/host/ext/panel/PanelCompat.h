// What the bot windows' files (ForeverBots Remote: AddonRemote, RemoteCamp, RemoteSupply, RemotePrep) ask of the module they run in.
// They came with their own message format and rules; this header answers them with this module's bots, orders and errands.
// World thread only.
#pragma once

#include "Define.h"
#include "ObjectGuid.h"

#include <array>
#include <span>
#include <string>
#include <string_view>
#include <vector>

class Item;
class Player;
struct ItemTemplate;

namespace Playerbot::V2
{
using BotId = uint64;

// ---- holding a bot for an errand: its engine pauses (host/TbHostDowntime.cpp IsActive) ----
bool IsHeld(ObjectGuid const& bot);
void Hold(ObjectGuid const& bot, uint32 untilMs);
void LetGo(ObjectGuid const& bot);

struct BotAI
{
    enum class OwnerCommand { Stay };
    BotId id = 0;
    void enter_manual(OwnerCommand, ObjectGuid const&, uint32 nowMs, uint32 forMs);
    void exit_manual();
    void set_gather_ordered(bool on);
};

namespace Services
{
struct Options
{
    bool remote_enable() const { return true; }
    uint8 remote_scope() const { return 3; }
    uint8 remote_supply_reserve() const { return 3; }
    uint64 remote_supply_max_copper() const { return 0; }
    uint32 remote_supply_max_stacks() const { return 0; }
    float remote_supply_vendor_yards() const { return 1000.0f; }
    uint8 remote_prep_min_durability() const { return 50; }
    uint32 remote_prep_min_free_slots() const { return 4; }
};
struct Sessions
{
    bool IsHeadless(ObjectGuid const& guid) const;
};
struct Bots
{
    BotAI* ai(BotId id) const;
};

inline bool Initialized() { return true; }
inline Options const& Config() { static Options const options; return options; }
inline Sessions const& SessionMgr() { static Sessions const sessions; return sessions; }
inline Bots const& Registry() { static Bots const bots; return bots; }
// The errand still holds the bot; an order of the player's took it otherwise.
bool HasIntents(BotId id);
// May this player order that bot about: a companion, a claimed or hired bot, one of the group.
bool Commands(Player* player, ObjectGuid const& bot);
}

// ---- what an errand lets the bot do ----
struct MoveToIntent { float x, y, z; bool run; };
struct DismountIntent { };
struct UseItemByEntryIntent { uint32 entry; ObjectGuid target; };
struct CastSpellIntent { uint32 spell; ObjectGuid target; };
struct RepairAllIntent { ObjectGuid vendor; bool guild; };
struct VendorBuyByEntryIntent { ObjectGuid vendor; uint32 item; uint32 count; };
bool Push(Player* bot, MoveToIntent const& what);
bool Push(Player* bot, DismountIntent const& what);
bool Push(Player* bot, UseItemByEntryIntent const& what);
bool Push(Player* bot, CastSpellIntent const& what);
bool Push(Player* bot, RepairAllIntent const& what);
bool Push(Player* bot, VendorBuyByEntryIntent const& what);

// ---- crafting ----
namespace PlayerCraft
{
struct Option
{
    uint32 spell = 0;
    uint32 item = 0;
    uint32 yield = 1;
};
enum class Kind { Craft };
struct Request
{
    Kind type = Kind::Craft;
    uint32 item_entry = 0;
    uint32 count = 1;
};
// The option that makes the item, -1 when none does.
int Match(Request const& request, std::vector<Option> const& options, uint32 level);
}

namespace PlayerCraftOrders
{
// Every item the bot can make with a recipe it knows.
std::vector<PlayerCraft::Option> KnownOptions(Player const* bot);
// Casts its bags allow now; 1000 for a recipe without reagents.
uint32 CastsNow(Player const* bot, uint32 spell);
constexpr uint32 MaxItems() { return 200; }
// Makes the item and mails it to the player. Whispers the answer.
void Order(Player* requester, Player* bot, std::string const& text);
uint32 Pending();
uint32 PendingFor(uint64 bot);
}

enum class RecipeColor : uint8 { Unknown, Orange, Yellow, Green, Gray };
struct RecipeMeta
{
    uint32 skill_line_id = 0;
    int32 min_rank = 0, trivial_low = 0, trivial_high = 0;
};
RecipeMeta const* FindRecipeMeta(uint32 spell);
RecipeColor ResolveRecipeColor(uint32 spell, uint32 skill);

// ---- gear and trades ----
namespace Gear
{
int32 ScoreItemForBot(ItemTemplate const* proto, Player* bot);
}

// What a hired or a pool bot carries is not the player's to take (host/ext/TbExtRemote.h PurseRestricted).
bool KeepsItsThings(Player* player, Player* bot);

// Between two of the player's bots: what a finished trade does with one item.
bool HandOver(Player* from, Player* to, Item* item);

namespace TradeShop
{
enum class EnchantStart { Ok, BotTrading, OwnerTrading, TooFar, BadPiece, Failed };
EnchantStart BeginEnchant(Player* bot, Player* owner, Item* item);
// Opens the trade window and puts the item in once the player's client has taken it; `show`: in the slot that is not traded.
bool OfferItem(Player* bot, Player* owner, Item* item, bool show);
// The class can use it, the level cannot yet.
bool IsForLater(Player* bot, ItemTemplate const* proto);
}

// The errands', the trades' and the craft orders' tick, about once a second.
void TickPanel(uint32 nowMs);
}

// ---- food, drink, potions and bandages by level ----
namespace Playerbot::Classic
{
struct SupplyRank
{
    uint32 item;
    uint8 min_level;
};
struct SupplyFamily
{
    std::string_view name;
    std::span<SupplyRank const> ranks;   // ascending
    bool mana = false;
};
SupplyFamily const* FindSupplyFamily(std::string_view name);
bool SupplyFamilyForClass(SupplyFamily const& family, uint8 cls);
constexpr uint32 SUPPLY_SKILL_FIRST_AID = 129;
}
