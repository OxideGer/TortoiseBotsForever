#pragma once

// The run-level interrupt rotation: which of the party's kickers takes a
// must-interrupt cast, and when the designated backup may step in.
//
// The pick rules themselves stay in InterruptTargetPolicy.h (the single-target
// tier the class rows already use). This file adds the two things a party
// needs on top of it: a stable rank order of the kickers for one fight, and the
// short delay after which rank 1 covers a cast rank 0 did not stop.
//
// No core includes, so the rules and the registry are testable on their own
// (tools/test_interrupt_rotation_policy.cpp). The registry holds only guids,
// clocks and ranks: the callers translate the world into InterruptKicker
// inputs, and the bots of one process share the table (like BuffClaimRegistry).

#include "InterruptTargetPolicy.h"

#include <algorithm>
#include <cstdint>
#include <map>
#include <mutex>
#include <vector>

namespace ai
{
    // The rotation's tiers, lower wins. The rejected tier is shared with the
    // pre-rotation rule in InterruptTargetPolicy.h.
    constexpr int kInterruptTargetListed = 0;
    constexpr int kInterruptTargetPriority = 1;
    constexpr int kInterruptTargetPlain = 2;

    // With AiPlayerbot.DungeonRunInterruptOrder on, a cast the plan (or a hand
    // row) lists as must-interrupt outranks everything; the old priority cast
    // follows it, a plain damage cast comes last.
    inline int InterruptTargetTierOrdered(bool priorityCast, bool listedCast, bool claimedByOther, bool offLimits)
    {
        if (offLimits || claimedByOther)
            return kInterruptTargetRejected;
        if (listedCast)
            return kInterruptTargetListed;
        return priorityCast ? kInterruptTargetPriority : kInterruptTargetPlain;
    }

    // The tier the pick actually uses: with the key off the pre-rotation rule
    // is returned untouched, so a listed cast changes nothing until the owner
    // turns the rotation on.
    inline int InterruptTargetTierFor(bool orderOn, bool priorityCast, bool listedCast, bool claimedByOther,
        bool offLimits)
    {
        return orderOn ? InterruptTargetTierOrdered(priorityCast, listedCast, claimedByOther, offLimits)
                       : InterruptTargetTier(priorityCast, claimedByOther, offLimits);
    }

    // Whether `spellId` is in a plan's `interrupt_spells` list.
    inline bool PlanInterruptListed(std::vector<std::uint32_t> const& spells, std::uint32_t spellId)
    {
        return spellId != 0 && std::find(spells.begin(), spells.end(), spellId) != spells.end();
    }

    // A hand-authored ai_boss_tactic interrupt row for the caster wins over the
    // plan list: when the caster's entry has any such row, only the spells that
    // row names are must-interrupt, and the plan list is not consulted.
    inline bool MustInterruptCast(bool handRowForCaster, bool handRowListed, bool planListed)
    {
        return handRowForCaster ? handRowListed : planListed;
    }

    // Rank 1 may take a listed cast this long after the party first saw it
    // still being cast: rank 0's kick either landed (the cast is gone) or
    // failed / was out of range / on cooldown (the cast is still there).
    constexpr std::uint32_t kInterruptBackupDelayMs = 1500;
    // A fight is over for the rotation after this long without a call from a
    // member in combat. The next fight ranks the kickers again.
    constexpr std::uint32_t kInterruptFightIdleMs = 5000;
    // "No such cast seen" / "no rank": a value no real clock or index has.
    constexpr std::uint32_t kInterruptNoAge = 0xFFFFFFFFu;
    constexpr int kInterruptNoRank = -1;

    inline bool InterruptBackupDue(bool orderOn, bool listedCast, int rank, std::uint32_t castAgeMs)
    {
        return orderOn && listedCast && rank == 1 && castAgeMs != kInterruptNoAge &&
            castAgeMs >= kInterruptBackupDelayMs;
    }

    // What the value knows about one party member's interrupt at ranking time.
    // `ready`: off cooldown; `inRange`: the chosen caster is within the spell's
    // reach; `distance` to that caster.
    struct InterruptKicker
    {
        std::uint64_t guid = 0;
        bool ready = false;
        bool inRange = false;
        float distance = 0.0f;
    };

    // The party's kickers, best first: ready and in range, then ready, then the
    // rest; within each group the nearest caster, then the lowest guid, so the
    // order never depends on the order the group slots were read.
    inline std::vector<std::uint64_t> RankInterruptKickers(std::vector<InterruptKicker> kickers)
    {
        auto const classOf = [](InterruptKicker const& k)
        {
            return k.ready && k.inRange ? 0 : (k.ready ? 1 : 2);
        };
        std::sort(kickers.begin(), kickers.end(), [&](InterruptKicker const& a, InterruptKicker const& b)
        {
            int const ca = classOf(a), cb = classOf(b);
            if (ca != cb)
                return ca < cb;
            if (a.distance != b.distance)
                return a.distance < b.distance;
            return a.guid < b.guid;
        });
        std::vector<std::uint64_t> order;
        order.reserve(kickers.size());
        for (InterruptKicker const& k : kickers)
        {
            if (!k.guid || std::find(order.begin(), order.end(), k.guid) != order.end())
                continue;
            order.push_back(k.guid);
        }
        return order;
    }

    // Shared by every bot in the process, keyed by group guid. One order per
    // fight: it is latched by the first listed cast any member sees and is kept
    // while the group fights, so a cooldown coming up mid-fight does not reshuffle
    // who is rank 0. Rank 0 kicks immediately; rank 1 only once the cast has
    // outlived kInterruptBackupDelayMs. With no latched order the caller falls
    // back to the claim rule of InterruptTargetPolicy.h.
    class InterruptRotationRegistry
    {
    public:
        // True while the group's fight is still live. A member in combat keeps it
        // live; this never latches an order (see RankOf).
        static bool HasLiveOrder(std::uint64_t group, bool inCombat, std::uint32_t nowMs)
        {
            if (!group)
                return false;
            std::lock_guard<std::mutex> lock(Mutex());
            auto it = Table().find(group);
            if (it == Table().end())
                return false;
            Expire(it->second, nowMs, inCombat);
            return it->second.latched;
        }

        // The member's rank in the latched order. `kickers` is read only when
        // there is no live order yet (the first listed cast of a fight): it
        // latches the order and returns the caller's index in it. -1 when the
        // member has no rank (solo, out of combat, or not a kicker).
        static int RankOf(std::uint64_t group, std::uint64_t member, bool inCombat, std::uint32_t nowMs,
            std::vector<InterruptKicker> const* kickers)
        {
            if (!group || !member)
                return kInterruptNoRank;
            std::lock_guard<std::mutex> lock(Mutex());
            Fight& fight = Table()[group];
            Expire(fight, nowMs, inCombat);
            if (!fight.latched)
            {
                if (!inCombat || !kickers || kickers->empty())
                    return kInterruptNoRank;
                fight.order = RankInterruptKickers(*kickers);
                fight.latched = !fight.order.empty();
                fight.casts.clear();
                fight.lastCombatMs = nowMs;
            }
            if (!fight.latched)
                return kInterruptNoRank;
            for (std::size_t i = 0; i < fight.order.size(); ++i)
                if (fight.order[i] == member)
                    return static_cast<int>(i);
            return kInterruptNoRank;
        }

        // The first time a listed cast is seen in the current fight. A cast
        // already noted keeps its first sighting: that is the clock rank 1 waits.
        static void NoteListedCast(std::uint64_t group, std::uint64_t target, std::uint32_t nowMs)
        {
            if (!group || !target)
                return;
            std::lock_guard<std::mutex> lock(Mutex());
            Fight& fight = Table()[group];
            auto it = fight.casts.find(target);
            if (it == fight.casts.end())
                fight.casts[target] = nowMs;
            else if (nowMs < it->second || nowMs - it->second > kInterruptFightIdleMs)
                it->second = nowMs;
        }

        // How long the party has seen the cast on `target`, or kInterruptNoAge.
        static std::uint32_t ListedCastAgeMs(std::uint64_t group, std::uint64_t target, std::uint32_t nowMs)
        {
            if (!group || !target)
                return kInterruptNoAge;
            std::lock_guard<std::mutex> lock(Mutex());
            auto fit = Table().find(group);
            if (fit == Table().end())
                return kInterruptNoAge;
            Fight& fight = fit->second;
            auto it = fight.casts.find(target);
            if (it == fight.casts.end())
                return kInterruptNoAge;
            if (nowMs < it->second || nowMs - it->second > kInterruptFightIdleMs)
            {
                fight.casts.erase(it);
                return kInterruptNoAge;
            }
            return nowMs - it->second;
        }

        static void Clear(std::uint64_t group)
        {
            if (!group)
                return;
            std::lock_guard<std::mutex> lock(Mutex());
            Table().erase(group);
        }

    private:
        struct Fight
        {
            bool latched = false;
            std::uint32_t lastCombatMs = 0;
            std::vector<std::uint64_t> order;
            std::map<std::uint64_t, std::uint32_t> casts; // target -> first sighting
        };

        static void Expire(Fight& fight, std::uint32_t nowMs, bool inCombat)
        {
            if (fight.latched && (nowMs < fight.lastCombatMs ||
                    nowMs - fight.lastCombatMs > kInterruptFightIdleMs))
            {
                fight = Fight();
                return;
            }
            if (!fight.latched)
                return;
            if (inCombat)
                fight.lastCombatMs = nowMs;
            for (auto it = fight.casts.begin(); it != fight.casts.end();)
            {
                if (nowMs < it->second || nowMs - it->second > kInterruptFightIdleMs)
                    it = fight.casts.erase(it);
                else
                    ++it;
            }
        }

        static std::mutex& Mutex()
        {
            static std::mutex mutex;
            return mutex;
        }

        static std::map<std::uint64_t, Fight>& Table()
        {
            static std::map<std::uint64_t, Fight> table;
            return table;
        }
    };
} // namespace ai
