#include "host/TbHostGuildOrderSkin.h"
#include "host/TbHostGuildOrders.h"

#include "playerbot/GuildOrderSources.h"

#include "DatabaseEnv.h"
#include "host/TbSqlNames.h"
#include "CreatureData.h"
#include "Log.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "SharedDefines.h"

#include "runtime/GuildOrderContract.h"
#include "runtime/GuildOrderSourcesPolicy.h"

#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace tbhost
{
namespace guild_order_skin
{

namespace
{

struct LootRow
{
    std::uint32_t itemId = 0;
    float chance = 0.0f;
    std::uint8_t group = 0;
    bool reference = false;
};

using LootRows = std::unordered_map<std::uint32_t, std::vector<LootRow>>;

struct SkinSourceState
{
    std::mutex mutex;
    bool loaded = false;
    // Item the skin loot can yield -> the creature entries whose corpse may yield it, with the
    // Skinning skill their level asks for.
    std::unordered_map<std::uint32_t, std::vector<SkinSource>> byItem;
};

SkinSourceState& SourceState()
{
    static SkinSourceState state;
    return state;
}

void LoadLootRows(char const* tableName, LootRows& out)
{
    std::string const sql = std::string("SELECT `Entry`, `ItemType`, `Item`, `Chance`, `QuestRequired`, `GroupId` FROM `") +
        tableName + "`";
    bool schemaMissing = false;
    QueryResult result = TbSqlNames::Query(sql.c_str(), &schemaMissing);
    if (schemaMissing || !result)
        return;

    do
    {
        Field* fields = result->Fetch();
        std::uint32_t const lootId = fields[0].GetUInt32();
        std::uint32_t const itemType = fields[1].GetUInt32();
        std::uint32_t const itemId = fields[2].GetUInt32();
        if (!lootId || !itemId || fields[4].GetBool() || itemType > 1)
            continue;
        LootRow row;
        row.itemId = itemId;
        row.chance = fields[3].GetFloat();
        row.group = fields[5].GetUInt8();
        row.reference = itemType == 1;
        out[lootId].push_back(row);
    } while (result->NextRow());
}

// Every item of one loot id with its chance percent, references followed one level deep (the
// world resolves a single indirection). Rows in a group share the group's budget; an explicit
// chance is its own, a zero chance is the even split of the group.
void CollectChances(LootRows const& rows, LootRows const& references, std::uint32_t lootId,
    float multiplier, int depth, std::unordered_map<std::uint32_t, float>& out)
{
    if (!lootId || depth <= 0 || multiplier <= 0.0f)
        return;
    auto const found = rows.find(lootId);
    if (found == rows.end())
        return;

    std::unordered_map<std::uint8_t, std::uint32_t> groupSizes;
    for (LootRow const& row : found->second)
        if (row.group)
            ++groupSizes[row.group];

    for (LootRow const& row : found->second)
    {
        float gate = row.chance;
        if (gate <= 0.0f && row.group)
        {
            std::uint32_t const size = groupSizes[row.group];
            gate = size ? 100.0f / float(size) : 0.0f;
        }
        if (gate <= 0.0f)
            continue;
        float const chance = (gate >= 100.0f ? 100.0f : gate) * multiplier;
        if (row.reference)
        {
            CollectChances(references, references, row.itemId, chance / 100.0f, depth - 1, out);
            continue;
        }
        auto const known = out.find(row.itemId);
        if (known == out.end() || chance > known->second)
            out[row.itemId] = chance;
    }
}

} // namespace

void LoadSkinSources()
{
    {
        SkinSourceState& state = SourceState();
        std::lock_guard<std::mutex> lock(state.mutex);
        if (state.loaded)
            return;
    }

    LootRows skinLoot;
    LootRows references;
    LoadLootRows("skinning_loot_template", skinLoot);
    LoadLootRows("reference_loot_template", references);

    std::unordered_map<std::uint32_t, std::vector<SkinSource>> byItem;
    std::unordered_set<std::uint32_t> entries;
    if (QueryResult result = TbSqlNames::Query("SELECT `Entry`, `SkinLootID` FROM `creature_template_difficulty` WHERE `DifficultyID` = 0 AND `SkinLootID` <> 0"))
    {
        do
        {
            Field* fields = result->Fetch();
            std::uint32_t const entry = fields[0].GetUInt32();
            std::uint32_t const lootId = fields[1].GetUInt32();
            std::unordered_map<std::uint32_t, float> chances;
            CollectChances(skinLoot, references, lootId, 1.0f, 3, chances);
            if (chances.empty())
                continue;

            CreatureTemplate const* info = sObjectMgr->GetCreatureTemplate(entry);
            if (!info || TortoiseBots::GuildOrders::CreatureRankExcludedFromSoloFarm(std::uint32_t(info->Classification)))
                continue;

            // ForeverCore keeps no per-template level (Turtle level_max); the vanilla levels are
            // the creature_classic_level pair the travel planner also reads. No row = no planned
            // source, so the gate does not promise a mob the plan cannot use.
            std::pair<std::uint8_t, std::uint8_t> const* level = sObjectMgr->GetCreatureClassicLevel(entry);
            if (!level || !level->second)
                continue;
            std::uint32_t const reqSkill = TortoiseBots::GuildOrders::SkinningSkillForMobLevel(level->second);
            for (auto const& [itemId, chance] : chances)
                byItem[itemId].push_back(SkinSource{ entry, reqSkill, level->second, chance });
            entries.insert(entry);
        } while (result->NextRow());
    }

    SkinSourceState& state = SourceState();
    std::lock_guard<std::mutex> lock(state.mutex);
    state.byItem = std::move(byItem);
    state.loaded = true;
    TC_LOG_INFO("tortoisebots", "[W7] skin sources: {} items, {} creature entries",
        std::uint32_t(state.byItem.size()), std::uint32_t(entries.size()));
}

std::unordered_map<std::uint32_t, std::vector<SkinSource>> SkinSourcesSnapshot()
{
    SkinSourceState& state = SourceState();
    std::lock_guard<std::mutex> lock(state.mutex);
    return state.byItem;
}

bool SkinMobFor(Player* bot, std::uint32_t creatureEntry)
{
    if (!bot || !creatureEntry)
        return false;
    if (!bot->HasSkill(SKILL_SKINNING))
        return false;

    std::optional<TortoiseBots::GuildOrders::OrderRecord> const record =
        tbhost::guild_orders::FindOrder(std::uint32_t(bot->GetGUID().GetCounter()));
    if (!record || record->type != TortoiseBots::GuildOrders::OrderType::Farm ||
        record->state != TortoiseBots::GuildOrders::OrderState::Working || !record->itemId)
        return false;

    std::uint32_t const skill = bot->GetSkillValue(SKILL_SKINNING);
    SkinSourceState& state = SourceState();
    std::lock_guard<std::mutex> lock(state.mutex);
    auto const sources = state.byItem.find(record->itemId);
    if (sources == state.byItem.end())
        return false;
    for (SkinSource const& source : sources->second)
        if (source.entry == creatureEntry && skill >= source.reqSkill)
            return true;
    return false;
}

} // namespace guild_order_skin
} // namespace tbhost

namespace ai
{
bool GuildOrderSkinMobFor(Player* bot, uint32_t creatureEntry)
{
    return tbhost::guild_order_skin::SkinMobFor(bot, creatureEntry);
}
} // namespace ai
