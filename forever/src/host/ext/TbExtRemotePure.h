// The core-free half of the remote verbs (`prep`, `bag`, `bank`, `remote`): argument parsing, the slot reference an item is
// named by, vendor bundle prices, the judgement of a purchase just before it happens, camp material maths and the exact rows
// TortoiseBotsForeverPanel_Remote.lua matches. Tested standalone by forever/tools/test_ext_remote.cpp.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

namespace TortoiseBots::ext::remote
{
inline std::vector<std::string_view> Words(std::string_view text)
{
    std::vector<std::string_view> out;
    std::size_t i = 0;
    while (i < text.size())
    {
        while (i < text.size() && (text[i] == ' ' || text[i] == '\t'))
            ++i;
        std::size_t const begin = i;
        while (i < text.size() && text[i] != ' ' && text[i] != '\t')
            ++i;
        if (i > begin)
            out.push_back(text.substr(begin, i - begin));
    }
    return out;
}

// Decimal digits only: no sign, no blank, no overflow.
inline bool ParseNumber(std::string_view word, std::uint64_t& out, std::uint64_t max = std::numeric_limits<std::uint64_t>::max())
{
    if (word.empty())
        return false;
    std::uint64_t value = 0;
    for (char c : word)
    {
        if (c < '0' || c > '9')
            return false;
        std::uint64_t const digit = std::uint64_t(c - '0');
        if (value > (max - digit) / 10 || value * 10 + digit > max)
            return false;
        value = value * 10 + digit;
    }
    out = value;
    return true;
}

inline bool ParseNumber32(std::string_view word, std::uint32_t& out)
{
    std::uint64_t value = 0;
    if (!ParseNumber(word, value, std::numeric_limits<std::uint32_t>::max()))
        return false;
    out = std::uint32_t(value);
    return true;
}

// An item is named by its guid and the slot the player saw it in; both must still agree when the request runs.
struct SlotRef
{
    std::uint64_t guid = 0;
    std::uint8_t bag = 0;
    std::uint8_t slot = 0;

    std::uint16_t Pos() const { return std::uint16_t((std::uint16_t(bag) << 8) | slot); }
    bool SameSlot(SlotRef const& other) const { return bag == other.bag && slot == other.slot; }
};

inline bool ParseSlot(std::vector<std::string_view> const& words, std::size_t at, std::uint8_t& bag, std::uint8_t& slot)
{
    std::uint64_t b = 0, s = 0;
    if (words.size() < at + 2 || !ParseNumber(words[at], b, 255) || !ParseNumber(words[at + 1], s, 255))
        return false;
    bag = std::uint8_t(b);
    slot = std::uint8_t(s);
    return true;
}

inline bool ParseSlotRef(std::vector<std::string_view> const& words, std::size_t at, SlotRef& out)
{
    return words.size() >= at + 3 && ParseNumber(words[at], out.guid) && out.guid != 0 && ParseSlot(words, at + 1, out.bag, out.slot);
}

enum class SlotVerdict : std::uint8_t { Ok, Empty, Changed };

// `foundGuid` is the guid of whatever lies in the slot now, 0 when it is empty.
inline SlotVerdict JudgeSlot(SlotRef const& wanted, std::uint64_t foundGuid)
{
    if (!foundGuid)
        return SlotVerdict::Empty;
    return foundGuid == wanted.guid ? SlotVerdict::Ok : SlotVerdict::Changed;
}

struct BagOrder
{
    enum class Op : std::uint8_t { List, Move, Split, Merge, Invalid };
    Op op = Op::Invalid;
    SlotRef from;
    SlotRef to;                 // the guid is set for a merge only
    std::uint32_t count = 0;    // split only
};

// `words` is everything after the bot's name.
inline BagOrder ParseBag(std::vector<std::string_view> const& words)
{
    BagOrder out;
    if (words.empty())
    {
        out.op = BagOrder::Op::List;
        return out;
    }
    if (!ParseSlotRef(words, 1, out.from) || !ParseSlot(words, 4, out.to.bag, out.to.slot) || out.from.SameSlot(out.to))
        return out;
    if (words[0] == "move" && words.size() == 6)
        out.op = BagOrder::Op::Move;
    else if (words[0] == "split" && words.size() == 7 && ParseNumber32(words[6], out.count) && out.count)
        out.op = BagOrder::Op::Split;
    else if (words[0] == "merge" && words.size() == 7 && ParseNumber(words[6], out.to.guid) && out.to.guid && out.to.guid != out.from.guid)
        out.op = BagOrder::Op::Merge;
    return out;
}

// ---- prices ----

// The core takes the bought amount as a uint8 in its last step (Player::_StoreOrEquipNewItem): a larger purchase would be paid
// in full and delivered modulo 256.
inline constexpr std::uint32_t kMaxPurchase = 255;

// The vendor window's price for `count` items, before any discount: the core's own rounding (Player::BuyItemFromVendorSlot).
inline std::uint64_t ListPrice(std::uint64_t basePrice, std::uint32_t bundle, std::uint32_t count)
{
    if (!bundle)
        bundle = 1;
    return (basePrice * count + bundle - 1) / bundle;
}

// How many items to buy in whole bundles to cover `missing`, at most `stock` (ignored when not limited) and kMaxPurchase.
// `roundUp` buys the bundle that covers the rest; without it the result never exceeds `missing`.
inline std::uint32_t BundledCount(std::uint32_t missing, std::uint32_t bundle, bool limited, std::uint32_t stock, bool roundUp)
{
    if (!missing || !bundle || bundle > kMaxPurchase)
        return 0;
    std::uint64_t const wanted = roundUp ? (std::uint64_t(missing) + bundle - 1) / bundle : missing / bundle;
    std::uint32_t const room = (limited ? std::min(stock, kMaxPurchase) : kMaxPurchase) / bundle;
    return std::uint32_t(std::min<std::uint64_t>(wanted, room)) * bundle;
}

enum class BuyVerdict : std::uint8_t { Ok, BadCount, AlreadyBought, PriceChanged, OutOfStock, NoMoney };

struct BuyFacts
{
    std::uint32_t have = 0;       // in the buyer's bags now
    std::uint32_t after = 0;      // what the buyer would own after the purchase the player confirmed
    std::uint32_t count = 0;
    std::uint32_t bundle = 1;
    std::uint64_t quoted = 0;     // the price the player confirmed
    std::uint64_t listed = 0;     // the same price, worked out now
    std::uint64_t charge = 0;     // what the core will really take (discounts applied)
    std::uint64_t money = 0;
    bool limited = false;
    std::uint32_t stock = 0;
};

// Run immediately before the purchase. `after` ties the request to the stock the player saw: the same request sent again after it
// went through names a total the buyer already has, so it buys nothing.
inline BuyVerdict JudgeBuy(BuyFacts const& f)
{
    if (!f.count || !f.bundle || f.count % f.bundle || f.count > kMaxPurchase)
        return BuyVerdict::BadCount;
    if (std::uint64_t(f.have) + f.count != f.after)
        return BuyVerdict::AlreadyBought;
    if (f.listed != f.quoted || f.charge > f.quoted)
        return BuyVerdict::PriceChanged;
    if (f.limited && f.stock < f.count)
        return BuyVerdict::OutOfStock;
    if (f.money < f.charge)
        return BuyVerdict::NoMoney;
    return BuyVerdict::Ok;
}

// ---- camp materials ----

inline constexpr std::uint32_t kMaxSets = 3;

inline bool ParsePlan(std::vector<std::string_view> const& words, std::size_t at, std::uint32_t& spell, std::uint32_t& sets)
{
    return words.size() >= at + 2 && ParseNumber32(words[at], spell) && spell && ParseNumber32(words[at + 1], sets) && sets &&
        sets <= kMaxSets;
}

struct Need
{
    enum class Kind : std::uint8_t { Material, Tool, Category };
    Kind kind = Kind::Material;
    std::uint32_t id = 0;       // the item, or the tool category
    std::uint32_t count = 0;
};

// Materials are used up per placement, a tool is carried once however many sets are placed. One row per item.
inline void AddNeed(std::vector<Need>& needs, Need::Kind kind, std::uint32_t id, std::uint32_t perSet, std::uint32_t sets)
{
    if (!id || !perSet)
        return;
    std::uint32_t const count = kind == Need::Kind::Material ? perSet * sets : 1;
    for (Need& need : needs)
        if (need.kind == kind && need.id == id)
        {
            if (kind == Need::Kind::Material)
                need.count += count;
            return;
        }
    needs.push_back({ kind, id, count });
}

inline std::uint32_t Missing(std::uint32_t need, std::uint32_t total)
{
    return total >= need ? 0 : need - total;
}

// ---- rows ----

inline std::string Join(char const* kind, std::initializer_list<std::string> fields)
{
    std::string out = std::string("TBM:") + kind;
    for (std::string const& field : fields)
    {
        out.push_back('|');
        out.append(field);
    }
    return out;
}

// `lowest` is the worst durability of the worn pieces in percent; the cost is an estimate until a repair ran, then what it cost.
inline std::string PrepRow(std::string const& bot, std::uint32_t lowest, std::uint32_t freeSlots, std::uint64_t cost, bool ready)
{
    return Join("PREP", { bot, std::to_string(lowest), std::to_string(freeSlots), std::to_string(cost), ready ? "ok" : "check" });
}

inline std::string SuppliesRow(std::string const& bot, std::uint32_t food, std::uint32_t drink, std::uint32_t bandages,
    std::uint32_t healing, std::uint32_t mana)
{
    return Join("SUPPLIES", { bot, std::to_string(food), std::to_string(drink), std::to_string(bandages), std::to_string(healing),
        std::to_string(mana) });
}

inline constexpr std::uint32_t kReadyDurability = 50;
inline constexpr std::uint32_t kReadyFreeSlots = 3;

inline bool PrepReady(bool alive, std::uint32_t lowest, std::uint32_t freeSlots)
{
    return alive && lowest >= kReadyDurability && freeSlots >= kReadyFreeSlots;
}

// INV_ITEM with the item's guid as the sixth field; the rest of the row is the `inv` verb's.
inline std::string BagRow(SlotRef const& at, std::uint32_t item, std::uint32_t count, std::string const& flags)
{
    return Join("INV_ITEM", { std::to_string(at.bag), std::to_string(at.slot), std::to_string(item), std::to_string(count), flags,
        std::to_string(at.guid) });
}

inline std::string BankRow(SlotRef const& at, std::uint32_t item, std::uint32_t count)
{
    return Join("BANK_ITEM", { std::to_string(at.bag), std::to_string(at.slot), std::to_string(item), std::to_string(count),
        std::to_string(at.guid) });
}

inline std::string BankEnd(std::string const& bot, std::uint32_t freeSlots, std::uint32_t total)
{
    return Join("BANK_END", { bot, std::to_string(freeSlots), std::to_string(total) });
}

inline std::string Row(std::string const& bot, char const* mode, std::uint64_t id, std::uint64_t count, std::string const& command)
{
    return Join("REMOTE_ROW", { bot, mode, std::to_string(id), std::to_string(count), command });
}

inline std::string End(std::string const& bot, char const* mode, std::size_t rows)
{
    return Join("REMOTE_END", { bot, mode, std::to_string(rows) });
}

inline std::string SourceRow(std::string const& bot, std::uint32_t item, std::string const& holder, std::uint32_t count)
{
    return Join("REMOTE_SOURCE", { bot, "plan", std::to_string(item), holder, std::to_string(count) });
}

struct TeamOrder
{
    std::uint32_t spell = 0;
    std::uint32_t sets = 0;
    std::uint32_t item = 0;
    std::uint64_t buyer = 0;
    std::uint32_t after = 0;
    std::uint32_t count = 0;
    std::uint64_t price = 0;
};

inline std::string TeamCommand(TeamOrder const& t)
{
    return "team " + std::to_string(t.spell) + " " + std::to_string(t.sets) + " " + std::to_string(t.item) + " " +
        std::to_string(t.buyer) + " " + std::to_string(t.after) + " " + std::to_string(t.count) + " " + std::to_string(t.price);
}

// `words[at]` is the first word after `team`.
inline bool ParseTeam(std::vector<std::string_view> const& words, std::size_t at, TeamOrder& out)
{
    return words.size() == at + 7 && ParsePlan(words, at, out.spell, out.sets) && ParseNumber32(words[at + 2], out.item) && out.item &&
        ParseNumber(words[at + 3], out.buyer) && out.buyer && ParseNumber32(words[at + 4], out.after) &&
        ParseNumber32(words[at + 5], out.count) && ParseNumber(words[at + 6], out.price);
}

inline std::string QuoteRow(std::string const& bot, std::string const& buyer, TeamOrder const& t)
{
    return Join("REMOTE_QUOTE", { bot, "plan", std::to_string(t.item), buyer, TeamCommand(t) });
}

inline std::string NeedCommand(Need::Kind kind, std::uint32_t have, std::uint32_t total)
{
    char const* word = kind == Need::Kind::Material ? "material " : kind == Need::Kind::Tool ? "tool " : "category ";
    return word + std::to_string(have) + " " + std::to_string(std::max(have, total));
}

// Cuts at a character boundary: a name in UTF-8 must not end in half a letter.
inline std::string Clip(std::string text, std::size_t max)
{
    if (text.size() <= max)
        return text;
    while (max && (static_cast<unsigned char>(text[max]) & 0xC0) == 0x80)
        --max;
    text.resize(max);
    return text;
}

// The way to a vendor: `dx`/`dy` is the vendor minus the bot in world yards (x grows to the north, y to the west), the map point
// is in 0..1 of the zone map; uiMap 0 when the client has no map for the place.
inline std::string GuideCommand(float dx, float dy, std::uint32_t uiMap, float mapX, float mapY, std::string const& vendor)
{
    auto const permille = [](float part) { return std::to_string(std::lround(std::clamp(part, 0.0f, 1.0f) * 1000.0f)); };
    return "guide " + std::to_string(std::lround(std::sqrt(dx * dx + dy * dy))) + " " + std::to_string(std::lround(dx)) + " " +
        std::to_string(std::lround(-dy)) + " " + std::to_string(uiMap) + " " + (uiMap ? permille(mapX) : "0") + " " +
        (uiMap ? permille(mapY) : "0") + " " + (vendor.empty() ? std::string("-") : Clip(vendor, 80));
}

// ---- camp spells ----

// The campfires and what is placed round them: the spells classic_spell_camp_feature_placement is bound to
// (src/server/scripts/Custom/Classic/world/classic_go_scripts.cpp), plus the fires it names.
inline constexpr std::uint32_t kCampSpells[] =
{
    1307227, 1307252, 1307237,
    1307229, 1307230, 1307234, 1307239, 1307240, 1307244, 1307245, 1307251, 1307254, 1307259, 1307266, 1307223, 1307242, 1307243,
    1307246, 1307247, 1307248, 1307255, 1307261, 1307264, 1307265, 1307392, 1307174, 1307175, 1307172, 1307176, 1307386, 1307395,
    1307391, 1307393, 1307397, 1307396,
};

inline bool IsCampSpell(std::uint32_t spell)
{
    return std::find(std::begin(kCampSpells), std::end(kCampSpells), spell) != std::end(kCampSpells);
}
}
