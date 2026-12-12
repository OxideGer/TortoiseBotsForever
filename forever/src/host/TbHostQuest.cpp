// W3: `.tb quest <bot> status|accept|turnin|share|drop|reward` command handler.
// Compiled only when TORTOISEBOTS_SLICE1 is ON (`TbHost*.cpp` glob in CMakeLists.txt);
// TbH3Off.cpp answers `error code=engine-not-built cmd=quest` when OFF.
#include "host/TbCoreGlue.h"
#include "host/TbH3.h"
#include "host/TbAddonChannel.h"
#include "host/player/TbPlayerCmd.h"
#include "host/TbQuestHelpers.h"
#include "Creature.h"
#include "WorldSession.h"
#include <algorithm>
#include "TbBotMgr.h"
#include "host/TbEngineBrain.h"


#include "ObjectMgr.h"
#include "Player.h"
#include "QuestDef.h"

#include "playerbot/PlayerbotAI.h"
#include "playerbot/strategy/AiObjectContext.h"
#include "playerbot/strategy/Event.h"
#include "playerbot/strategy/Value.h"
#include "playerbot/strategy/values/QuestValues.h"
#include "PlayerbotAIStorage.h"

#include <cstdlib>
#include <string>
#include <vector>

namespace TortoiseBots
{
namespace h3
{
namespace
{
bool SendReply(ChatHandler* handler, Words const& args, std::vector<Rec> const& lines, Rec const& end)
{
    Reply reply(handler, args, "quest");
    reply.Begin();
    for (Rec const& line : lines)
        reply.Line(line);
    reply.End(end);
    return true;
}

bool ParseQuestId(std::string const& word, uint32& out)
{
    if (word.empty() || word.size() > 9)
        return false;
    char* end = nullptr;
    unsigned long const value = std::strtoul(word.c_str(), &end, 10);
    if (!end || *end != '\0' || !value)
        return false;
    out = uint32(value);
    return true;
}

std::string QuestStatusName(QuestStatus status)
{
    switch (status)
    {
        case QUEST_STATUS_NONE:       return "none";
        case QUEST_STATUS_COMPLETE:   return "complete";
        case QUEST_STATUS_INCOMPLETE: return "incomplete";
        case QUEST_STATUS_FAILED:     return "failed";
        case QUEST_STATUS_REWARDED:   return "rewarded";
        default:                      return "other";
    }
}

std::string ObjectivesSummary(Player const* bot, Quest const* quest)
{
    if (!bot || !quest)
        return {};
    std::string out;
    for (QuestObjective const& obj : quest->GetObjectives())
    {
        if (obj.Amount <= 0)
            continue;
        int32 const done = bot->GetQuestObjectiveData(obj);
        if (!out.empty())
            out += ';';
        out += std::to_string(done) + "/" + std::to_string(obj.Amount);
    }
    return out;
}

Player* ResolveQuestBot(ChatHandler* handler, Words const& args)
{
    if (args.w.empty())
    {
        Fail(handler, args, "quest", "missing-target", "name a bot first");
        return nullptr;
    }
    Player* bot = FindOnline(args.w[0]);
    if (!bot)
    {
        Fail(handler, args, "quest", "no-such-player", "no online character named " + args.w[0]);
        return nullptr;
    }
    if (!IsHostBot(bot))
    {
        Fail(handler, args, "quest", "not-a-bot", args.w[0] + " is not a host bot");
        return nullptr;
    }
    if (!MayLeadBots(handler, bot->GetGUID()))
    {
        Fail(handler, args, "quest", "not-allowed", "not allowed to command " + args.w[0]);
        return nullptr;
    }
    return bot;
}
} // namespace

void HandleAddonQuestLog(Player* requester, std::string_view input)
{
    auto fail = [&](char const* message) { addon::Err(requester, "questlog", "refused", message); };
    Words const args = Split(input);
    auto const& w = args.w;
    auto number = [](std::string const& word, uint32& value)
    {
        return word.find_first_not_of("0123456789") == std::string::npos && ParseQuestId(word, value);
    };
    uint32 nonce = 0;
    if (args.badToken || w.size() < 3 || !number(w[1], nonce))
        return fail("Invalid quest request.");
    Player* bot = FindOnline(w[0]);
    if (!player::MayManageQuestLog(requester, bot))
        return fail("Select your own available companion.");
    auto const& action = w[2];
    if (action == "list" && w.size() == 3)
    {
        uint32 count = 0;
        for (uint16 slot = 0; slot < MAX_QUEST_LOG_SIZE; ++slot)
        {
            uint32 const id = GetQuestSlotIdCompat(bot, slot);
            Quest const* q = id ? sObjectMgr->GetQuestTemplate(id) : nullptr;
            if (!q)
                continue;
            std::string choices;
            for (auto item : q->RewardChoiceItemId)
                if (item)
                    choices += (choices.empty() ? "" : ",") + std::to_string(item);
            std::string title(QuestTitleCompat(q));
            std::replace(title.begin(), title.end(), '|', ' ');
            addon::Send(requester, "TBM:QUEST_ROW|" + w[1] + "|" + std::to_string(id) + "|" +
                QuestStatusName(bot->GetQuestStatus(id)) + "|" + ObjectivesSummary(bot, q) + "|" + choices + "|" + title);
            ++count;
        }
        addon::Send(requester, "TBM:QUEST_END|" + w[1] + "|" + std::to_string(count));
        return;
    }

    uint32 id = 0, choice = 0;
    if ((w.size() != 4 && !(action == "turnin" && w.size() == 5 && number(w[4], choice))) ||
        !number(w[3], id) || !bot->IsAlive() || bot->IsInCombat() || bot->IsBeingTeleported())
        return fail("Invalid quest or companion busy.");
    Quest const* q = sObjectMgr->GetQuestTemplate(id);
    if (!q)
        return fail("Unknown quest.");
    QuestStatus const state = bot->GetQuestStatus(id);
    if (action != "accept" && bot->FindQuestSlot(id) >= MAX_QUEST_LOG_SIZE)
        return fail("Quest no longer in log.");
    if (action == "drop")
    {
        if (q->HasFlagEx(QUEST_FLAGS_EX_NO_ABANDON_ONCE_BEGUN))
            return fail("This quest cannot be abandoned.");
        tbhost::quest::RemoveFromLog(bot, id);
        if (bot->FindQuestSlot(id) < MAX_QUEST_LOG_SIZE)
            return fail("Could not abandon quest.");
    }
    else if (action == "share")
    {
        if (!bot->GetGroup() || bot->GetGroup() != requester->GetGroup() || !bot->CanShareQuest(id))
            return fail("This quest cannot be shared with your group.");
        tbhost::quest::PushToParty(bot, id);
    }
    else if (action == "accept" || action == "turnin")
    {
        Unit* target = requester->GetSelectedUnit();
        Creature* giver = target ? bot->GetNPCIfCanInteractWith(target->GetGUID(), UNIT_NPC_FLAG_QUESTGIVER, UNIT_NPC_FLAG_2_NONE) : nullptr;
        if (!giver)
            return fail("Target a quest giver near your companion.");
        if (action == "accept")
        {
            if (!giver->hasQuest(id) || !QuestIsVanillaEligibleCompat(q))
                return fail("Quest unavailable here.");
            WorldPackets::Quest::QuestGiverAcceptQuest packet{ WorldPacket(CMSG_QUEST_GIVER_ACCEPT_QUEST) };
            packet.QuestGiverGUID = giver->GetGUID();
            packet.QuestID = id;
            bot->GetSession()->HandleQuestgiverAcceptQuestOpcode(packet);
            if (!QuestIsAcceptedStatusCompat(bot->GetQuestStatus(id)))
                return fail("Quest not accepted.");
        }
        else
        {
            if (!giver->hasInvolvedQuest(id) || state != QUEST_STATUS_COMPLETE)
                return fail("Quest not ready here.");
            auto const& items = q->RewardChoiceItemId;
            auto const it = std::find(items.begin(), items.end(), choice);
            if ((choice && (it == items.end() || q->RewardChoiceItemType[it - items.begin()] != LootItemType::Item)) ||
                (!choice && std::any_of(items.begin(), items.end(), [](uint32 item) { return item != 0; })))
                return fail("Select a valid reward item.");
            WorldPackets::Quest::QuestGiverChooseReward packet{ WorldPacket(CMSG_QUEST_GIVER_CHOOSE_REWARD) };
            packet.QuestGiverGUID = giver->GetGUID();
            packet.QuestID = id;
            packet.Choice.LootItemType = LootItemType::Item;
            packet.Choice.Item.ItemID = choice;
            bot->GetSession()->HandleQuestgiverChooseRewardOpcode(packet);
            if (bot->FindQuestSlot(id) < MAX_QUEST_LOG_SIZE)
                return fail("Could not turn in quest.");
        }
    }
    else
        return fail("Unknown quest action.");
    addon::Ack(requester, "questlog", w[0], 1, action + " " + w[3]);
}

bool HandleQuest(ChatHandler* handler, Trinity::ChatCommands::Tail tail)
{
    Words const args = Split(std::string_view(tail));
    if (args.badToken)
        return Fail(handler, args, "quest", "bad-argument", "malformed echo token");
    if (!engine::Built())
        return Fail(handler, args, "quest", "engine-not-built", "the engine is not built in");

    Player* bot = ResolveQuestBot(handler, args);
    if (!bot)
        return false;
    if (args.w.size() < 2)
        return Fail(handler, args, "quest", "missing-verb", "expected status|accept|turnin|share|drop|reward");

    std::string const& verb = args.w[1];
    if (verb == "status")
    {
        if (args.w.size() > 2)
            return Fail(handler, args, "quest", "unexpected-argument", "unexpected argument after status");
        std::vector<Rec> lines;
        uint32 quests = 0;
        for (uint16 slot = 0; slot < MAX_QUEST_LOG_SIZE; ++slot)
        {
            uint32 const qId = GetQuestSlotIdCompat(bot, slot);
            if (!qId)
                continue;
            Quest const* q = sObjectMgr->GetQuestTemplate(qId);
            if (!q)
                continue;
            ++quests;
            Rec r("quest");
            r.S("bot", bot->GetName())
             .N("id", qId)
             .S("title", QuestTitleCompat(q))
             .S("status", QuestStatusName(bot->GetQuestStatus(qId)))
             .S("objectives", ObjectivesSummary(bot, q));
            lines.push_back(std::move(r));
        }
        Rec end("quest-end");
        end.S("bot", bot->GetName()).S("verb", "status").N("quests", quests);
        return SendReply(handler, args, lines, end);
    }

    PlayerbotAI* ai = PlayerbotAIStorage::Instance().GetAI(bot);
    if (!ai)
        return Fail(handler, args, "quest", "no-engine", "the bot has no running engine (`.tb engine <bot> on`)");

    {
        std::string code, detail;
        if (!CheckBotAccess(handler, bot, code, detail))
            return Fail(handler, args, "quest", code, detail);
    }

    if (verb == "accept")
    {
        if (args.w.size() < 3)
            return Fail(handler, args, "quest", "missing-argument", "expected <questId|*>");
        if (args.w.size() > 3)
            return Fail(handler, args, "quest", "unexpected-argument", "unexpected argument after quest id");
        std::string const& target = args.w[2];
        uint32 questId = 0;
        if (target != "*")
        {
            if (!ParseQuestId(target, questId))
                return Fail(handler, args, "quest", "bad-id", "invalid quest id: " + target);
            Quest const* q = sObjectMgr->GetQuestTemplate(questId);
            if (!q || !QuestIsVanillaEligibleCompat(q))
            {
                std::vector<Rec> lines;
                Rec r("quest");
                r.S("bot", bot->GetName()).S("verb", "accept").N("id", questId).S("status", "refused").S("code", "filtered");
                lines.push_back(std::move(r));
                Rec end("quest-end");
                end.S("bot", bot->GetName()).S("verb", "accept");
                return SendReply(handler, args, lines, end);
            }
        }

        ai::Event ev("tb_quest", target, bot);
        bool const ok = ai->DoSpecificAction("accept quest", ev);
        std::vector<Rec> lines;
        Rec r("quest");
        r.S("bot", bot->GetName()).S("verb", "accept");
        if (questId)
            r.N("id", questId);
        bool const accepted = questId ? QuestIsAcceptedStatusCompat(bot->GetQuestStatus(questId)) : ok;
        r.S("status", accepted ? "accepted" : "refused");
        lines.push_back(std::move(r));
        Rec end("quest-end");
        end.S("bot", bot->GetName()).S("verb", "accept");
        return SendReply(handler, args, lines, end);
    }

    if (verb == "turnin")
    {
        if (args.w.size() > 3)
            return Fail(handler, args, "quest", "unexpected-argument", "unexpected argument");
        uint32 questId = 0;
        if (args.w.size() == 3 && !ParseQuestId(args.w[2], questId))
            return Fail(handler, args, "quest", "bad-id", "invalid quest id: " + args.w[2]);

        ai::Event ev("tb_quest", "", bot);
        bool const ok = ai->DoSpecificAction("talk to quest giver", ev);
        bool const rewarded = questId ? bot->GetQuestRewardStatus(questId) : ok;
        std::vector<Rec> lines;
        Rec r("quest");
        r.S("bot", bot->GetName()).S("verb", "turnin");
        if (questId)
            r.N("id", questId);
        r.S("status", rewarded ? "ok" : "no-turnin");
        lines.push_back(std::move(r));
        Rec end("quest-end");
        end.S("bot", bot->GetName()).S("verb", "turnin");
        return SendReply(handler, args, lines, end);
    }

    if (verb == "share")
    {
        if (args.w.size() < 3)
            return Fail(handler, args, "quest", "missing-argument", "expected <questId>");
        if (args.w.size() > 3)
            return Fail(handler, args, "quest", "unexpected-argument", "unexpected argument");
        uint32 questId = 0;
        if (!ParseQuestId(args.w[2], questId))
            return Fail(handler, args, "quest", "bad-id", "invalid quest id: " + args.w[2]);
        ai::Event ev("tb_quest", args.w[2], bot);
        bool const shared = ai->DoSpecificAction("share", ev);
        std::vector<Rec> lines;
        Rec r("quest");
        r.S("bot", bot->GetName()).S("verb", "share").N("id", questId).S("status", shared ? "shared" : "refused");
        lines.push_back(std::move(r));
        Rec end("quest-end");
        end.S("bot", bot->GetName()).S("verb", "share");
        return SendReply(handler, args, lines, end);
    }

    if (verb == "drop")
    {
        if (args.w.size() < 3)
            return Fail(handler, args, "quest", "missing-argument", "expected <questId|all>");
        if (args.w.size() > 3)
            return Fail(handler, args, "quest", "unexpected-argument", "unexpected argument");
        std::string const& target = args.w[2];
        uint32 questId = 0;
        bool dropped = false;
        if (target == "all")
        {
            for (uint32 id : ai->GetAllCurrentQuestIds())
            {
                ai->DropQuest(id);
                dropped = true;
            }
        }
        else
        {
            if (!ParseQuestId(target, questId))
                return Fail(handler, args, "quest", "bad-id", "invalid quest id: " + target);
            if (bot->GetQuestStatus(questId) != QUEST_STATUS_NONE)
            {
                ai->DropQuest(questId);
                dropped = (bot->GetQuestStatus(questId) == QUEST_STATUS_NONE);
            }
        }
        std::vector<Rec> lines;
        Rec r("quest");
        r.S("bot", bot->GetName()).S("verb", "drop");
        if (questId)
            r.N("id", questId);
        r.S("status", dropped ? "dropped" : "refused");
        lines.push_back(std::move(r));
        Rec end("quest-end");
        end.S("bot", bot->GetName()).S("verb", "drop");
        return SendReply(handler, args, lines, end);
    }

    if (verb == "reward")
    {
        if (args.w.size() < 3)
            return Fail(handler, args, "quest", "missing-argument", "expected auto|list|ask|reset|?");
        if (args.w.size() > 3)
            return Fail(handler, args, "quest", "unexpected-argument", "unexpected argument");
        std::string const& mode = args.w[2];
        if (mode != "auto" && mode != "list" && mode != "ask" && mode != "reset" && mode != "?")
            return Fail(handler, args, "quest", "bad-argument", "expected auto|list|ask|reset|?");
        ai::Event ev("tb_quest", mode, bot);
        ai->DoSpecificAction("quest reward", ev);
        uint8 const cur = ai->GetAiObjectContext()->GetValue<uint8>("quest reward")->Get();
        char const* modeName = "config";
        switch (static_cast<ai::QuestRewardOptionType>(cur))
        {
            case ai::QuestRewardOptionType::QUEST_REWARD_OPTION_AUTO: modeName = "auto"; break;
            case ai::QuestRewardOptionType::QUEST_REWARD_OPTION_LIST: modeName = "list"; break;
            case ai::QuestRewardOptionType::QUEST_REWARD_OPTION_ASK:  modeName = "ask"; break;
            default: break;
        }
        std::vector<Rec> lines;
        Rec r("quest");
        r.S("bot", bot->GetName()).S("verb", "reward").S("mode", modeName);
        lines.push_back(std::move(r));
        Rec end("quest-end");
        end.S("bot", bot->GetName()).S("verb", "reward");
        return SendReply(handler, args, lines, end);
    }

    return Fail(handler, args, "quest", "unknown-verb", "unknown quest verb: " + verb);
}

void RebuildQuestEligibility()
{
    RebuildQuestEligibilityCompat();
}

void ClearQuestEligibility()
{
    ClearQuestEligibilityCompat();
}

} // namespace h3
} // namespace TortoiseBots
