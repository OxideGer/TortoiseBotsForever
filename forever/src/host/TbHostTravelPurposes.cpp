#include "host/TbCoreGlue.h"
#include "host/TbHostTravelPurposes.h"
#include "host/travel/TbClassTrainerSearch.h"
#include "host/travel/TbGatherNodeSearch.h"
#include "host/travel/TbGatherTripPlan.h"
#include "host/travel/TbTrainerTripPlan.h"

#include "playerbot/PlayerbotAI.h"
#include "playerbot/RandomBotFacade.h"
#include "playerbot/TravelMgr.h"
#include "playerbot/policy/rpg/LocalPickPolicy.h"
#include "playerbot/strategy/AiObjectContext.h"
#include "playerbot/strategy/actions/ChooseTravelTargetAction.h"
#include "playerbot/strategy/values/TravelValues.h"
#include "playerbot/strategy/values/TrainerValues.h"
#include "playerbot/policy/town/TownErrandPolicy.h"

#include "Config.h"
#include "CreatureData.h"
#include "GameObjectData.h"
#include "DB2Stores.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "Trainer.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <future>
#include <ctime>
#include <map>
#include <mutex>
#include <set>
#include <unordered_map>
#include <vector>

namespace tbhost
{
namespace travel
{

namespace
{

constexpr uint32_t kTrainerPurpose = 1u << 7;
static_assert(kTrainerPurpose == uint32_t(ai::TravelDestinationPurpose::Trainer), "TravelValues.h: Trainer purpose bit");
static_assert(kGatherMiningPurpose == uint32_t(ai::TravelDestinationPurpose::GatherMining), "TravelValues.h: GatherMining bit");
static_assert(kGatherHerbalismPurpose == uint32_t(ai::TravelDestinationPurpose::GatherHerbalism),
    "TravelValues.h: GatherHerbalism bit");
static_assert(kSkillMining == uint32_t(SKILL_MINING) && kSkillHerbalism == uint32_t(SKILL_HERBALISM), "SharedDefines: node skills");

// The host gathers on arrival only with this key on (TbBotMgr reads the same key for the free gather tick).
bool ProfessionsOn()
{
    return sConfigMgr->GetBoolDefault("TortoiseBots.World.Professions", false);
}

// The gather need's background probe, one slot per bot and purpose. A slot whose search still runs is never dropped
// (a std::async future would wait in its destructor), so the map only grows by the free bots that ever asked.
struct GatherProbeSlot
{
    std::future<ai::PartitionedTravelList> pending;
    time_t answeredAt = 0;
    bool answer = false;
};

std::mutex& GatherProbeLock()
{
    static std::mutex lock;
    return lock;
}

std::map<std::pair<uint64_t, uint32_t>, GatherProbeSlot>& GatherProbeSlots()
{
    static std::map<std::pair<uint64_t, uint32_t>, GatherProbeSlot> slots;
    return slots;
}

std::atomic<uint32_t>& GatherProbesInFlight()
{
    static std::atomic<uint32_t> count{ 0 };
    return count;
}

// Every creature entry with the trainer npc flag and a class trainer (Trainer::Type::None, the type IsTrainerOf reads with
// the class mask) of its own, read once from ObjectMgr: entry -> trainer id.
std::map<uint32_t, uint32_t> const& ClassTrainerEntries()
{
    static std::map<uint32_t, uint32_t> const entries = []()
    {
        std::map<uint32_t, uint32_t> out;
        for (auto const& [entry, info] : ObjectMgr::instance()->GetCreatureTemplates())
        {
            if (!(info.npcflag & UNIT_NPC_FLAG_TRAINER))
                continue;
            uint32_t const trainerId = ObjectMgr::instance()->GetCreatureDefaultTrainer(entry);
            Trainer::Trainer const* trainer = trainerId ? ObjectMgr::instance()->GetTrainer(trainerId) : nullptr;
            if (trainer && trainer->GetType() == Trainer::Type::None)
                out.emplace(entry, trainerId);
        }
        return out;
    }();
    return entries;
}

// The spells of each class's own skill lines (SkillLine category SKILL_CATEGORY_CLASS, the class in its race/class info,
// the SkillLineAbility row's class mask), read once from the DB2 stores: index = class id. The same lines `.tb train`'s
// class pass and the spell chains read (host/TbSpellChains.cpp). Riding, professions and weapon skills are other
// categories, so their trainer rows never count.
std::set<uint32_t> const& ClassLineSpells(uint8_t classId)
{
    static std::vector<std::set<uint32_t>> const byClass = []()
    {
        std::vector<std::set<uint32_t>> out(MAX_CLASSES);
        for (SkillLineEntry const* line : sSkillLineStore)
        {
            if (!line || line->CategoryID != SKILL_CATEGORY_CLASS)
                continue;
            uint32_t lineClasses = 0;
            for (SkillRaceClassInfoEntry const* info : sDB2Manager.GetSkillRaceClassInfo(line->ID))
                lineClasses |= uint32_t(info->ClassMask);
            std::vector<SkillLineAbilityEntry const*> const* abilities = sDB2Manager.GetSkillLineAbilitiesBySkill(line->ID);
            if (!abilities)
                continue;
            for (uint32_t classId = 1; classId < MAX_CLASSES; ++classId)
            {
                uint32_t const classBit = 1u << (classId - 1);
                if (!(lineClasses & classBit))
                    continue;
                for (SkillLineAbilityEntry const* row : *abilities)
                    if (row->Spell > 0 && (!row->ClassMask || (uint32_t(row->ClassMask) & classBit)))
                        out[classId].insert(uint32_t(row->Spell));
            }
        }
        return out;
    }();
    static std::set<uint32_t> const none;
    return classId < byClass.size() ? byClass[classId] : none;
}

// The spell a trainer row gives: the row's spell itself, or for a learn-spell row the spell its effect teaches.
uint32_t TaughtSpell(uint32_t rowSpellId)
{
    if (SpellInfo const* si = sSpellMgr->GetSpellInfo(rowSpellId, DIFFICULTY_NONE))
        for (SpellEffectInfo const& effect : si->GetEffects())
            if (effect.Effect == SPELL_EFFECT_LEARN_SPELL && effect.TriggerSpell)
                return effect.TriggerSpell;
    return rowSpellId;
}

// One trainer row that teaches a spell of the class's own skill lines, with what the per-bot check needs. Static data.
struct ClassRow
{
    uint32_t entry = 0;
    uint32_t spellId = 0;
    uint32_t taught = 0;
    uint32_t cost = 0;
    uint8_t reqLevel = 0;
    uint32_t reqSkillLine = 0;
    uint32_t reqSkillRank = 0;
    std::array<uint32_t, 3> reqAbility = {};
};

struct ClassTable
{
    std::vector<ClassRow> rows;          // own-class-line rows of every trainer (npc flag + Trainer::Type::None, class mask)
    std::vector<uint32_t> requiredSkills; // the distinct ReqSkillLine values of those rows (the cache key reads them)
};

// Built once, for every class: the walk over every trainer and row, the class-line test and the learn-spell lookup are
// paid here and never again per bot (review of 1da79fe7b: the per-tick scan of every trainer row, riding and profession
// trainers included, with a spell lookup per row).
ClassTable const& ClassRows(uint8_t classId)
{
    static std::vector<ClassTable> const byClass = []()
    {
        std::vector<ClassTable> out(MAX_CLASSES);
        for (uint32_t classId = 1; classId < MAX_CLASSES; ++classId)
        {
            std::set<uint32_t> const& classSpells = ClassLineSpells(uint8_t(classId));
            if (classSpells.empty())
                continue;
            uint32_t const classBit = 1u << (classId - 1);
            std::set<uint32_t> skills;
            for (auto const& [entry, trainerId] : ClassTrainerEntries())
            {
                Trainer::Trainer const* trainer = ObjectMgr::instance()->GetTrainer(trainerId);
                if (!trainer || !(trainer->GetClassMask() & classBit))
                    continue;
                for (Trainer::Spell const& spell : trainer->GetSpells())
                {
                    uint32_t const taught = TaughtSpell(spell.SpellId);
                    if (!classSpells.count(spell.SpellId) && !classSpells.count(taught))
                        continue;   // riding, profession and weapon rows: not this class's lines
                    ClassRow row;
                    row.entry = entry;
                    row.spellId = spell.SpellId;
                    row.taught = taught;
                    row.cost = spell.MoneyCost;
                    row.reqLevel = spell.ReqLevel;
                    row.reqSkillLine = spell.ReqSkillLine;
                    row.reqSkillRank = spell.ReqSkillRank;
                    for (std::size_t i = 0; i < row.reqAbility.size() && i < spell.ReqAbility.size(); ++i)
                        row.reqAbility[i] = spell.ReqAbility[i];
                    if (row.reqSkillLine)
                        skills.insert(row.reqSkillLine);
                    out[classId].rows.push_back(row);
                }
            }
            out[classId].requiredSkills.assign(skills.begin(), skills.end());
        }
        return out;
    }();
    static ClassTable const none;
    return classId < byClass.size() ? byClass[classId] : none;
}

// One own-class row as the pure rule reads it (TbTrainerTripPlan.h): its price and whether the bot can learn it now (the
// same checks as town::CanTeachTrainerSpell, the price left out). ownClassLine holds by construction of ClassRows.
TrainerRowFacts ReadRow(Player const* bot, ClassRow const& spell)
{
    TrainerRowFacts row;
    row.cost = spell.cost;
    row.ownClassLine = true;
    bool prereqsOk = !spell.reqSkillLine || bot->GetSkillValue(spell.reqSkillLine) >= spell.reqSkillRank;
    for (uint32_t req : spell.reqAbility)
        if (req && !bot->HasSpell(req))
            prereqsOk = false;
    bool const known = bot->HasSpell(spell.spellId) || bot->HasSpell(spell.taught);
    row.learnableNow = ai::TrainerRankDueAndAffordable(known, bot->GetLevel(), spell.reqLevel,
        bot->IsSpellFitByClassAndRace(spell.spellId), prereqsOk, spell.cost, 0.0f, 0);
    return row;
}

TrainerStateKey KeyOf(Player const* bot, ClassTable const& table)
{
    TrainerStateKey key;
    key.level = bot->GetLevel();
    key.knownSpells = uint32_t(bot->GetSpellMap().size());
    for (uint32_t skill : table.requiredSkills)
        key.requiredSkills = key.requiredSkills * 1000003u + bot->GetSkillValue(skill);
    return key;
}

// The learnable own-class rows of one bot, cached on TrainerStateKey (level, known spells, the required skills): the
// Turtle side kept the same answer behind TrainerStateSignature. A fully trained bot, the common steady state, pays one
// key read per ask. Bot AI can run on map update threads, so the table is behind a mutex.
struct BotLearnable
{
    TrainerStateKey key;
    std::vector<ClassRow const*> rows;
};

std::mutex& CacheLock()
{
    static std::mutex lock;
    return lock;
}

std::unordered_map<uint64_t, BotLearnable>& Cache()
{
    static std::unordered_map<uint64_t, BotLearnable> cache;
    return cache;
}

std::vector<ClassRow const*> LearnableRows(Player const* bot)
{
    if (!bot)
        return {};
    ClassTable const& table = ClassRows(bot->GetClass());
    if (table.rows.empty())
        return {};
    TrainerStateKey const now = KeyOf(bot, table);
    std::lock_guard<std::mutex> guard(CacheLock());
    auto found = Cache().find(bot->GetGUID().GetCounter());
    bool const cached = found != Cache().end();
    if (!TrainerStateStale(cached, cached ? found->second.key : TrainerStateKey(), now))
        return found->second.rows;
    BotLearnable fresh;
    fresh.key = now;
    for (ClassRow const& row : table.rows)
        if (RowCountsForClassTrip(ReadRow(bot, row)))
            fresh.rows.push_back(&row);
    std::vector<ClassRow const*> rows = fresh.rows;
    Cache()[bot->GetGUID().GetCounter()] = std::move(fresh);
    return rows;
}

// Calls `visit(row)` for every own-class row this bot can learn now. The need, the chooser's trainer list and its search
// range all read this one list, so they cannot disagree.
template <class Visit>
void ForEachLearnableClassSpell(Player const* bot, Visit&& visit)
{
    for (ClassRow const* row : LearnableRows(bot))
        visit(*row);
}

} // namespace

uint32_t CreaturePurposes(CreatureTemplate const& info)
{
    if (!(info.npcflag & UNIT_NPC_FLAG_TRAINER))
        return 0;
    uint32_t const trainerId = ObjectMgr::instance()->GetCreatureDefaultTrainer(info.Entry);
    return trainerId && ObjectMgr::instance()->GetTrainer(trainerId) ? kTrainerPurpose : 0;
}

uint32_t GameObjectPurposes(GameObjectTemplate const& info)
{
    // Off by default: without the host's gather errand the trip would end at a node nobody can loot, and the guild-order
    // farm search (GetOrderZonePartitions) reads these destinations too. The map is built once at boot.
    static bool const on = ProfessionsOn();
    if (!on || info.type != GAMEOBJECT_TYPE_CHEST)
        return 0;
    // The lock as the host errand reads it (TbHostProfession BuildGoNodeFacts): the first skill key names the skill.
    LockEntry const* lock = sLockStore.LookupEntry(info.GetLockId());
    if (!lock)
        return 0;
    for (uint32 i = 0; i < MAX_LOCK_CASE; ++i)
        if (lock->Type[i] == LOCK_KEY_SKILL)
            return GatherPurposeForLockSkill(uint32_t(SkillByLockType(LockType(lock->Index[i]))));
    return 0;
}

std::vector<int32_t> AvailableClassTrainers(Player const* bot, uint32_t spendable)
{
    std::set<int32_t> entries;
    ForEachLearnableClassSpell(bot, [&](ClassRow const& row)
    {
        if (RankFitsPurse(row.cost, spendable))
            entries.insert(int32_t(row.entry));
    });
    return std::vector<int32_t>(entries.begin(), entries.end());
}

uint32_t LearnableClassSpells(Player const* bot)
{
    std::set<uint32_t> spells;
    ForEachLearnableClassSpell(bot, [&](ClassRow const& row) { spells.insert(row.spellId); });
    return uint32_t(spells.size());
}

ai::PartitionedTravelList ClassTrainerSearch(ai::WorldPosition const& center, ai::PlayerTravelInfo const& info,
    std::vector<int32> const& entries, float window)
{
    return sTravelMgr.GetPartitions(center, ai::travelPartitions, info, kTrainerPurpose, entries, false, window);
}

float GatherRequestWindow(bool masterless)
{
    return masterless ? kGatherRequestWindowYd : 10000.0f;
}

ai::PartitionedTravelList GatherNodeSearch(ai::WorldPosition const& center, ai::PlayerTravelInfo const& info,
    uint32 purpose, float window)
{
    ai::PartitionedTravelList found = sTravelMgr.GetPartitions(center, ai::travelPartitions, info, purpose, {}, true, window);

    // GetPartitions keeps one point per destination (the nearest valid spawn of the template). Add the next nearest spawns
    // of the same node that pass the same gates (the window, the bot's map, IsLocationLevelValid for this purpose), so a
    // spawn the pick refuses does not hide the others (TbGatherTripPlan.h, kGatherSpawnsPerEntry).
    for (auto& [partition, points] : found)
    {
        std::size_t const chosen = points.size();
        for (std::size_t i = 0; i < chosen; ++i)
        {
            ai::TravelDestination* node = std::get<0>(points[i]);
            ai::WorldPosition const* picked = std::get<1>(points[i]);
            if (!node)
                continue;
            std::vector<std::pair<float, ai::WorldPosition*>> more;
            for (ai::WorldPosition* spawn : node->GetPoints())
            {
                if (!spawn || spawn == picked || spawn->GetMapId() != center.GetMapId())
                    continue;
                float const distance = spawn->distance(center);
                if (window > 0.0f && distance > window)
                    continue;
                if (!ai::TravelMgr::IsLocationLevelValid(*spawn, info, purpose))
                    continue;
                more.emplace_back(distance, spawn);
            }
            std::size_t const extra = ExtraSpawnCount(more.size());
            std::partial_sort(more.begin(), more.begin() + extra, more.end(),
                [](auto const& a, auto const& b) { return a.first < b.first; });
            for (std::size_t k = 0; k < extra; ++k)
                points.emplace_back(node, more[k].second, more[k].first);
        }
    }
    return found;
}

bool PurposeNeeded(PlayerbotAI* ai, Player* bot, uint32_t purpose)
{
    if (!ai || !bot || !GatherSkillForPurpose(purpose))
        return false;

    GatherTripFacts facts;
    facts.purpose = purpose;
    facts.freeBot = sRandomBotFacade.IsFreeBot(bot);
    facts.realPlayerMaster = ai->HasRealPlayerMaster();
    facts.level = bot->GetLevel();
    if (!facts.freeBot || facts.realPlayerMaster || facts.level < kGatherTripMinLevel)
        return false;
    facts.professionsOn = ProfessionsOn();
    uint16 const skill = uint16(GatherSkillForPurpose(purpose));
    facts.hasSkill = bot->HasSkill(skill);
    facts.skill = bot->GetSkillValue(skill);
    facts.skillCap = std::min<uint32_t>(bot->GetMaxSkillValue(skill), bot->GetMaxSkillValueForLevel());
    if (!GatherTripWorthProbing(facts))
        return false;

    // Reach, as the Turtle need asked (activeNodeProbe), through the chooser's own search (GatherNodeSearch: the same
    // window, partitions and area rules) and the pick's own-memory gates (GatherProbePointAccepted). The search never runs
    // on this thread (NextProbeStep): it is started in the background under kGatherProbeBudget, and its points are
    // judged here on a later ask, when it is done. Until then the bot keeps its last answer (none yet: no trip).
    float const window = GatherRequestWindow(facts.freeBot && !facts.realPlayerMaster);
    std::pair<uint64_t, uint32_t> const key{ bot->GetGUID().GetCounter(), purpose };
    time_t const now = time(nullptr);
    std::unique_lock<std::mutex> guard(GatherProbeLock());
    GatherProbeSlot& slot = GatherProbeSlots()[key];
    bool const pending = slot.pending.valid();
    bool const done = pending && slot.pending.wait_for(std::chrono::seconds(0)) == std::future_status::ready;
    switch (NextProbeStep(slot.answeredAt != 0, (long long)(now - slot.answeredAt), pending, done,
        GatherProbesInFlight().load()))
    {
        case ProbeStep::Collect:
        {
            ai::PartitionedTravelList const found = slot.pending.get();
            guard.unlock();
            ai::PlayerTravelInfo const info(bot);
            uint32 const nowMs = WorldTimer::getMSTime();
            std::vector<ProbePoint> verdicts;
            for (auto const& [partition, points] : found)
                for (ai::TravelPoint const& point : points)
                {
                    ai::TravelDestination* node = std::get<0>(point);
                    ai::WorldPosition const* position = std::get<1>(point);
                    if (!node || !position)
                        continue;
                    ProbePoint v;
                    v.active = node->IsActive(bot, info);
                    v.emptySpotRemembered = ai->IsEmptyGatherSpot(position->GetMapId(), position->getX(), position->getY(), nowMs);
                    v.errandParked = ai->IsErrandParked(purpose, node->GetEntry(), nowMs);
                    verdicts.push_back(v);
                }
            bool const answer = AnyProbePointAccepted(verdicts);
            guard.lock();
            slot.answer = answer;
            slot.answeredAt = now;
            facts.nodeInReach = answer;
            break;
        }
        case ProbeStep::Launch:
        {
            GatherProbesInFlight().fetch_add(1);
            try
            {
                slot.pending = std::async(std::launch::async,
                    [info = ai::PlayerTravelInfo(bot), center = ai::WorldPosition(bot), purpose, window]()
                    {
                        struct Done { ~Done() { GatherProbesInFlight().fetch_sub(1); } } done;
                        return GatherNodeSearch(center, info, purpose, window);
                    });
            }
            catch (std::exception const&)
            {
                GatherProbesInFlight().fetch_sub(1);   // no thread: ask again on a later tick
            }
            facts.nodeInReach = slot.answer;
            break;
        }
        case ProbeStep::UseAnswer:
        case ProbeStep::Defer:
            facts.nodeInReach = slot.answer;
            break;
    }
    guard.unlock();
    return GatherTripNeeded(facts);
}

bool NamedPurposeNeeded(PlayerbotAI* ai, Player* bot, std::string const& qualifier, ai::TravelProbeCache& reachProbe)
{
    if (qualifier != "trainer class" || !ai || !bot)
        return false;

    TrainerTripFacts facts;
    facts.freeBot = sRandomBotFacade.IsFreeBot(bot);
    facts.realPlayerMaster = ai->HasRealPlayerMaster();

    // The park TrainerAction sets after a visit that taught nothing or could not pay (10 minutes, or until a level-up).
    if (ai::AiObjectContext* context = ai->GetAiObjectContext())
        if (ai::Value<time_t>* park = context->GetValue<time_t>("manual time", "no travel purpose until::" + qualifier))
            facts.parked = park->Get() > time(nullptr);

    if (!facts.freeBot || facts.realPlayerMaster || facts.parked)
        return false;

    // The cheapest learnable rank against the money the visit may spend (TrainerAction::Learn checks the same
    // TrainerSpendableMoney, `free money for::spells`), not the whole purse.
    ForEachLearnableClassSpell(bot, [&](ClassRow const& row) { FoldTrainerRow(facts, ReadRow(bot, row)); });
    facts.spendable = ai::TrainerSpendableMoney(ai, TRAINER_TYPE_CLASS);
    if (!TrainerTripWorthProbing(facts))
        return false;

    // Reach, as the Turtle need asked (activeTrainerProbe): an active trainer of the payable ones that the chooser's own
    // search (ClassTrainerSearch: the same window, partitions and IsLocationLevelValid area rule) returns from here.
    // Without it a bot far from its trainers, or near one in an area rated above its level (a capital at 10, a starter
    // zone at 6-8 for a level 5-9 bot), asked, found nothing and parked a minute, every minute. Kept for
    // TravelProbeCache::kTtlSec.
    std::vector<int32_t> const entries = AvailableClassTrainers(bot, facts.spendable);
    float const window = ai::ClassTrainerRequestMaxDistance(facts.freeBot && !facts.realPlayerMaster, bot->GetLevel(),
        LearnableClassSpells(bot), 10000.0f);
    facts.trainerInReach = !entries.empty() && reachProbe.Get([&]()
    {
        ai::PlayerTravelInfo const info(bot);
        ai::PartitionedTravelList const found = ClassTrainerSearch(ai::WorldPosition(bot), info,
            std::vector<int32>(entries.begin(), entries.end()), window);
        for (auto const& [partition, points] : found)
            for (ai::TravelPoint const& point : points)
                if (ai::TravelDestination* trainer = std::get<0>(point); trainer && trainer->IsActive(bot, info))
                    return true;
        return false;
    });
    return TrainerTripNeeded(facts);
}

} // namespace travel
} // namespace tbhost
