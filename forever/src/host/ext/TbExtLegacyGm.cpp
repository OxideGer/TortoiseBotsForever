// The GameMaster page of the older panels: what the fleet is doing, in short lines, and the orders for all world bots.
#include "host/ext/TbExt.h"

#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1

#include "host/ext/TbExtLegacy.h"

#include "host/TbAutoTrain.h"
#include "host/TbH3.h"
#include "host/TbH4.h"
#include "host/player/TbPlayerCmd.h"
#include "host/pool/TbPoolScheduler.h"

#include "TbBotMgr.h"

#include "DB2Stores.h"
#include "GameTime.h"
#include "Group.h"
#include "Map.h"
#include "ObjectAccessor.h"
#include "Player.h"
#include "RBAC.h"
#include "ScriptMgr.h"
#include "StringFormat.h"
#include "UpdateTime.h"
#include "WorldSession.h"

#include <algorithm>
#include <map>

namespace TortoiseBots::ext::legacy
{
namespace
{
constexpr std::size_t kPage = 30;
constexpr std::size_t kMoved = 5;          // bots a summon moves per tick
constexpr time_t kLongDead = 600;

struct Summon
{
    ObjectGuid to;
    std::vector<ObjectGuid> bots;
    uint32 moved = 0, refused = 0;
};
Summon s_summon;

template <class... Args>
void Line(Player* player, Trinity::FormatString<Args...> format, Args&&... args)
{
    player::Say(player, "TortoiseBots: " + Trinity::StringFormat(format, std::forward<Args>(args)...));
}

std::vector<Player*> LiveBots()
{
    std::vector<Player*> out;
    for (ObjectGuid const& guid : BotMgr::Instance().BotGuids())
        if (Player* bot = BotMgr::Instance().FindBot(guid))
            out.push_back(bot);
    std::sort(out.begin(), out.end(), [](Player* a, Player* b) { return a->GetName() < b->GetName(); });
    return out;
}

void Activity(Player* player, std::vector<Player*> const& bots)
{
    uint32 fighting = 0, dead = 0, flying = 0, resting = 0, moving = 0, standing = 0, dungeon = 0, battle = 0, grouped = 0;
    for (Player* bot : bots)
    {
        grouped += bot->GetGroup() ? 1 : 0;
        battle += bot->InBattleground() ? 1 : 0;
        dungeon += bot->GetMap()->IsDungeon() ? 1 : 0;
        if (!bot->IsAlive())
            ++dead;
        else if (bot->IsInCombat())
            ++fighting;
        else if (bot->IsInFlight())
            ++flying;
        else if (bot->IsSitState())
            ++resting;
        else if (bot->isMoving())
            ++moving;
        else
            ++standing;
    }
    Line(player, "{} bots: {} fighting, {} moving, {} standing, {} resting, {} on a flight, {} dead.", bots.size(), fighting, moving, standing,
        resting, flying, dead);
    Line(player, "{} in a group, {} in a dungeon or raid, {} in a battleground.", grouped, dungeon, battle);
}

void Count(Player* player)
{
    BotMgr::FleetCounts const counts = BotMgr::Instance().GetFleetCounts();
    Line(player, "{} bots logged in: {} of the world, {} owned by players, {} following somebody.", counts.bots, counts.pool, counts.owned,
        counts.mastered);
}

void Levels(Player* player, std::vector<Player*> const& bots)
{
    std::map<uint32, uint32> bands;
    for (Player* bot : bots)
        ++bands[bot->GetLevel() >= 60 ? 60u : std::max<uint32>(1, uint32(bot->GetLevel()) / 10 * 10)];
    for (auto const& [from, number] : bands)
        if (from == 60)
            Line(player, "level 60: {}", number);
        else
            Line(player, "level {}-{}: {}", from, from == 1 ? 9 : from + 9, number);
}

void Maps(Player* player, std::vector<Player*> const& bots)
{
    std::map<uint32, uint32> maps;
    for (Player* bot : bots)
        ++maps[bot->GetMapId()];
    for (auto const& [id, number] : maps)
    {
        MapEntry const* entry = sMapStore.LookupEntry(id);
        Line(player, "{} ({}): {}", entry ? entry->MapName[player->GetSession()->GetSessionDbcLocale()] : "?", id, number);
    }
}

// Bots that need a look: dead for long, or so far down that only a rescue brought them back this session.
uint32 Stuck(Player* player, std::vector<Player*> const& bots, bool list)
{
    time_t const now = GameTime::GetGameTime();
    uint32 found = 0;
    for (Player* bot : bots)
    {
        BotMgr::LifeInfo const life = BotMgr::Instance().GetLifeInfo(bot->GetGUID());
        bool const dead = !bot->IsAlive() && life.diedAt && now - life.diedAt >= kLongDead;
        bool const rescued = life.rescues >= 3;
        if (!dead && !rescued)
            continue;
        if (list && ++found <= kPage)
            Line(player, "{}, level {}, map {}: {}", bot->GetName(), uint32(bot->GetLevel()), bot->GetMapId(),
                dead ? Trinity::StringFormat("dead for {} minutes", (now - life.diedAt) / MINUTE)
                     : Trinity::StringFormat("rescued {} times", life.rescues));
        else if (!list)
            ++found;
    }
    if (list)
        Line(player, "{} stuck bots.", found);
    return found;
}

void Health(Player* player, std::vector<Player*> const& bots, bool whole)
{
    BotMgr::FleetCounts const counts = BotMgr::Instance().GetFleetCounts();
    Line(player, "{} bots logged in, {} with a running engine, {} stuck. Last world update: {} ms.", counts.bots, counts.engines,
        Stuck(player, bots, false), sWorldUpdateTime.GetLastUpdateTime());
    if (!whole)
        return;
    Activity(player, bots);
    for (std::string const& line : pool::PoolScheduler::Status())
        player::Say(player, "TortoiseBots: " + line);
}

void List(Player* player, std::vector<Player*> const& bots, std::string_view args)
{
    uint32 page = 0;
    if (!args.empty() && !Number(args, 10, page))
        page = 0;
    std::size_t const pages = std::max<std::size_t>(1, (bots.size() + kPage - 1) / kPage);
    page = std::min<uint32>(page, uint32(pages - 1));
    Line(player, "bots {}-{} of {} (page {} of {}):", bots.empty() ? 0 : page * kPage + 1, std::min(bots.size(), (page + 1) * kPage),
        bots.size(), page + 1, pages);
    for (std::size_t i = page * kPage; i < std::min(bots.size(), (page + 1) * kPage); ++i)
        player::Say(player, Trinity::StringFormat("{}, level {}, map {}", bots[i]->GetName(), uint32(bots[i]->GetLevel()), bots[i]->GetMapId()));
}

// A world bot nobody plays with, free to be moved or changed.
bool Idle(Player* bot)
{
    return BotMgr::Instance().IsFreePoolBot(bot->GetGUID()) && !bot->GetGroup() && !bot->InBattleground() && !bot->GetMap()->IsDungeon() &&
        bot->IsAlive() && !bot->IsInCombat() && !bot->IsInFlight() && !bot->IsBeingTeleported();
}

void SummonAll(Player* player, std::vector<Player*> const& bots)
{
    if (player->GetMap()->IsDungeon() || player->InBattleground() || player->IsInFlight())
    {
        Line(player, "not here: stand in the open world for that.");
        return;
    }
    s_summon = Summon{};
    s_summon.to = player->GetGUID();
    for (Player* bot : bots)
        if (Idle(bot))
            s_summon.bots.push_back(bot->GetGUID());
    Line(player, "{} of {} bots are on their way to you; the others fight, are dead or belong to a group.", s_summon.bots.size(), bots.size());
}

void LevelAll(Player* player, std::vector<Player*> const& bots, std::string_view args)
{
    uint32 level = 0;
    if (!Number(args, 10, level) || level < 1 || level > 60)
    {
        Line(player, "the level must be 1 to 60.");
        return;
    }
    uint32 done = 0;
    for (Player* bot : bots)
    {
        if (!Idle(bot) || bot->GetLevel() == level)
            continue;
        bot->GiveLevel(uint8(level));
        bot->InitTalentForLevel();
        bot->SetXP(0);
        tbhost::autotrain::Tally tally;
        tbhost::autotrain::TeachClassSpells(bot, tally);
        ++done;
    }
    Line(player, "{} of {} bots are now level {}; bots in a fight or a group stayed as they were.", done, bots.size(), level);
}

void MoveSome()
{
    if (s_summon.bots.empty())
        return;
    Player* to = ObjectAccessor::FindConnectedPlayer(s_summon.to);
    if (!to || !to->IsInWorld())
    {
        s_summon.bots.clear();
        return;
    }
    for (std::size_t i = 0; i < kMoved && !s_summon.bots.empty(); ++i)
    {
        Player* bot = BotMgr::Instance().FindBot(s_summon.bots.back());
        s_summon.bots.pop_back();
        h3::Rec rec("tele");
        if (bot && Idle(bot) && h4::TeleportBotNextTo(bot, to, false, rec))
            ++s_summon.moved;
        else
            ++s_summon.refused;
    }
    if (s_summon.bots.empty())
        Line(to, "{} bots summoned, {} could not come.", s_summon.moved, s_summon.refused);
}

class tortoisebots_ext_legacy_gm : public WorldScript
{
public:
    tortoisebots_ext_legacy_gm() : WorldScript("tortoisebots_ext_legacy_gm") { }

    void OnUpdate(uint32 /*diff*/) override { MoveSome(); }
};
}

void HandleGmWord(Player* player, std::string_view word, std::string_view args)
{
    std::vector<Player*> const bots = LiveBots();
    if (word == "activity")
        Activity(player, bots);
    else if (word == "health" || word == "fleethealth")
        Health(player, bots, word == "fleethealth");
    else if (word == "count")
        Count(player);
    else if (word == "levels")
        Levels(player, bots);
    else if (word == "maps")
        Maps(player, bots);
    else if (word == "stuck")
        Stuck(player, bots, true);
    else if (word == "list")
        List(player, bots, args);
    else if (word == "summonall")
        SummonAll(player, bots);
    else if (word == "levelall")
        LevelAll(player, bots, args);
}

void HandlePopulation(Player* player, std::string_view args)
{
    if (!player->GetSession()->HasPermission(rbac::RBAC_PERM_COMMAND_GM))
    {
        player::Refuse(player, "population", "not-allowed", "only a GameMaster sets the number of world bots");
        return;
    }
    std::string word(args);
    if (word.empty())
    {
        for (std::string const& line : pool::PoolScheduler::Status())
            player::Say(player, "TortoiseBots: " + line);
        return;
    }
    // The pool knows low, high and a number; in between lies the configured target.
    if (word == "off")
        word = "0";
    else if (word == "medium")
        word = std::to_string(pool::PoolScheduler::StartupTargetOnline());
    player::Say(player, "TortoiseBots: " + pool::PoolScheduler::SetPopulation(word).message);
}

void AddGmScripts()
{
    new tortoisebots_ext_legacy_gm();
}
}

#endif
