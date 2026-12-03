
#include "playerbot/playerbot.h"
#include "InterruptTargetValue.h"

#include <algorithm>
#include "TargetValue.h"
#include "CcMarkHoldPolicy.h"
#include "playerbot/policy/combat/InterruptRotationPolicy.h"
#include "playerbot/DungeonPlanMgr.h"
#include "playerbot/ServerFacade.h"
#include "playerbot/strategy/actions/GenericSpellActions.h"
#include "playerbot/BossTacticsMgr.h"
#include "host/TbGuidKey.h"
#include "host/run/TbRunPlan.h"
#include "GroupMembers.h"
#include "AttackersValue.h"

using namespace ai;

namespace
{
    // The interrupt spells a party member can rank with. The same set the boss
    // tactics' own interrupt scan looks for: a class that is not in this list
    // still kicks through its own rows' claim rule, it just never becomes the
    // rotation's rank 0 or 1 for another bot's cast.
    char const* const kKickerSpells[] = {"shield bash", "pummel", "kick", "counterspell", "earth shock",
        "silence", "spell lock", "bash"};

    // One member's best interrupt at the moment the order is latched: the
    // widest reach of its interrupt spells, whether any of them is off
    // cooldown, and the distance to the cast the order is about.
    InterruptKicker KickerOf(Player* member, Player* self, char const* ownSpell, Unit* reference)
    {
        InterruptKicker kicker;
        kicker.guid = tbhost::GuidKey(member->GetGUID());
        PlayerbotAI* memberAi = GET_PLAYERBOT_AI(member);
        if (!memberAi)
            return kicker;

        bool hasInterrupt = false;
        float reach = 0.0f;
        auto readSpell = [&](char const* name)
        {
            if (!name || !*name || !memberAi->HasSpell(name))
                return;
            uint32 const id = memberAi->GetAiObjectContext()->GetValue<uint32>("spell id", name)->Get();
            if (!id)
                return;
            hasInterrupt = true;
            float spellRange = 0.0f;
            if (memberAi->GetSpellRange(name, &spellRange) && spellRange > reach)
                reach = spellRange;
            if (sServerFacade.IsSpellReady(member, id))
                kicker.ready = true;
        };
        if (member == self)
            readSpell(ownSpell);
        for (char const* name : kKickerSpells)
            readSpell(name);
        if (!hasInterrupt)
            return InterruptKicker();

        kicker.distance = sServerFacade.GetDistance2d(member, reference);
        kicker.inRange = kicker.distance <= std::max(ATTACK_DISTANCE, reach);
        return kicker;
    }

    // Every living party member that can interrupt, ranked against the cast
    // the rotation is about. Called once per fight, by the first bot to see a
    // listed cast.
    std::vector<InterruptKicker> BuildKickers(Player* bot, char const* ownSpell, Unit* reference)
    {
        std::vector<InterruptKicker> kickers;
        Group* group = bot->GetGroup();
        if (!group || !reference)
            return kickers;
        for (Player* member : LiveGroupMembers(group))
        {
            if (!member || !member->IsInWorld() || !member->IsAlive() || member->GetMapId() != bot->GetMapId())
                continue;
            InterruptKicker const kicker = KickerOf(member, bot, ownSpell, reference);
            if (kicker.guid)
                kickers.push_back(kicker);
        }
        return kickers;
    }

    // Whether a hand-authored ai_boss_tactic interrupt row governs this caster,
    // and whether it names the current cast. A caster with any such row is the
    // hand's: the plan list is not consulted for it.
    void ReadHandInterruptRows(Player* bot, Unit* caster, uint32 castId, bool& handRowForCaster, bool& handRowListed)
    {
        handRowForCaster = false;
        handRowListed = false;
        BossTacticTable const& table = GetBossTactics();
        std::vector<BossTacticRow> const* rows = table.Rows(bot->GetMapId(), caster->GetEntry());
        if (!rows)
            return;
        for (BossTacticRow const& row : *rows)
        {
            if (row.kind != BossTacticKind::Interrupt || TacticSubjectEntry(row) != caster->GetEntry())
                continue;
            handRowForCaster = true;
            if (row.spellId == castId)
                handRowListed = true;
        }
    }
}

Unit* InterruptTargetValue::Calculate()
{
    std::string const interruptSpell = qualifier;
    if (interruptSpell.empty())
        return NULL;

    // A bot whose interrupt is on cooldown must neither pick nor claim a
    // cast: the claim would sit for seconds and suppress the ready
    // teammate's priority pick.
    uint32 const interruptId = AI_VALUE2(uint32, "spell id", interruptSpell);
    if (!interruptId || !sServerFacade.IsSpellReady(bot, interruptId))
        return NULL;

    // Interrupt reach: the interrupt spell's own range, floored at melee
    // distance - combat-reach spells (Kick, Shield Bash, Pummel, Bash)
    // report a bare reach here, and their actions are melee ones at
    // ATTACK_DISTANCE. A self-cast AoE (Arcane Torrent) reports no range:
    // reach as far as its widest effect radius instead.
    float range = ATTACK_DISTANCE;
    float spellRange;
    if (ai->GetSpellRange(interruptSpell, &spellRange))
    {
        if (spellRange > range)
            range = spellRange;
        else if (spellRange <= 0)
        {
            if (SpellInfo const* info = sSpellMgr->GetSpellInfo(interruptId, DIFFICULTY_NONE))
            {
                for (size_t i = 0, n = std::min<size_t>(3, info->GetEffects().size()); i < n; ++i)
                {
                    if (SpellRadiusEntry const* radiusEntry = info->GetEffects()[i].TargetARadiusEntry)
                        if (radiusEntry->Radius > range)
                            range = radiusEntry->Radius;
                }
            }
        }
    }

    CcGuard ccGuard(ai);
    std::list<ObjectGuid> const& attackers =
        ai->GetAiObjectContext()->GetValue<std::list<ObjectGuid>>("possible attack targets")->Get();

    bool const orderOn = sPlayerbotAIConfig.dungeonRunInterruptOrder;
    DungeonPlan const* plan = orderOn ? TortoiseBots::run::PlanOfMember(bot) : nullptr;
    Group* group = bot->GetGroup();
    uint64 const groupKey = group ? tbhost::GuidKey(group->GetGUID()) : 0;
    uint64 const selfKey = tbhost::GuidKey(bot->GetGUID());
    uint32 const nowMs = WorldTimer::getMSTime();
    bool const inCombat = bot->IsInCombat();

    // Pass 1 (order on only): is a listed cast reachable, and which one the
    // rotation should act on? Claims are ignored here: the rotation decides
    // who may take it.
    Unit* listed = NULL;
    if (orderOn)
    {
        for (ObjectGuid const& guid : attackers)
        {
            Unit* unit = ai->GetUnit(guid);
            if (!unit || !unit->IsAlive() || sServerFacade.GetDistance2d(bot, unit) > range)
                continue;
            if (!ai->IsInterruptableSpellCasting(unit, interruptSpell, true))
                continue;
            if (!CcEnemyHealerPickAllowed(ccGuard.IsHeldCcMark(unit)))
                continue;
            // A charmed group member's cast is never interrupted, listed or not
            // (AiPlayerbot.DungeonRunCharmYield).
            if (AttackersValue::CharmedAllyOffLimits(unit, bot))
                continue;
            Spell* cast = unit->GetCurrentSpell(CURRENT_GENERIC_SPELL);
            if (!cast || !cast->m_spellInfo)
                cast = unit->GetCurrentSpell(CURRENT_CHANNELED_SPELL);
            uint32 const castId = cast && cast->m_spellInfo ? cast->m_spellInfo->Id : 0;
            bool handRowForCaster = false, handRowListed = false;
            ReadHandInterruptRows(bot, unit, castId, handRowForCaster, handRowListed);
            bool const planListed = plan && PlanInterruptListed(plan->interruptSpells, castId);
            if (!MustInterruptCast(handRowForCaster, handRowListed, planListed))
                continue;
            listed = unit;
            break;
        }
    }

    // The run-level rotation: rank 0 takes the listed cast, rank 1 only once
    // the cast has outlived the backup delay. It needs a party and a latched
    // order; without one the claim rule below is the fallback.
    if (listed && groupKey)
    {
        bool const liveOrder = InterruptRotationRegistry::HasLiveOrder(groupKey, inCombat, nowMs);
        int rank = kInterruptNoRank;
        if (liveOrder)
            rank = InterruptRotationRegistry::RankOf(groupKey, selfKey, inCombat, nowMs, NULL);
        else
        {
            std::vector<InterruptKicker> const kickers = BuildKickers(bot, interruptSpell.c_str(), listed);
            rank = InterruptRotationRegistry::RankOf(groupKey, selfKey, inCombat, nowMs, &kickers);
        }
        uint64 const targetKey = tbhost::GuidKey(listed->GetGUID());
        InterruptRotationRegistry::NoteListedCast(groupKey, targetKey, nowMs);
        if (rank >= 0)
        {
            uint32 const castAge =
                InterruptRotationRegistry::ListedCastAgeMs(groupKey, targetKey, nowMs);
            if (rank == 0 || InterruptBackupDue(orderOn, true, rank, castAge))
            {
                bool const claimed = rank == 0 &&
                    BuffClaimRegistry::IsClaimedByOther(bot->GetGUID(), listed->GetGUID(), InterruptClaimKey());
                if (!claimed)
                {
                    BuffClaimRegistry::Claim(bot->GetGUID(), listed->GetGUID(), InterruptClaimKey());
                    TortoiseBots::run::NoteInterrupt(bot, interruptId, listed->GetEntry(), rank);
                    return listed;
                }
            }
            // Not this bot's cast: a ranked party saves the kick for its
            // designated holder rather than spending it on the way.
            return NULL;
        }
    }

    Unit* best = NULL;
    int bestTier = 0;
    for (std::list<ObjectGuid>::const_iterator i = attackers.begin(); i != attackers.end(); ++i)
    {
        Unit* unit = ai->GetUnit(*i);
        if (!unit || !unit->IsAlive())
            continue;

        if (sServerFacade.GetDistance2d(bot, unit) > range)
            continue;

        if (!ai->IsInterruptableSpellCasting(unit, interruptSpell, true))
            continue;

        // A held CC mark (Moon or "rti cc", in its hold window or under a
        // CC cast bar) is the CC bot's: Kick and Shield Bash deal damage,
        // and the walk to it drags the bot onto the mark.
        if (!CcEnemyHealerPickAllowed(ccGuard.IsHeldCcMark(unit)))
            continue;

        // A cast that sleeps, fears, sheep-shackles or heals someone
        // outranks a plain damage cast.
        Spell* cast = unit->GetCurrentSpell(CURRENT_GENERIC_SPELL);
        if (!cast || !cast->m_spellInfo)
            cast = unit->GetCurrentSpell(CURRENT_CHANNELED_SPELL);
        uint32 const castId = cast && cast->m_spellInfo ? cast->m_spellInfo->Id : 0;
        bool const priority = cast && cast->m_spellInfo &&
            (PlayerbotAI::IsHealSpell(cast->m_spellInfo) ||
             FindNonCcTargetStrategy::IsCcSpell(cast->m_spellInfo));
        bool listedCast = false;
        if (orderOn)
        {
            bool handRowForCaster = false, handRowListed = false;
            ReadHandInterruptRows(bot, unit, castId, handRowForCaster, handRowListed);
            bool const planListed = plan && PlanInterruptListed(plan->interruptSpells, castId);
            listedCast = MustInterruptCast(handRowForCaster, handRowListed, planListed);
        }

        bool const claimed = bot->GetGroup() &&
            BuffClaimRegistry::IsClaimedByOther(bot->GetGUID(), unit->GetGUID(), InterruptClaimKey());
        // AiPlayerbot.DungeonRunCharmYield: a charmed group member's cast is never interrupted (Counterspell, Shield
        // Bash, Pummel on the ally are what killed four damage dealers in 109 s).
        bool const offLimits = AttackersValue::CharmedAllyOffLimits(unit, bot);
        int const tier = InterruptTargetTierFor(orderOn, priority, listedCast, claimed, offLimits);
        if (tier == kInterruptTargetRejected)
            continue;
        if (!best || tier < bestTier)
        {
            best = unit;
            bestTier = tier;
        }
        if (bestTier == 0)
            break; // a free priority cast cannot be beaten
    }

    // One interrupter per cast: claim the pick so the next interrupter that
    // recalculates (same tick or the next few seconds) skips this cast for
    // another one. Only written after the ready check above.
    if (best && bot->GetGroup())
        BuffClaimRegistry::Claim(bot->GetGUID(), best->GetGUID(), InterruptClaimKey());

    return best;
}
