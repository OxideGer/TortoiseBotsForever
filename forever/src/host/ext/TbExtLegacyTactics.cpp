// The player's plan for a boss: what the damage dealers kill first, where the boss is tanked, no area spells. Kept per boss
// (`tb_panel_store`) and carried out while that boss fights the player's group; between fights nothing is changed.
#include "host/TbCoreGlue.h"
#include "host/ext/TbExt.h"

#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1

#include "host/ext/TbExtLegacy.h"
#include "host/ext/TbExtLegacyFinderPure.h"
#include "host/ext/TbExtLegacyTacticsPure.h"
#include "host/ext/TbExtText.h"

#include "TbBotMgr.h"
#include "host/TbIgnore.h"
#include "host/TbOrdersApi.h"
#include "host/player/TbPlayerCmd.h"

#include "CombatManager.h"
#include "Creature.h"
#include "CreatureData.h"
#include "Group.h"
#include "MotionMaster.h"
#include "ObjectAccessor.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "ScriptMgr.h"
#include "WorldSession.h"

#include "PlayerbotAIStorage.h"
#include "playerbot/PlayerbotAI.h"
#include "playerbot/strategy/AiObjectContext.h"

#include <set>
#include <unordered_set>

namespace TortoiseBots::ext::legacy
{
namespace
{
constexpr uint32 kTickMs = 1500;
constexpr float kSpotYards = 5.0f;
constexpr float kAddYards = 60.0f;

// World thread only.
std::unordered_set<ObjectGuid> s_planners;        // players in the world who have a plan
std::unordered_set<ObjectGuid> s_quiet;           // bots whose area spells a plan switched off

void Say(Player* player, std::string const& english, std::string const& german)
{
    player::Say(player, Text(player, english.c_str(), german.c_str()));
}

std::uint64_t Key(Player const* player) { return player->GetGUID().GetCounter(); }

std::string NameOfEntry(Player* player, uint32 entry)
{
    CreatureTemplate const* proto = sObjectMgr->GetCreatureTemplate(entry);
    if (!proto)
        return std::to_string(entry);
    std::string name = proto->Name;
    if (CreatureLocale const* words = sObjectMgr->GetCreatureLocale(entry))
        if (LocaleConstant const locale = player->GetSession()->GetSessionDbLocaleIndex(); words->Name.size() > std::size_t(locale) &&
            !words->Name[locale].empty())
            name = words->Name[locale];
    return name;
}

std::string Describe(Player* player, BossPlan const& plan)
{
    std::string out;
    auto const add = [&](char const* english, char const* german) { out += (out.empty() ? "" : ", ") + Text(player, english, german); };
    if (plan.order == KillOrder::Adds)
        add("adds first", "zuerst die Helfer");
    if (plan.order == KillOrder::Boss)
        add("boss first", "zuerst der Boss");
    if (plan.spot)
        add("tanked at your spot", "wird an Eurer Stelle getankt");
    if (plan.noAoe)
        add("no area spells", "keine Fl\xC3\xA4" "chenzauber");
    return out.empty() ? Text(player, "no plan", "kein Plan") : out;
}

void List(Player* player)
{
    bool any = false;
    for (auto const& [name, value] : store::All(Key(player), "tactic"))
    {
        BossPlan plan;
        uint32 entry = 0;
        if (!Number(name, 10, entry) || !ReadPlan(value, plan))
            continue;
        player::Say(player, NameOfEntry(player, entry) + ": " + Describe(player, plan));
        any = true;
    }
    if (!any)
        Say(player, "You have no boss plans. Select a boss and give an order.", "Ihr habt keine Bosspl\xC3\xA4ne. W\xC3\xA4hlt einen Boss aus und gebt eine Anweisung.");
}

void SetQuiet(Player* bot, bool on)
{
    PlayerbotAI* ai = PlayerbotAIStorage::Instance().GetAI(bot);
    if (!ai || (on ? ai->HasStrategy("no aoe", BotState::BOT_STATE_COMBAT) : !s_quiet.count(bot->GetGUID())))
        return;
    ai->ChangeStrategy(on ? "+no aoe" : "-no aoe", BotState::BOT_STATE_COMBAT);
    if (on)
        s_quiet.insert(bot->GetGUID());
    else
        s_quiet.erase(bot->GetGUID());
}

void Attack(Player* bot, Unit* target)
{
    PlayerbotAI* ai = PlayerbotAIStorage::Instance().GetAI(bot);
    if (!ai || !ai->GetAiObjectContext())
        return;
    auto* current = ai->GetAiObjectContext()->GetValue<Unit*>("current target");
    if ((current && current->Get() == target) || !bot->IsValidAttackTarget(target) || i13::IsIgnored(bot, target->GetGUID()))
        return;
    h3::OrderSpec spec;
    spec.verb = "attack";
    spec.unit = target->GetGUID();
    std::string code, detail;
    uint32 seq = 0;
    h3::QueueOrder(bot, spec, code, detail, seq);
}

// The weakest living helper of the boss in the bot's reach that no crowd control holds.
Unit* AddFor(Player* bot, std::set<Unit*> const& enemies, Unit* boss)
{
    Unit* best = nullptr;
    for (Unit* unit : enemies)
        if (unit != boss && unit->IsAlive() && unit->IsCreature() && bot->IsWithinDistInMap(unit, kAddYards) && bot->IsValidAttackTarget(unit) &&
            !unit->HasBreakableByDamageCrowdControlAura() && (!best || unit->GetHealth() < best->GetHealth()))
            best = unit;
    return best;
}

void Fight(Player* player)
{
    std::vector<Player*> const bots = GroupBots(player);
    std::set<Unit*> enemies;
    auto const collect = [&enemies](Player* member)
    {
        for (auto const& [guid, ref] : member->GetCombatManager().GetPvECombatRefs())
            if (Unit* other = ref->GetOther(member))
                enemies.insert(other);
    };
    collect(player);
    for (Player* bot : bots)
        if (bot->GetMap() == player->GetMap())
            collect(bot);
    BossPlan plan;
    Unit* boss = nullptr;
    for (Unit* unit : enemies)
        if (unit->IsCreature() && unit->IsAlive() && ReadPlan(store::Get(Key(player), "tactic", std::to_string(unit->GetEntry())), plan) && !plan.Empty())
        {
            boss = unit;
            break;
        }
    for (Player* bot : bots)
    {
        bool const here = boss && bot->IsAlive() && bot->GetMap() == boss->GetMap();
        SetQuiet(bot, here && plan.noAoe);
        if (!here)
            continue;
        if (plan.order != KillOrder::Any && RoleOf(bot) == kDamage)
        {
            Unit* target = plan.order == KillOrder::Adds ? AddFor(bot, enemies, boss) : nullptr;
            Attack(bot, target ? target : boss);
        }
        if (plan.spot && plan.map == bot->GetMapId() && boss->GetVictim() == bot && !bot->IsNonMeleeSpellCast(false) &&
            bot->GetExactDist2d(plan.x, plan.y) > kSpotYards && bot->GetExactDist2d(plan.x, plan.y) < 100.0f && !bot->HasUnitState(UNIT_STATE_NOT_MOVE))
            bot->GetMotionMaster()->MovePoint(0, plan.x, plan.y, plan.z);
    }
}

class tortoisebots_ext_legacy_tactics : public WorldScript
{
public:
    tortoisebots_ext_legacy_tactics() : WorldScript("tortoisebots_ext_legacy_tactics") { }

    void OnUpdate(uint32 diff) override
    {
        _wait += diff;
        if (_wait < kTickMs)
            return;
        _wait = 0;
        for (ObjectGuid const& guid : s_planners)
            if (Player* player = ObjectAccessor::FindPlayer(guid); player && player->GetGroup())
                Fight(player);
    }

private:
    uint32 _wait = 0;
};

class tortoisebots_ext_legacy_planner : public PlayerScript
{
public:
    tortoisebots_ext_legacy_planner() : PlayerScript("tortoisebots_ext_legacy_planner") { }

    void OnLogin(Player* player, bool /*firstLogin*/) override
    {
        if (!BotMgr::Instance().IsBot(player->GetGUID()) && !store::All(Key(player), "tactic").empty())
            s_planners.insert(player->GetGUID());
    }

    void OnLogout(Player* player) override
    {
        s_planners.erase(player->GetGUID());
        s_quiet.erase(player->GetGUID());
    }
};
}

void HandleTactics(Player* player, std::string const& what)
{
    if (what == "list")
        return List(player);
    BossPlan plan;
    if (BossPlan probe; !ApplyTactic(probe, what))
        return Say(player, "That is no boss plan.", "Das ist kein Bossplan.");
    Unit* target = player->GetSelectedUnit();
    Creature* boss = target ? target->ToCreature() : nullptr;
    if (!boss || boss->IsPet() || boss->IsFriendlyTo(player))
        return Say(player, "Select the boss first.", "W\xC3\xA4hlt zuerst den Boss aus.");
    std::string const entry = std::to_string(boss->GetEntry());
    ReadPlan(store::Get(Key(player), "tactic", entry), plan);
    ApplyTactic(plan, what);
    if (what == "tank here")
    {
        plan.map = player->GetMapId();
        plan.x = player->GetPositionX();
        plan.y = player->GetPositionY();
        plan.z = player->GetPositionZ();
    }
    if (plan.Empty())
        store::Erase(Key(player), "tactic", entry);
    else
    {
        store::Set(Key(player), "tactic", entry, WritePlan(plan));
        s_planners.insert(player->GetGUID());
    }
    player::Say(player, NameOfEntry(player, boss->GetEntry()) + ": " + Describe(player, plan));
}

void AddTacticScripts()
{
    new tortoisebots_ext_legacy_tactics();
    new tortoisebots_ext_legacy_planner();
}
}

#endif
