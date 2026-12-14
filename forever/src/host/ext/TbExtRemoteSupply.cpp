// `remote <bot> supply|buy|route`: what the vendors next to the bot sell for coin, the one purchase path every buyer uses, and the
// way to vendors nearby. A purchase is the core's own (Player::BuyItemFromVendorSlot through host/TbHostTown.h).
#include "host/ext/TbExtRemote.h"

#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1

#include "host/TbAddonChannel.h"
#include "host/TbHostTown.h"
#include "host/TbText.h"
#include "playerbot/policy/town/TownErrandPolicy.h"

#include "ConditionMgr.h"
#include "DB2Stores.h"
#include "ObjectMgr.h"
#include "SpellAuraDefines.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "Util.h"

#include <algorithm>
#include <cmath>
#include <unordered_set>

namespace TortoiseBots::ext::remote
{
namespace
{
constexpr std::size_t kMaxSupplyRows = 120;
constexpr std::size_t kMaxRouteRows = 40;
constexpr float kRouteYd = 150.0f;

struct CampStock
{
    std::unordered_set<std::uint32_t> items;
    std::vector<std::uint32_t> categories;
};

CampStock const& Camp()
{
    static CampStock const stock = []
    {
        CampStock out;
        for (std::uint32_t spell : kCampSpells)
            for (Need const& need : NeedsOf(spell, 1))
                if (need.kind == Need::Kind::Category)
                    out.categories.push_back(need.id);
                else
                    out.items.insert(need.id);
        return out;
    }();
    return stock;
}

bool IsSupply(std::uint32_t itemId)
{
    ItemTemplate const* proto = sObjectMgr->GetItemTemplate(itemId);
    if (!proto)
        return false;
    switch (proto->GetClass())
    {
        case ITEM_CLASS_CONSUMABLE:
        case ITEM_CLASS_REAGENT:
        case ITEM_CLASS_PROJECTILE:
        case ITEM_CLASS_TRADE_GOODS:
            return true;
        default:
            break;
    }
    if (Camp().items.contains(itemId))
        return true;
    std::uint32_t const category = proto->GetTotemCategory();
    return category && std::any_of(Camp().categories.begin(), Camp().categories.end(),
        [category](std::uint32_t wanted) { return DB2Manager::IsTotemCategoryCompatibleWith(category, wanted); });
}

// The same gate as town::CheckVendorItemAllowed, which logs every refusal: a vendor's whole list is judged here.
bool Sells(Player* bot, Creature* vendor, VendorItem const& row, ItemTemplate const& proto)
{
    bool const playerOk = !row.PlayerConditionId || bot->MeetPlayerCondition(row.PlayerConditionId);
    bool const vendorOk = sConditionMgr->IsObjectMeetingVendorItemConditions(vendor->GetEntry(), row.item, bot, vendor);
    std::uint32_t const faction = proto.GetRequiredReputationFaction();
    bool const repOk = !faction || std::uint32_t(bot->GetReputationRank(faction)) >= proto.GetRequiredReputationRank();
    std::uint32_t const stock = row.maxcount ? vendor->GetVendorItemCurrentCount(&row) : 1;
    if (!ai::VendorItemPickAllowed(row.PlayerConditionId, playerOk, row.ExtendedCost, vendorOk, repOk, row.maxcount, stock))
        return false;
    if (!(proto.GetAllowableClass() & bot->GetClassMask()) && proto.GetBonding() == BIND_ON_ACQUIRE)
        return false;
    return !(proto.HasFlag(ITEM_FLAG2_FACTION_HORDE) && bot->GetTeam() == ALLIANCE) &&
        !(proto.HasFlag(ITEM_FLAG2_FACTION_ALLIANCE) && bot->GetTeam() == HORDE);
}
}

std::vector<Need> NeedsOf(std::uint32_t spell, std::uint32_t sets)
{
    std::vector<Need> out;
    SpellInfo const* info = sSpellMgr->GetSpellInfo(spell, DIFFICULTY_NONE);
    if (!info)
        return out;
    for (std::size_t i = 0; i < info->Reagent.size(); ++i)
        if (info->Reagent[i] > 0 && info->ReagentCount[i] > 0)
            AddNeed(out, Need::Kind::Material, std::uint32_t(info->Reagent[i]), std::uint32_t(info->ReagentCount[i]), sets);
    for (int32 totem : info->Totem)
        if (totem > 0)
            AddNeed(out, Need::Kind::Tool, std::uint32_t(totem), 1, sets);
    for (uint16 category : info->TotemCategory)
        if (category)
            AddNeed(out, Need::Kind::Category, category, 1, sets);
    return out;
}

std::vector<VendorOffer> OffersOf(Player* bot, Creature* vendor)
{
    std::vector<VendorOffer> out;
    VendorItemData const* list = vendor->GetVendorItems();
    if (!list)
        return out;
    for (std::uint32_t slot = 0; slot < list->GetItemCount(); ++slot)
    {
        VendorItem const* row = list->GetItem(slot);
        ItemTemplate const* proto = row && row->Type == ITEM_VENDOR_TYPE_ITEM ? sObjectMgr->GetItemTemplate(row->item) : nullptr;
        if (!proto || proto->GetBuyCount() > kMaxPurchase || !Sells(bot, vendor, *row, *proto))
            continue;
        VendorOffer offer;
        offer.vendor = vendor;
        offer.slot = slot;
        offer.item = row->item;
        offer.basePrice = proto->GetBuyPrice();
        offer.bundle = proto->GetBuyCount();
        offer.limited = row->maxcount != 0;
        offer.stock = offer.limited ? vendor->GetVendorItemCurrentCount(row) : 0;
        out.push_back(offer);
    }
    return out;
}

bool FindOffer(Player* bot, std::vector<Creature*> const& vendors, std::uint32_t item, std::uint32_t count, VendorOffer& out)
{
    for (Creature* vendor : vendors)
        for (VendorOffer const& offer : OffersOf(bot, vendor))
            if (offer.item == item && (!offer.limited || offer.stock >= std::max(count, offer.bundle)))
            {
                out = offer;
                return true;
            }
    return false;
}

std::uint64_t Charge(Player* bot, Creature const* vendor, std::uint64_t listed)
{
    if (!listed)
        return 0;
    std::uint64_t price = std::uint64_t(std::floor(listed * bot->GetReputationPriceDiscount(vendor)));
    price = std::max<std::uint64_t>(1, price);
    if (float const mod = bot->GetTotalAuraModifier(SPELL_AURA_MOD_VENDOR_ITEMS_PRICES))
        price -= CalculatePct(price, mod);
    price = bot->ApplyClassicLegacyPriceMod(price, 0);
    return std::max<std::uint64_t>(1, price);
}

bool CanCarry(Player* bot, std::uint32_t item, std::uint32_t count)
{
    ItemPosCountVec dest;
    return bot->CanStoreNewItem(NULL_BAG, NULL_SLOT, dest, item, count) == EQUIP_ERR_OK;
}

BuyResult Buy(Player* bot, VendorOffer const& offer, std::uint32_t count, std::uint32_t after, std::uint64_t quoted)
{
    auto const refuse = [](char const* code, char const* english, char const* german)
    {
        BuyResult out;
        out.code = code;
        out.english = english;
        out.german = german;
        return out;
    };

    if (bot->IsInCombat())
        return refuse("combat", "The bot is in combat.", "Der Bot ist im Kampf.");
    BuyFacts facts;
    facts.have = bot->GetItemCount(offer.item, false);
    facts.after = after;
    facts.count = count;
    facts.bundle = offer.bundle;
    facts.quoted = quoted;
    facts.listed = ListPrice(offer.basePrice, offer.bundle, count);
    facts.charge = Charge(bot, offer.vendor, facts.listed);
    facts.money = bot->GetMoney();
    facts.limited = offer.limited;
    facts.stock = offer.stock;
    switch (JudgeBuy(facts))
    {
        case BuyVerdict::Ok:
            break;
        case BuyVerdict::BadCount:
            return refuse("invalid", "The vendor does not sell that quantity.", "Diese Menge gibt es beim H\xC3\xA4ndler nicht.");
        case BuyVerdict::AlreadyBought:
            return refuse("changed", "The stock in the bags has changed. Refresh the view.",
                "Der Bestand in den Taschen ist nicht mehr derselbe. Aktualisiere die Ansicht.");
        case BuyVerdict::PriceChanged:
            return refuse("price-changed", "The price has changed. Refresh the view.",
                "Der Preis ist nicht mehr derselbe. Aktualisiere die Ansicht.");
        case BuyVerdict::OutOfStock:
            return refuse("out-of-stock", "The vendor has run out of it.", "Der H\xC3\xA4ndler hat das nicht mehr auf Lager.");
        case BuyVerdict::NoMoney:
            return refuse("no-money", "The buyer cannot pay for it.", "Das Geld reicht daf\xC3\xBCr nicht.");
    }
    if (!CanCarry(bot, offer.item, count))
        return refuse("bags-full", "The bags have no room for it, or no more of it may be carried.",
            "In den Taschen ist kein Platz, oder mehr davon ist nicht erlaubt.");

    if (!tbhost::town::BuyItemFromVendorSlot(bot, offer.vendor, offer.slot, offer.item, count))
        return refuse("refused", "The vendor refused the purchase.", "Der H\xC3\xA4ndler hat den Kauf abgelehnt.");
    BuyResult out;
    out.ok = true;
    out.got = bot->GetItemCount(offer.item, false) - facts.have;
    out.spent = facts.money > bot->GetMoney() ? facts.money - bot->GetMoney() : 0;
    return out;
}

void HandleSupply(Request const& r)
{
    if (!RequireActive(r))
        return;
    std::size_t rows = 0;
    std::unordered_set<std::uint32_t> seen;
    for (Creature* vendor : NpcsInReach(r.bot, UNIT_NPC_FLAG_VENDOR))
        for (VendorOffer const& offer : OffersOf(r.bot, vendor))
        {
            if (rows >= kMaxSupplyRows || (offer.limited && offer.stock < offer.bundle) || !IsSupply(offer.item) ||
                !seen.insert(offer.item).second)
                continue;
            std::uint32_t const after = r.bot->GetItemCount(offer.item, false) + offer.bundle;
            Send(r, Row(r.name, "supply", offer.item, offer.bundle, "buy " + std::to_string(offer.item) + " " +
                std::to_string(after) + " " + std::to_string(ListPrice(offer.basePrice, offer.bundle, offer.bundle))));
            ++rows;
        }
    Send(r, End(r.name, "supply", rows));
}

void HandleBuy(Request const& r)
{
    std::uint32_t item = 0, after = 0;
    std::uint64_t price = 0;
    if (r.words.size() != 4 || !ParseNumber32(r.words[1], item) || !item || !ParseNumber32(r.words[2], after) ||
        !ParseNumber(r.words[3], price))
    {
        Fail(r, "usage", "Usage: remote <bot> buy <item> <after> <price>", "Aufruf: remote <Bot> buy <Gegenstand> <danach> <Preis>");
        return;
    }
    GuardScope guard(r);
    if (!Admitted(r, guard) || !RequireActive(r))
        return;
    VendorOffer offer;
    if (!FindOffer(r.bot, NpcsInReach(r.bot, UNIT_NPC_FLAG_VENDOR), item, 0, offer))
    {
        Fail(r, "no-vendor", "No vendor next to the bot sells that.", "Kein H\xC3\xA4ndler beim Bot verkauft das.");
        return;
    }
    BuyResult const result = Buy(r.bot, offer, offer.bundle, after, price);
    if (!result.ok)
    {
        Fail(r, result.code, result.english, result.german);
        return;
    }
    guard.Keep();
    Done(r);
}

void HandleRoute(Request const& r)
{
    std::uint32_t wanted = 0;
    if (r.words.size() > 2 || (r.words.size() == 2 && !ParseNumber32(r.words[1], wanted)))
    {
        Fail(r, "usage", "Usage: remote <bot> route [item]", "Aufruf: remote <Bot> route [Gegenstand]");
        return;
    }
    std::size_t rows = 0;
    for (Creature* vendor : NpcsWithin(r.bot, UNIT_NPC_FLAG_VENDOR, kRouteYd))
    {
        if (rows >= kMaxRouteRows)
            break;
        std::vector<VendorOffer> const offers = OffersOf(r.bot, vendor);
        auto const offer = std::find_if(offers.begin(), offers.end(),
            [wanted](VendorOffer const& o) { return wanted ? o.item == wanted : IsSupply(o.item); });
        if (offer == offers.end())
            continue;
        uint32 uiMap = 0;
        DBCPosition2D at;
        if (!DB2Manager::GetUiMapPosition(vendor->GetPositionX(), vendor->GetPositionY(), vendor->GetPositionZ(),
                int32(vendor->GetMapId()), int32(vendor->GetZoneId()), 0, 0, UI_MAP_SYSTEM_WORLD, true, &uiMap, &at))
            uiMap = 0;
        Send(r, Row(r.name, "route", offer->item, offer->bundle,
            GuideCommand(vendor->GetPositionX() - r.bot->GetPositionX(), vendor->GetPositionY() - r.bot->GetPositionY(), uiMap,
                uiMap ? at.X : 0.0f, uiMap ? at.Y : 0.0f,
                addon::Safe(tbtext::CreatureName(vendor->GetEntry(), tbtext::LocaleOf(r.caller))))));
        ++rows;
    }
    Send(r, End(r.name, "route", rows));
}
}

#endif
