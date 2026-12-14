// `remote <bot> plan|team`: what one to three placements of a camp spell take, who of the party carries it, and the purchase of what
// is missing by a companion that stands next to a vendor.
#include "host/ext/TbExtRemote.h"

#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1

#include "host/TbAddonChannel.h"

#include <algorithm>

namespace TortoiseBots::ext::remote
{
namespace
{
std::uint32_t Holds(Player* who, Need const& need)
{
    if (need.kind == Need::Kind::Category)
        return who->HasItemTotemCategory(need.id) ? 1 : 0;
    return who->GetItemCount(need.id, false);
}

// The bot first, then the caller's companions. The caller's own bags count as stock, but the caller's money is never spent.
struct Party
{
    std::vector<Player*> buyers;
    std::vector<Player*> holders;
};

Party PartyOf(Request const& r)
{
    Party out;
    std::vector<Player*> const companions = Companions(r.caller, r.bot);
    out.buyers.push_back(r.bot);
    for (Player* other : companions)
        if (!PurseRestricted(r.caller, other))
            out.buyers.push_back(other);
    out.holders = companions;
    out.holders.push_back(r.caller);
    return out;
}

std::uint32_t TotalOf(Request const& r, Party const& party, Need const& need)
{
    std::uint32_t total = Holds(r.bot, need);
    for (Player* other : party.holders)
        total += Holds(other, need);
    return total;
}

// The purchase that covers `missing` at a vendor next to `buyer`; the count is in whole bundles.
bool QuoteFor(Player* buyer, std::uint32_t item, std::uint32_t missing, VendorOffer& offer, std::uint32_t& count)
{
    if (!buyer->IsAlive() || buyer->IsInCombat() || buyer->IsBeingTeleported())
        return false;
    if (!FindOffer(buyer, NpcsInReach(buyer, UNIT_NPC_FLAG_VENDOR), item, 0, offer))
        return false;
    count = BundledCount(missing, offer.bundle, offer.limited, offer.stock, true);
    return count && buyer->HasEnoughMoney(Charge(buyer, offer.vendor, ListPrice(offer.basePrice, offer.bundle, count))) &&
        CanCarry(buyer, item, count);
}

bool RequirePlan(Request const& r, std::uint32_t& spell, std::uint32_t& sets)
{
    if (r.words.size() == 3 && ParsePlan(r.words, 1, spell, sets) && IsCampSpell(spell))
        return true;
    return Fail(r, "usage", "Usage: remote <bot> plan <camp spell> <1-3>", "Aufruf: remote <Bot> plan <Lagerzauber> <1-3>");
}
}

void HandlePlan(Request const& r)
{
    std::uint32_t spell = 0, sets = 0;
    if (!RequirePlan(r, spell, sets))
        return;
    Party const party = PartyOf(r);
    std::vector<Need> const needs = NeedsOf(spell, sets);
    for (Need const& need : needs)
    {
        std::uint32_t const have = Holds(r.bot, need);
        std::uint32_t const total = TotalOf(r, party, need);
        Send(r, Row(r.name, "plan", need.id, need.count, NeedCommand(need.kind, have, total)));
        for (Player* other : party.holders)
            if (std::uint32_t const held = Holds(other, need))
                Send(r, SourceRow(r.name, need.id, addon::Safe(other->GetName()), held));

        std::uint32_t const missing = Missing(need.count, total);
        if (!missing || need.kind == Need::Kind::Category)
            continue;
        for (Player* buyer : party.buyers)
        {
            VendorOffer offer;
            std::uint32_t count = 0;
            if (!QuoteFor(buyer, need.id, missing, offer, count))
                continue;
            TeamOrder order;
            order.spell = spell;
            order.sets = sets;
            order.item = need.id;
            order.buyer = buyer->GetGUID().GetCounter();
            order.after = buyer->GetItemCount(need.id, false) + count;
            order.count = count;
            order.price = ListPrice(offer.basePrice, offer.bundle, count);
            Send(r, QuoteRow(r.name, addon::Safe(buyer->GetName()), order));
            break;
        }
    }
    Send(r, End(r.name, "plan", needs.size()));
}

void HandleTeam(Request const& r)
{
    TeamOrder order;
    if (!ParseTeam(r.words, 1, order) || !IsCampSpell(order.spell))
    {
        Fail(r, "usage", "Usage: remote <bot> team <spell> <sets> <item> <buyer> <after> <count> <price>",
            "Aufruf: remote <Bot> team <Zauber> <Sets> <Gegenstand> <Einkauf> <danach> <Anzahl> <Preis>");
        return;
    }
    GuardScope guard(r);
    if (!Admitted(r, guard))
        return;
    Party const party = PartyOf(r);
    auto const buyer = std::find_if(party.buyers.begin(), party.buyers.end(),
        [&](Player* who) { return who->GetGUID().GetCounter() == order.buyer; });
    if (buyer == party.buyers.end())
    {
        Fail(r, "no-buyer", "That companion cannot buy for you now.", "Dieser Begleiter kann gerade nicht einkaufen.");
        return;
    }

    // What is missing is worked out again: another companion may have bought or looted it since the plan was shown.
    std::vector<Need> const needs = NeedsOf(order.spell, order.sets);
    auto const need = std::find_if(needs.begin(), needs.end(),
        [&](Need const& n) { return n.kind != Need::Kind::Category && n.id == order.item && Missing(n.count, TotalOf(r, party, n)); });
    if (need == needs.end())
    {
        Fail(r, "covered", "Nothing of that is missing any more. Refresh the view.",
            "Davon fehlt nichts mehr. Aktualisiere die Ansicht.");
        return;
    }
    VendorOffer offer;
    std::uint32_t count = 0;
    if (!QuoteFor(*buyer, order.item, Missing(need->count, TotalOf(r, party, *need)), offer, count) || count != order.count)
    {
        Fail(r, "changed", "That offer no longer stands. Refresh the view.", "Dieses Angebot gilt nicht mehr. Aktualisiere die Ansicht.");
        return;
    }
    BuyResult const result = Buy(*buyer, offer, count, order.after, order.price);
    if (!result.ok)
    {
        Fail(r, result.code, result.english, result.german);
        return;
    }
    guard.Keep();
    Done(r);
}
}

#endif
