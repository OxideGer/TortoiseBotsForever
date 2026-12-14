// The TBM verb `questlog <bot> <token> list|accept|share|turnin|drop` of the panel's Quests page. Accept, share and drop end in the
// core's own packet handlers, a turn-in in Player::RewardQuest behind the same checks the core's handler makes, so a bot can do
// here exactly what a player standing in its place could do.
#include "host/ext/TbExt.h"

#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1

#include "ObjectAccessor.h"   // host/TbQuestHelpers.h uses it without including it

#include "host/TbAddonChannel.h"
#include "host/TbGridHelpers.h"
#include "host/TbQuestHelpers.h"
#include "host/TbText.h"
#include "host/ext/TbExtGuardPure.h"
#include "host/ext/TbExtLegacy.h"
#include "host/ext/TbExtQuestLogPure.h"

#include "Creature.h"
#include "DB2Stores.h"
#include "DisableMgr.h"
#include "GameObject.h"
#include "Group.h"
#include "ItemTemplate.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "QuestDef.h"
#include "QuestPackets.h"
#include "QuestPools.h"
#include "WorldSession.h"

#include <chrono>
#include <list>

namespace TortoiseBots::ext
{
namespace
{
using questlog::Action;
using questlog::Request;

// Wide enough for the largest creature a player can talk to; the core's own reach test decides.
constexpr float kSearchRange = 30.0f;

pure::MutationGuard& Guard()
{
    static pure::MutationGuard guard(1500);
    return guard;
}

std::uint64_t NowMs()
{
    return std::uint64_t(std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count());
}

LocaleConstant ClientLocale(Player const* player)
{
    return player->GetSession()->GetSessionDbLocaleIndex();
}

// The names on the page are the client's, whatever language the player chose for the bots' talk: they match his own quest log.
std::string Title(Player const* reader, std::uint32_t questId, Quest const* quest)
{
    if (!quest)
        return tbtext::Phrase(reader, "Quest {1}", { std::to_string(questId) });
    std::string title = quest->GetLogTitle();
    if (QuestTemplateLocale const* names = sObjectMgr->GetQuestLocale(questId))
        ObjectMgr::GetLocaleString(names->LogTitle, ClientLocale(reader), title);
    return title;
}

std::string GoalName(Player const* reader, QuestObjective const& goal)
{
    LocaleConstant const locale = ClientLocale(reader);
    std::string name = goal.Description;
    if (QuestObjectivesLocale const* names = sObjectMgr->GetQuestObjectivesLocale(goal.ID))
        ObjectMgr::GetLocaleString(names->Description, locale, name);
    if (!name.empty())
        return name;
    switch (goal.Type)
    {
        case QUEST_OBJECTIVE_MONSTER:
        case QUEST_OBJECTIVE_TALKTO:
            return tbtext::CreatureName(std::uint32_t(goal.ObjectID), locale);
        case QUEST_OBJECTIVE_ITEM:
            if (ItemTemplate const* item = sObjectMgr->GetItemTemplate(std::uint32_t(goal.ObjectID)))
                if (char const* text = item->GetName(locale); text && *text)
                    return text;
            break;
        case QUEST_OBJECTIVE_GAMEOBJECT:
            if (GameObjectTemplate const* object = sObjectMgr->GetGameObjectTemplate(std::uint32_t(goal.ObjectID)))
            {
                name = object->name;
                if (GameObjectLocale const* names = sObjectMgr->GetGameObjectLocale(object->entry))
                    ObjectMgr::GetLocaleString(names->Name, locale, name);
                return name;
            }
            break;
        case QUEST_OBJECTIVE_MONEY:
            return tbtext::Phrase(reader, "Money");
        default:
            break;
    }
    return {};
}

std::vector<questlog::Goal> Goals(Player const* reader, Player* bot, std::uint16_t slot, Quest const* quest)
{
    std::vector<questlog::Goal> goals;
    for (QuestObjective const& goal : quest->GetObjectives())
    {
        if (goal.Flags & QUEST_OBJECTIVE_FLAG_HIDDEN)
            continue;
        questlog::Goal row;
        row.name = GoalName(reader, goal);
        if (goal.Type == QUEST_OBJECTIVE_CURRENCY)
        {
            row.need = std::uint32_t(std::max(goal.Amount, 1));
            row.have = bot->GetCurrencyQuantity(std::uint32_t(goal.ObjectID));
        }
        else if (goal.IsStoringValue() && goal.StorageIndex >= 0)
        {
            row.need = std::uint32_t(std::max(goal.Amount, 1));
            row.have = std::uint32_t(std::max(bot->GetQuestSlotObjectiveData(slot, goal), 0));
        }
        else
            row.have = bot->IsQuestObjectiveComplete(slot, quest, goal) ? 1 : 0;
        goals.push_back(std::move(row));
    }
    return goals;
}

// What the bot may pick at turn-in: the quest's own choices, then what its reward package holds for this character.
std::vector<questlog::Reward> Rewards(Player* bot, Quest const* quest)
{
    std::vector<questlog::Reward> rewards;
    auto const add = [&rewards](std::uint32_t id, bool currency)
    {
        for (questlog::Reward const& known : rewards)
            if (known.id == id && known.currency == currency)
                return;
        rewards.push_back({ id, currency });
    };
    for (std::size_t i = 0; i < QUEST_REWARD_CHOICES_COUNT; ++i)
        if (quest->RewardChoiceItemId[i])
            add(quest->RewardChoiceItemId[i], quest->RewardChoiceItemType[i] == LootItemType::Currency);
    if (std::uint32_t const package = quest->GetQuestPackageID())
    {
        std::size_t const before = rewards.size();
        if (auto const* items = sDB2Manager.GetQuestPackageItems(package))
            for (QuestPackageItemEntry const* item : *items)
                if (bot->CanSelectQuestPackageItem(item))
                    add(std::uint32_t(item->ItemID), false);
        if (rewards.size() == before)
            if (auto const* items = sDB2Manager.GetQuestPackageItemsFallback(package))
                for (QuestPackageItemEntry const* item : *items)
                    add(std::uint32_t(item->ItemID), false);
    }
    return rewards;
}

bool InLog(Player* bot, std::uint32_t quest)
{
    return bot->FindQuestSlot(quest) < MAX_QUEST_LOG_SIZE;
}

void SendList(Player* caller, Player* bot, std::string const& token)
{
    std::size_t rows = 0;
    for (std::uint16_t slot = 0; slot < MAX_QUEST_LOG_SIZE; ++slot)
    {
        std::uint32_t const id = bot->GetQuestSlotQuestId(slot);
        if (!id)
            continue;
        Quest const* const quest = sObjectMgr->GetQuestTemplate(id);
        QuestStatus const status = bot->GetQuestStatus(id);
        char const* const state = status == QUEST_STATUS_COMPLETE ? "complete" : status == QUEST_STATUS_FAILED ? "failed" : "incomplete";
        addon::Send(caller, questlog::Row(token, id, state, quest ? Goals(caller, bot, slot, quest) : std::vector<questlog::Goal>{},
            quest ? Rewards(bot, quest) : std::vector<questlog::Reward>{}, Title(caller, id, quest)));
        ++rows;
    }
    addon::Send(caller, questlog::End(token, rows));
}

// One answer to the caller. `bot` is always {1}; the last value is a quest title and gives way when the line is too long.
struct Reply
{
    Player* caller;
    Player* bot;

    std::string Text(std::string_view english, std::vector<std::string> args = {}) const
    {
        args.insert(args.begin(), bot->GetName());
        return pure::ClipUtf8(pure::WireText(tbtext::Phrase(caller, english, args)), 200);
    }
    void Err(std::string_view code, std::string_view english, std::vector<std::string> args = {}) const
    {
        addon::Err(caller, "questlog", code, Text(english, std::move(args)));
    }
    void Ack(std::string_view english, std::vector<std::string> args = {}) const
    {
        addon::Ack(caller, "questlog", "bot:" + bot->GetName(), 1, Text(english, std::move(args)));
    }
};

// The creature or game object beside the bot that gives (or takes) the quest. The caller's target comes first, so with two givers
// in reach the player decides; a game object cannot be targeted, so the bot's surroundings are searched too. `tooFar` tells a
// right target out of the bot's reach from no giver at all.
WorldObject* QuestObject(Player* caller, Player* bot, std::uint32_t quest, bool gives, bool& tooFar)
{
    auto const relates = [quest, gives](Object const* object)
    {
        return gives ? object->hasQuest(quest) : object->hasInvolvedQuest(quest);
    };
    tooFar = false;
    if (Unit* selected = caller->GetSelectedUnit())
    {
        if (Creature* creature = selected->ToCreature(); creature && relates(creature))
        {
            if (bot->CanInteractWithQuestGiver(creature))
                return creature;
            tooFar = true;
        }
    }

    WorldObject* best = nullptr;
    auto const consider = [&best, bot](WorldObject* object)
    {
        if (bot->CanInteractWithQuestGiver(object) && (!best || bot->GetDistance(object) < bot->GetDistance(best)))
            best = object;
    };
    std::list<Unit*> units;
    auto unitCheck = [&relates, bot](Unit* unit)
    {
        return unit->IsCreature() && bot->IsWithinDistInMap(unit, kSearchRange) && relates(unit);
    };
    units::VisitUnits(bot, units, unitCheck, kSearchRange);
    for (Unit* unit : units)
        consider(unit);
    std::list<GameObject*> objects;
    auto objectCheck = [&relates, bot](GameObject* object)
    {
        return bot->IsWithinDistInMap(object, kSearchRange) && relates(object);
    };
    units::VisitGameObjects(bot, objects, objectCheck, kSearchRange);
    for (GameObject* object : objects)
        consider(object);
    return best;
}

// Why Player::CanTakeQuest says no, in its own order. False when it says yes.
bool RefuseTaking(Reply const& reply, Quest const* quest)
{
    Player* const bot = reply.bot;
    if (bot->CanTakeQuest(quest, false))
        return false;
    if (DisableMgr::IsDisabledFor(DISABLE_TYPE_QUEST, quest->GetQuestId(), bot))
        reply.Err("disabled", "That quest is switched off on this server.");
    else if (!bot->SatisfyQuestStatus(quest, false))
        reply.Err("already-done", "{1} has already done that quest.");
    else if (!bot->SatisfyQuestExclusiveGroup(quest, false))
        reply.Err("excluded", "{1} has taken another quest that rules this one out.");
    else if (!bot->SatisfyQuestClass(quest, false))
        reply.Err("wrong-class", "{1} has the wrong class for that quest.");
    else if (!bot->SatisfyQuestRace(quest, false))
        reply.Err("wrong-race", "{1} has the wrong race for that quest.");
    else if (!bot->SatisfyQuestMinLevel(quest, false))
        reply.Err("low-level", "{1} needs level {2} for that quest.", { std::to_string(bot->GetQuestMinLevel(quest)) });
    else if (!bot->SatisfyQuestMaxLevel(quest, false))
        reply.Err("high-level", "{1} is too high in level for that quest.");
    else if (!bot->SatisfyQuestSkill(quest, false))
        reply.Err("skill", "{1} lacks the profession or skill for that quest.");
    else if (!bot->SatisfyQuestReputation(quest, false))
        reply.Err("reputation", "{1} lacks the reputation for that quest.");
    else if (!bot->SatisfyQuestDependentQuests(quest, false))
        reply.Err("prerequisite", "{1} must finish an earlier quest first.");
    else if (!bot->SatisfyQuestTimed(quest, false))
        reply.Err("timed", "{1} is already on a timed quest.");
    else if (!bot->SatisfyQuestDay(quest, false) || !bot->SatisfyQuestWeek(quest, false) || !bot->SatisfyQuestMonth(quest, false) ||
        !bot->SatisfyQuestSeasonal(quest, false))
        reply.Err("not-yet", "{1} can do that quest again only after the reset.");
    else
        reply.Err("requirements", "{1} does not meet the requirements of that quest.");
    return true;
}

// Each action answers and reports whether it changed anything.
bool Accept(Reply const& reply, Quest const* quest)
{
    Player* const bot = reply.bot;
    std::uint32_t const id = quest->GetQuestId();
    if (InLog(bot, id))
    {
        reply.Err("already-on", "{1} is already on that quest.");
        return false;
    }
    // A party member's share is an offer of its own: the sharer stands in for the giver, as on a player's screen.
    ObjectGuid giver;
    if (bot->GetSharedQuestID() == id)
        if (Player* sharer = ObjectAccessor::FindPlayer(bot->GetPlayerSharingQuest()))
            if (bot->IsInSameRaidWith(sharer) && sharer->CanShareQuest(id))
                giver = sharer->GetGUID();
    if (giver.IsEmpty())
    {
        bool tooFar = false;
        WorldObject* const object = QuestObject(reply.caller, bot, id, true, tooFar);
        if (!object)
        {
            if (tooFar)
                reply.Err("too-far", "{1} is too far from the quest giver.");
            else
                reply.Err("no-giver", "No giver of that quest is near {1}.");
            return false;
        }
        giver = object->GetGUID();
    }
    if (RefuseTaking(reply, quest))
        return false;
    if (!bot->SatisfyQuestLog(false))
    {
        reply.Err("log-full", "The quest log of {1} is full.");
        return false;
    }
    if (!bot->CanAddQuest(quest, false))
    {
        reply.Err("bags-full", "{1} has no bag space for the quest item.");
        return false;
    }
    WorldPackets::Quest::QuestGiverAcceptQuest packet{ WorldPacket(CMSG_QUEST_GIVER_ACCEPT_QUEST) };
    packet.QuestGiverGUID = giver;
    packet.QuestID = std::int32_t(id);
    bot->GetSession()->HandleQuestgiverAcceptQuestOpcode(packet);
    if (!InLog(bot, id))
    {
        reply.Err("not-accepted", "The quest could not be accepted.");
        return false;
    }
    reply.Ack("{1} accepted: {2}", { Title(reply.caller, id, quest) });
    return true;
}

bool Share(Reply const& reply, Quest const* quest)
{
    Player* const bot = reply.bot;
    std::uint32_t const id = quest->GetQuestId();
    Group* const group = bot->GetGroup();
    if (!group)
    {
        reply.Err("no-party", "{1} is in no party.");
        return false;
    }
    if (!bot->CanShareQuest(id) || !sQuestPoolMgr->IsQuestActive(id))
    {
        reply.Err("not-sharable", "That quest cannot be shared.");
        return false;
    }
    auto const count = [group, bot, id](auto const& holds)
    {
        std::uint32_t members = 0;
        for (GroupReference const& itr : group->GetMembers())
            if (Player* member = itr.GetSource(); member != bot && holds(member))
                ++members;
        return members;
    };
    auto const onQuest = [id](Player* member) { return member->FindQuestSlot(id) < MAX_QUEST_LOG_SIZE; };
    std::uint32_t const others = count([](Player*) { return true; });
    std::uint32_t const before = count(onQuest);
    tbhost::quest::PushToParty(bot, id);
    // An auto-accept quest is in the receiver's log at once, every other one waits for his answer.
    std::uint32_t const offered = count([bot, id](Player* member)
    {
        return member->GetPlayerSharingQuest() == bot->GetGUID() && member->GetSharedQuestID() == id;
    }) + (count(onQuest) - before);
    if (!offered)
    {
        reply.Err("nobody", "Nobody in the party can take that quest.");
        return false;
    }
    reply.Ack("{1} shared with {2} of {3}: {4}", { std::to_string(offered), std::to_string(others), Title(reply.caller, id, quest) });
    return true;
}

// Why Player::CanRewardQuest(quest) says no to a finished quest.
void RefuseReward(Reply const& reply, Quest const* quest)
{
    Player* const bot = reply.bot;
    std::uint64_t cost = quest->GetClassicRequiredMoney();
    bool items = true, currency = true;
    for (QuestObjective const& goal : quest->GetObjectives())
    {
        if (goal.Type == QUEST_OBJECTIVE_MONEY)
            cost = std::max<std::uint64_t>(cost, std::uint64_t(std::max(goal.Amount, 0)));
        else if (goal.Type == QUEST_OBJECTIVE_CURRENCY)
            currency = currency && bot->HasCurrency(std::uint32_t(goal.ObjectID), std::uint32_t(std::max(goal.Amount, 0)));
        else if (goal.Type == QUEST_OBJECTIVE_ITEM && !(goal.Flags2 & QUEST_OBJECTIVE_FLAG_2_QUEST_BOUND_ITEM))
            items = items && bot->GetItemCount(std::uint32_t(goal.ObjectID)) >= std::uint32_t(std::max(goal.Amount, 0));
    }
    if (!currency || !bot->HasEnoughMoney(cost))
        reply.Err("cost", "{1} cannot pay what that quest costs.");
    else if (!items)
        reply.Err("items", "{1} does not carry the quest items (the bank does not count).");
    else if (!bot->SatisfyQuestDay(quest, false) || !bot->SatisfyQuestWeek(quest, false) || !bot->SatisfyQuestMonth(quest, false))
        reply.Err("not-yet", "{1} can do that quest again only after the reset.");
    else
        reply.Err("not-now", "{1} may not turn that quest in right now.");
}

bool TurnIn(Reply const& reply, Quest const* quest, std::uint32_t named)
{
    Player* const bot = reply.bot;
    std::uint32_t const id = quest->GetQuestId();
    if (!InLog(bot, id))
    {
        reply.Err("not-on-quest", "{1} is not on that quest.");
        return false;
    }
    // A hand-in quest (repeatable deliveries) is never "complete" in the log: its items are counted below.
    if (bot->GetQuestStatus(id) != QUEST_STATUS_COMPLETE && !quest->IsTurnIn())
    {
        reply.Err("incomplete", "{1} has not finished that quest.");
        return false;
    }
    Object* ender = bot;
    if (!quest->HasFlag(QUEST_FLAGS_AUTO_COMPLETE))
    {
        bool tooFar = false;
        ender = QuestObject(reply.caller, bot, id, false, tooFar);
        if (!ender)
        {
            if (tooFar)
                reply.Err("too-far", "{1} is too far from the one who takes that quest.");
            else
                reply.Err("no-ender", "Nobody near {1} takes that quest.");
            return false;
        }
    }
    questlog::Reward reward;
    switch (questlog::PickReward(Rewards(bot, quest), named, reward))
    {
        case questlog::Pick::Missing:
            reply.Err("choose-reward", "Choose a reward first.");
            return false;
        case questlog::Pick::NotOffered:
            reply.Err("bad-reward", "That reward is not offered for this quest.");
            return false;
        case questlog::Pick::Nothing:
        case questlog::Pick::Chosen:
            break;
    }
    if (!bot->CanRewardQuest(quest, false))
    {
        RefuseReward(reply, quest);
        return false;
    }
    LootItemType const type = reward.currency ? LootItemType::Currency : LootItemType::Item;
    // RewardQuest drops a reward that does not fit without a word, so the room is checked right before it.
    if (!bot->CanRewardQuest(quest, type, reward.id, false))
    {
        auto const unique = [bot](std::uint32_t item)
        {
            ItemPosCountVec dest;
            return item && bot->CanStoreNewItem(NULL_BAG, NULL_SLOT, dest, item, 1) == EQUIP_ERR_ITEM_MAX_COUNT;
        };
        bool owned = !reward.currency && unique(reward.id);
        for (std::uint32_t i = 0; i < quest->GetRewItemsCount(); ++i)
            owned = owned || unique(quest->RewardItemId[i]);
        if (owned)
            reply.Err("unique", "{1} cannot carry another one of that reward.");
        else
            reply.Err("bags-full", "{1} has no bag space for the reward.");
        return false;
    }
    bot->RewardQuest(quest, type, reward.id, ender);
    if (InLog(bot, id))
    {
        reply.Err("not-turned-in", "The quest could not be turned in.");
        return false;
    }
    reply.Ack("{1} turned in: {2}", { Title(reply.caller, id, quest) });
    return true;
}

bool Drop(Reply const& reply, std::uint32_t id, Quest const* quest)
{
    Player* const bot = reply.bot;
    if (!InLog(bot, id))
    {
        reply.Err("not-on-quest", "{1} is not on that quest.");
        return false;
    }
    std::string const title = Title(reply.caller, id, quest);
    tbhost::quest::RemoveFromLog(bot, id);
    if (InLog(bot, id))
    {
        reply.Err("not-dropped", "That quest cannot be abandoned.");
        return false;
    }
    reply.Ack("{1} abandoned: {2}", { title });
    return true;
}

void HandleQuestLog(Player* caller, std::string_view args)
{
    if (!caller || !caller->GetSession() || !caller->IsInWorld())
        return;
    Request const request = questlog::Parse(args);
    if (request.action == Action::None)
    {
        addon::Err(caller, "questlog", "usage", "questlog <bot> <token> list | accept, share, turnin or drop <quest id>");
        return;
    }
    Player* const bot = RequireBot(caller, "questlog", request.bot, player::Tier::Owner);
    if (!bot)
        return;
    if (!bot->IsInWorld() || !bot->GetSession() || bot->IsBeingTeleported())
    {
        addon::Err(caller, "questlog", "not-online", "that bot is not online");
        return;
    }
    if (request.action == Action::List)
    {
        SendList(caller, bot, request.token);
        return;
    }
    Reply const reply{ caller, bot };
    Quest const* const quest = sObjectMgr->GetQuestTemplate(request.quest);
    // A quest the database no longer knows can still be taken out of the log.
    if (!quest && request.action != Action::Drop)
    {
        addon::Err(caller, "questlog", "no-such-quest",
            tbtext::Phrase(caller, "There is no quest with the ID {1}.", { std::to_string(request.quest) }));
        return;
    }
    if (!bot->IsAlive() && request.action != Action::Drop)
    {
        reply.Err("dead", "{1} must be alive.");
        return;
    }
    std::uint64_t const who = caller->GetGUID().GetCounter();
    std::string const what = std::to_string(bot->GetGUID().GetCounter()) + " " + std::to_string(int(request.action)) + " " +
        std::to_string(request.quest);
    if (!Guard().Admit(who, what, NowMs()))
    {
        addon::Err(caller, "questlog", "duplicate", "That was just done; wait a moment.");
        return;
    }
    bool changed = false;
    switch (request.action)
    {
        case Action::Accept:
            changed = Accept(reply, quest);
            break;
        case Action::Share:
            changed = Share(reply, quest);
            break;
        case Action::TurnIn:
            changed = TurnIn(reply, quest, request.reward);
            break;
        case Action::Drop:
            changed = Drop(reply, request.quest, quest);
            break;
        case Action::None:
        case Action::List:
            break;
    }
    if (!changed)
        Guard().Release(who, what);
}
}

void RegisterQuestLog()
{
    addon::RegisterVerb("questlog", &HandleQuestLog);
}
}


namespace TortoiseBots::ext::legacy
{
std::vector<QuestRow> ReadQuestLog(Player* reader, Player* bot)
{
    std::vector<QuestRow> out;
    for (std::uint16_t slot = 0; slot < MAX_QUEST_LOG_SIZE; ++slot)
    {
        std::uint32_t const id = bot->GetQuestSlotQuestId(slot);
        if (!id)
            continue;
        Quest const* const quest = sObjectMgr->GetQuestTemplate(id);
        QuestStatus const status = bot->GetQuestStatus(id);
        QuestRow row;
        row.id = id;
        row.status = status == QUEST_STATUS_COMPLETE ? 1 : status == QUEST_STATUS_FAILED ? 5 : 3;
        row.title = Title(reader, id, quest);
        if (quest)
        {
            row.level = std::uint32_t(std::max(0, int(bot->GetQuestLevel(quest))));
            std::vector<questlog::Goal> const goals = Goals(reader, bot, slot, quest);
            std::size_t i = 0;
            for (QuestObjective const& goal : quest->GetObjectives())
                if (!(goal.Flags & QUEST_OBJECTIVE_FLAG_HIDDEN) && i < goals.size())
                {
                    row.goals.push_back({ goal.ID, goals[i].have, std::max<std::uint32_t>(1, goals[i].need), goals[i].name });
                    ++i;
                }
        }
        out.push_back(std::move(row));
    }
    return out;
}
}

#endif
