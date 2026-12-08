#pragma once

// The "Cast" row of bot_events.csv (AiPlayerbot.CastEvents): one row per bot, spell, rank, target kind and combat state
// for each window of AiPlayerbot.CastEventWindowSeconds, carrying the number of casts the core accepted in that window.
// A cast is counted when the core accepts it (Spell::prepare returned SPELL_CAST_OK); a cast that is interrupted later
// still counts, so the number reads "what the bot tried and the core allowed".
//
// Pure counting, no server types, so tools/test_cast_event_policy.cpp builds it on its own. One CastTally lives in each
// PlayerbotAI and is only touched from the world thread, so it holds no lock.

#include <cstddef>
#include <cstdint>
#include <map>
#include <vector>

namespace ai { namespace castevent {

enum class TargetKind : uint8_t
{
    Self,    // the bot itself
    Ally,    // a friendly unit other than the bot (party member, pet, friendly NPC)
    Enemy,   // a unit that is not friendly
    Ground,  // a destination point (Blizzard, Flamestrike, totems placed at a spot)
};

inline char const* TargetKindName(TargetKind kind)
{
    switch (kind)
    {
        case TargetKind::Self: return "self";
        case TargetKind::Ally: return "ally";
        case TargetKind::Enemy: return "enemy";
        case TargetKind::Ground: return "ground";
    }
    return "enemy";
}

struct CastKey
{
    uint32_t spellId = 0;
    uint8_t rank = 0;  // 0: the spell is in no rank chain
    TargetKind target = TargetKind::Enemy;
    bool inCombat = false;

    bool operator<(CastKey const& other) const
    {
        if (spellId != other.spellId)
            return spellId < other.spellId;
        if (rank != other.rank)
            return rank < other.rank;
        if (target != other.target)
            return target < other.target;
        return inCombat < other.inCombat;
    }
};

struct CastRow
{
    CastKey key;
    uint32_t count = 0;
};

// Distinct (spell, rank, target kind, combat) keys one bot may hold in one window. A real bot casts a few dozen
// spells; the cap only bounds memory against a runaway caller. Casts past it are counted in Dropped().
constexpr size_t kMaxKeysPerWindow = 256;

// The talent tree word for a class id (1 warrior ... 11 druid) and tree index 0-2, "?" for anything else. The cached
// "talent spec" value is (class * 3 - 2) + tree, so the tree comes from subtracting that base.
inline char const* SpecWord(uint32_t classId, int32_t tree)
{
    static char const* const kWords[][3] = {
        {"arms", "fury", "protection"},                   // 1 warrior
        {"holy", "protection", "retribution"},            // 2 paladin
        {"beast_mastery", "marksmanship", "survival"},    // 3 hunter
        {"assassination", "combat", "subtlety"},          // 4 rogue
        {"discipline", "holy", "shadow"},                 // 5 priest
        {nullptr, nullptr, nullptr},                      // 6
        {"elemental", "enhancement", "restoration"},      // 7 shaman
        {"arcane", "fire", "frost"},                      // 8 mage
        {"affliction", "demonology", "destruction"},      // 9 warlock
        {nullptr, nullptr, nullptr},                      // 10
        {"balance", "feral", "restoration"},              // 11 druid
    };
    if (classId < 1 || classId > 11 || tree < 0 || tree > 2)
        return "?";
    char const* word = kWords[classId - 1][tree];
    return word ? word : "?";
}

inline char const* SpecWordForSpecValue(uint32_t classId, uint32_t specValue)
{
    return SpecWord(classId, int32_t(specValue) - int32_t(classId * 3 - 2));
}

// Window length as the config states it: 60 seconds when unset or zero, never below 10 (a row per few seconds would
// give back the flood the window exists to prevent) and never above one hour.
inline uint32_t ClampWindowSeconds(int64_t configured)
{
    if (configured <= 0)
        return 60;
    if (configured < 10)
        return 10;
    if (configured > 3600)
        return 3600;
    return uint32_t(configured);
}

class CastTally
{
public:
    // Counts one accepted cast at `nowSec`. When the open window has run for `windowSec`, its rows are appended to
    // `closed` first and the cast opens the next window.
    void Note(CastKey const& key, uint64_t nowSec, uint32_t windowSec, std::vector<CastRow>& closed)
    {
        CloseIfDue(nowSec, windowSec, closed);
        if (counts_.empty())
            windowStart_ = nowSec;
        auto it = counts_.find(key);
        if (it != counts_.end())
            ++it->second;
        else if (counts_.size() < kMaxKeysPerWindow)
            counts_.emplace(key, 1u);
        else
            ++dropped_;
    }

    // Closes the open window when it is due, with no new cast: a bot that stopped casting still reports its last
    // window. One empty check per call when nothing is open.
    void Tick(uint64_t nowSec, uint32_t windowSec, std::vector<CastRow>& closed)
    {
        if (!counts_.empty())
            CloseIfDue(nowSec, windowSec, closed);
    }

    bool Empty() const { return counts_.empty(); }
    size_t Keys() const { return counts_.size(); }
    uint64_t Dropped() const { return dropped_; }

    // Forgets the open window without reporting it (the switch went off, or the bot left).
    void Clear() { counts_.clear(); }

private:
    void CloseIfDue(uint64_t nowSec, uint32_t windowSec, std::vector<CastRow>& closed)
    {
        if (counts_.empty())
            return;
        // A clock that stepped back closes the window as well: a stale start must not hold it open for hours.
        if (nowSec >= windowStart_ && nowSec - windowStart_ < windowSec)
            return;
        closed.reserve(closed.size() + counts_.size());
        for (auto const& entry : counts_)
            closed.push_back(CastRow{entry.first, entry.second});
        counts_.clear();
    }

    std::map<CastKey, uint32_t> counts_;
    uint64_t windowStart_ = 0;
    uint64_t dropped_ = 0;
};

}}  // namespace ai::castevent
