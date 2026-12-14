// The remote verbs of the panel (`prep`, `bag`, `bank`, `remote`): registration, dispatch and what their files share.
#include "host/ext/TbExtRemote.h"

#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1

#include "TbBotMgr.h"
#include "host/TbAddonChannel.h"
#include "host/TbHostMailPure.h"
#include "host/TbHostTown.h"
#include "host/TbText.h"
#include "host/ext/TbExtGuardPure.h"
#include "host/ext/TbExtRemoteErrandPure.h"
#include "host/player/TbPlayerCmd.h"
#include "runtime/ClaimLifecycle.h"
#include "runtime/HireLifecycle.h"

#include "CellImpl.h"
#include "Common.h"
#include "GridNotifiers.h"
#include "GridNotifiersImpl.h"
#include "Group.h"
#include "ObjectAccessor.h"
#include "RBAC.h"
#include "ScriptMgr.h"
#include "SharedDefines.h"
#include "WorldSession.h"

#include <algorithm>
#include <chrono>
#include <list>

namespace TortoiseBots::ext::remote
{
namespace
{
constexpr std::uint64_t kGuardMs = 3000;
constexpr float kReachScanYd = 15.0f;     // wider than any NPC's own reach, which decides

ext::pure::MutationGuard& Guard()
{
    static ext::pure::MutationGuard guard(kGuardMs);
    return guard;
}

bool Open(Player* caller, std::string_view verb, std::string_view args, Request& out)
{
    WordList const words = Words(args);
    Player* bot = RequireBot(caller, verb, words.empty() ? std::string_view() : words.front(), player::Tier::Owner);
    if (!bot)
        return false;
    out.caller = caller;
    out.bot = bot;
    out.verb = verb;
    out.name = addon::Safe(bot->GetName());
    out.words.assign(words.begin() + 1, words.end());
    if (bot == caller)
        return Fail(out, "self", "Pick a companion, not yourself.", "Nimm einen Begleiter, nicht dich selbst.");
    if (!bot->IsInWorld() || !bot->GetSession() || !bot->FindMap())
        return Fail(out, "not-in-world", "That bot is between two places, try again.",
            "Der Bot wechselt gerade den Ort, versuch es gleich noch einmal.");
    return true;
}

void PrepVerb(Player* caller, std::string_view args)
{
    Request r;
    if (Open(caller, "prep", args, r))
        HandlePrep(r);
}

void BagVerb(Player* caller, std::string_view args)
{
    Request r;
    if (Open(caller, "bag", args, r))
        HandleBag(r);
}

void BankVerb(Player* caller, std::string_view args)
{
    Request r;
    if (Open(caller, "bank", args, r))
        HandleBank(r);
}

struct Mode
{
    std::string_view word;
    void (*handler)(Request const&);
};

constexpr Mode kModes[] =
{
    { "mail", &HandleMail },
    { "take", &HandleTakeItem },
    { "money", &HandleTakeMoney },
    { "send", &HandleSendStack },
    { "supply", &HandleSupply },
    { "buy", &HandleBuy },
    { "route", &HandleRoute },
    { "plan", &HandlePlan },
    { "team", &HandleTeam },
    { "camp", &HandleCamp },
    { "cast", &HandleCast },
    { "kit", &HandleKit },
    { "equip", &HandleEquip },
    { "enchant", &HandleEnchant },
    { "errand", &HandleErrand },
};

void RemoteVerb(Player* caller, std::string_view args)
{
    Request r;
    if (!Open(caller, "remote", args, r))
        return;
    if (!r.words.empty())
        for (Mode const& mode : kModes)
            if (mode.word == r.words.front())
            {
                mode.handler(r);
                return;
            }
    Fail(r, "usage", "Unknown remote request.", "Unbekannte Anfrage.");
}

class tortoisebots_ext_remote_tick : public WorldScript
{
public:
    tortoisebots_ext_remote_tick() : WorldScript("tortoisebots_ext_remote_tick") { }

    void OnStartup() override { PrepareErrands(); }

    void OnUpdate(uint32 diff) override
    {
        TickEnchants();
        TickErrands(diff);
    }
};

// A bot on a trip has its engine paused, so an order it is given in chat would wait for the trip to end.
class tortoisebots_ext_remote_chat : public PlayerScript
{
public:
    tortoisebots_ext_remote_chat() : PlayerScript("tortoisebots_ext_remote_chat") { }

    void OnChat(Player* player, uint32 type, uint32 lang, std::string& /*text*/, Player* receiver) override
    {
        if (type == CHAT_MSG_WHISPER && receiver && Speaks(player, lang))
            NoteChatOrder(player->GetGUID(), receiver->GetGUID());
    }

    void OnChat(Player* player, uint32 /*type*/, uint32 lang, std::string& text, Group* group) override
    {
        if (!group || !Speaks(player, lang))
            return;
        std::string const line = player::LowerWord(text);
        for (GroupReference const& reference : group->GetMembers())
            if (Player* member = reference.GetSource();
                member && member != player && errand::IsPartyOrder(line, player::LowerWord(member->GetName())))
                NoteChatOrder(player->GetGUID(), member->GetGUID());
    }

private:
    static bool Speaks(Player* player, uint32 lang)
    {
        return AnyErrand() && player && player->GetSession() && !player->GetSession()->IsBot() && lang != uint32(LANG_ADDON) &&
            lang != uint32(LANG_ADDON_LOGGED);
    }
};
}

std::uint64_t NowMs()
{
    return std::uint64_t(
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
}

bool German(Player const* player)
{
    return tbtext::LocaleOf(player) == LOCALE_deDE;
}

std::string Pick(Player const* player, std::string_view english, std::string_view german)
{
    return std::string(German(player) ? german : english);
}

bool Fail(Request const& r, std::string_view code, std::string_view english, std::string_view german)
{
    addon::Err(r.caller, r.verb, code, Pick(r.caller, english, german));
    return false;
}

void Done(Request const& r, std::string_view detail)
{
    addon::Ack(r.caller, r.verb, "bot:" + r.name, 1, detail);
}

void Send(Request const& r, std::string const& line)
{
    addon::Send(r.caller, line);
}

GuardScope::GuardScope(Request const& r) : m_caller(r.caller->GetGUID().GetCounter())
{
    m_key = r.verb + " " + std::to_string(r.bot->GetGUID().GetCounter());
    for (std::string_view word : r.words)
    {
        m_key.push_back(' ');
        m_key.append(word);
    }
    m_admitted = Guard().Admit(m_caller, m_key, NowMs());
}

GuardScope::~GuardScope()
{
    if (m_admitted && !m_keep)
        Guard().Release(m_caller, m_key);
}

bool Admitted(Request const& r, GuardScope const& guard)
{
    return guard.Ok() ? true
                      : Fail(r, "duplicate", "That request was just carried out.", "Diese Anfrage wurde gerade erledigt.");
}

bool InBags(Player const* bot, std::uint8_t bag, std::uint8_t slot)
{
    if (bag == INVENTORY_SLOT_BAG_0)
        return slot >= INVENTORY_SLOT_ITEM_START && slot < BackpackSlotEnd(bot);
    if (bag < INVENTORY_SLOT_BAG_START || bag >= INVENTORY_SLOT_BAG_END)
        return false;
    Bag const* carried = bot->GetBagByPos(bag);
    return carried && slot < carried->GetBagSize();
}

SlotRef RefOf(Item const* item)
{
    return { item->GetGUID().GetCounter(), item->GetBagSlot(), item->GetSlot() };
}

Item* RequireItem(Request const& r, SlotRef const& at)
{
    Item* item = r.bot->GetItemByPos(at.bag, at.slot);
    if (JudgeSlot(at, item ? item->GetGUID().GetCounter() : 0) != SlotVerdict::Ok)
    {
        Fail(r, "changed", "That item is no longer there. Refresh the view.",
            "Der Gegenstand liegt nicht mehr dort. Aktualisiere die Ansicht.");
        return nullptr;
    }
    if (item->IsInTrade())
    {
        Fail(r, "in-trade", "That item is in a trade window.", "Der Gegenstand liegt in einem Handelsfenster.");
        return nullptr;
    }
    return item;
}

bool RequireActive(Request const& r)
{
    if (!r.bot->IsAlive())
        return Fail(r, "dead", "The bot must be alive.", "Der Bot muss am Leben sein.");
    if (r.bot->IsBeingTeleported() || r.bot->IsInFlight())
        return Fail(r, "travelling", "The bot is travelling.", "Der Bot ist unterwegs.");
    return true;
}

std::vector<Creature*> NpcsWithin(Player* bot, std::uint32_t npcFlag, float yards)
{
    std::list<Creature*> found;
    Trinity::AnyUnitInObjectRangeCheck check(bot, yards);
    Trinity::CreatureListSearcher<Trinity::AnyUnitInObjectRangeCheck> searcher(bot, found, check);
    Cell::VisitGridObjects(bot, searcher, yards);

    std::vector<Creature*> out;
    for (Creature* creature : found)
        if (creature->HasNpcFlag(NPCFlags(npcFlag)) && creature->InSamePhase(bot) && creature->GetReactionTo(bot) > REP_UNFRIENDLY)
            out.push_back(creature);
    std::sort(out.begin(), out.end(), [bot](Creature* a, Creature* b) { return bot->GetDistance(a) < bot->GetDistance(b); });
    return out;
}

std::vector<Creature*> NpcsInReach(Player* bot, std::uint32_t npcFlag)
{
    std::vector<Creature*> out = NpcsWithin(bot, npcFlag, kReachScanYd);
    std::erase_if(out, [&](Creature* creature) { return !tbhost::town::NpcIfCanInteract(bot, creature->GetGUID(), npcFlag); });
    return out;
}

bool PurseRestricted(Player const* caller, Player const* bot)
{
    bool const owned = BotMgr::Instance().IsOwnedBot(bot->GetGUID());
    return !caller->GetSession()->HasPermission(rbac::RBAC_PERM_COMMAND_GM) &&
        mail::PoolPurseRestricted(!owned, owned, ClaimLifecycle::Instance().IsClaimed(std::uint32_t(bot->GetGUID().GetCounter())));
}

std::vector<Player*> Companions(Player* caller, Player* bot)
{
    std::vector<Player*> out;
    WorldSession* session = caller ? caller->GetSession() : nullptr;
    if (!session)
        return out;
    BotMgr const& manager = BotMgr::Instance();
    HireLifecycle const& hires = HireLifecycle::Instance();
    std::uint32_t const bnet = session->GetBattlenetAccountId();
    for (ObjectGuid const& guid : manager.BotGuids())
    {
        Player* other = ObjectAccessor::FindPlayer(guid);
        if (!other || other == bot || other == caller)
            continue;
        // The cheap bindings first: the verdict reads the account store, and a GameMaster's covers every bot of the realm.
        bool const own = bnet && manager.IsOwnedBot(guid) && manager.AddingOwnerBnetOf(guid) == bnet;
        bool const hired = hires.IsHired(guid) && hires.GetMaster(guid) == caller->GetGUID();
        bool const grouped = caller->GetGroup() && caller->GetGroup() == other->GetGroup();
        if ((own || hired || grouped) && player::CallerOwnerOrHirerVerdict(caller, other) == player::Verdict::Allowed)
            out.push_back(other);
    }
    std::sort(out.begin(), out.end(), [](Player* a, Player* b) { return a->GetName() < b->GetName(); });
    return out;
}
}

namespace TortoiseBots::ext
{
void RegisterRemote()
{
    addon::RegisterVerb("prep", &remote::PrepVerb);
    addon::RegisterVerb("bag", &remote::BagVerb);
    addon::RegisterVerb("bank", &remote::BankVerb);
    addon::RegisterVerb("remote", &remote::RemoteVerb);
    new remote::tortoisebots_ext_remote_tick();
    new remote::tortoisebots_ext_remote_chat();
}

void LoadRemoteConfig()
{
    remote::LoadErrandConfig();
}
}

#endif
