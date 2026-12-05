#pragma once

#include <cstdint>
#include <ctime>

namespace ai
{
    // The join window an ordered pull (`.bot action pull|pullback`) puts on a
    // held DPS bot (PausePartyDpsForPull): the "wait for attack" gate, which
    // keeps the bot out of the fight until the window has run out.
    //
    // The window has its own clock. It starts at the command, restarts when
    // the pull lands or the pullback tank is back (RestampPullParty), and ends
    // when `seconds` ("wait for attack time") have passed since then, in or out
    // of combat. Combat end, death and movement orders only release the
    // anchor ("pull hold" + its stay); they never touch the window. That is
    // what keeps a chain pull's join delay (pull B ordered while A is still
    // dying keeps B's window when A's death ends the fight) and what makes the
    // window always end: it used to be ended only through the anchor marker,
    // so a window whose anchor was released first (the fight over inside the
    // join delay, a death, a follow order) stayed on for good and held the
    // bot for the join delay at the start of every later fight.
    //
    // The pull owns only what it changed:
    // - "wait for attack" in the engines it added it to (one bit per BotState
    //   engine). An engine that already had it keeps the player's own copy,
    //   and any later change to the strategy in an engine (a player's `co +`,
    //   `co -` or `~` toggle, an attack order) makes that engine's copy no
    //   longer the pull's.
    // - "wait for attack time": the value from before the first pull of a
    //   chain is put back when the window ends, so the pull's delay never
    //   replaces the player's own setting.
    //
    // Kept in memory only (PlayerbotAI). A stored snapshot never carries the
    // pull's own copies or its delay (PlayerbotDbStore::Save), and a reload
    // ends any window still running, so a relog never comes back held.
    //
    // Pure state, no core includes; exercised by tools/test_pull_join_window_policy.cpp.
    constexpr unsigned kEngageDefaultDelaySeconds = 4; // default post-combat delay for player-pull engage hold
    constexpr unsigned kEngageTimeoutSeconds = 60;     // max wait for an engage order if nothing is pulled

    struct PullJoinWindow
    {
        std::time_t start = 0;         // 0: no pull window is running
        unsigned addedEngines = 0;     // bit n: the pull added "wait for attack" to engine n
        unsigned savedWaitSeconds = 0; // "wait for attack time" before the pull
        bool leadKeyed = false;        // the run leader's pull: released on the tank's lead (PullLeadReleases), not on the timer alone
        unsigned minSeconds = 0;       // the join delay: the earliest lead release after the landing
        bool landed = false;           // Restamp(now, true) ran: the pull landed (ordinary pull) or the pullback tank is back
        bool fightStart = false;       // a fight-start hold (no pull), not a run-leader pull
        bool engage = false;           // player-pull engage hold: waiting for requester combat + delay or melee
        std::uint64_t pullerGuid = 0;  // the bot whose pull opened the window (a hunter's or rogue's own pull is not a party add)
        std::uint32_t pullSerial = 0;  // which of the puller's pulls placed the hold (PullStrategy::GetPullSerial); 0 = none
        std::time_t landedAt = 0;      // when the pull first engaged the party; the lead rule counts its join delay from here
        bool released = false;         // the puller let the party go (ReleaseHeldPartyNow): no report of the pull holds it again
        std::uint64_t engageRequesterGuid = 0;
        std::time_t engageCombatStart = 0;
        unsigned engageDelaySeconds = kEngageDefaultDelaySeconds;
        unsigned engageTimeoutSeconds = kEngageTimeoutSeconds;

        static unsigned EngineBit(unsigned engine) { return 1u << engine; }

        // A pull holds the bot from `now`. addedMask: the engines this pull
        // just added "wait for attack" to. previousWaitSeconds: the bot's
        // "wait for attack time" before this pull wrote its delay. A pull
        // ordered while an earlier one still runs (a chain pull) keeps that
        // pull's engines and the value from before the first one.
        void Start(std::time_t now, unsigned addedMask, unsigned previousWaitSeconds, bool leadKeyedIn = false, unsigned minSecondsIn = 0,
            bool fightStartIn = false, std::uint64_t pullerGuidIn = 0, std::uint32_t pullSerialIn = 0)
        {
            if (start)
                addedEngines |= addedMask;
            else
            {
                addedEngines = addedMask;
                savedWaitSeconds = previousWaitSeconds;
            }
            start = now;
            leadKeyed = leadKeyedIn;
            minSeconds = minSecondsIn;
            fightStart = fightStartIn;
            pullerGuid = pullerGuidIn;
            pullSerial = pullSerialIn;
            landedAt = 0;
            released = false;
            landed = false;
            engage = false;
            engageRequesterGuid = 0;
            engageCombatStart = 0;
            engageDelaySeconds = kEngageDefaultDelaySeconds;
            engageTimeoutSeconds = kEngageTimeoutSeconds;
        }

        void StartEngage(std::time_t now, unsigned addedMask, unsigned previousWaitSeconds,
            std::uint64_t requesterGuid, unsigned delaySeconds, unsigned timeoutSeconds)
        {
            if (start)
                addedEngines |= addedMask;
            else
            {
                addedEngines = addedMask;
                savedWaitSeconds = previousWaitSeconds;
            }
            start = now;
            leadKeyed = false;
            minSeconds = 0;
            fightStart = false;
            pullerGuid = 0;
            pullSerial = 0;
            landedAt = 0;
            released = false;
            landed = false;
            engage = true;
            engageRequesterGuid = requesterGuid;
            engageCombatStart = 0;
            engageDelaySeconds = delaySeconds;
            engageTimeoutSeconds = timeoutSeconds;
        }

        void MarkEngageCombatStarted(std::time_t now)
        {
            if (engage && !engageCombatStart)
                engageCombatStart = now;
        }

        // The pull landed, or the pullback tank is back at the anchor: the
        // join delay runs from now.
        void Restamp(std::time_t now, bool landedNow)
        {
            if (start)
            {
                start = now;
                if (landedNow)
                {
                    landed = true;
                    landedAt = now;
                }
            }
        }

        // Seconds the lead rule counts: from the landing once landed (a landing first seen at the pull end is back-dated,
        // LandedAtPullEnd), else from the window's clock.
        unsigned LeadElapsed(std::time_t now) const
        {
            if (!start)
                return 0;
            std::time_t const from = landed && landedAt ? landedAt : start;
            return now > from ? static_cast<unsigned>(now - from) : 0;
        }

        bool Running() const { return start != 0; }

        bool Expired(std::time_t now, unsigned seconds) const
        {
            return start != 0 && now - start >= static_cast<std::time_t>(seconds);
        }

        // Whether the copy of "wait for attack" in this engine is the pull's
        // (removed when the window ends, never stored with the bot).
        bool Added(unsigned engine) const { return start != 0 && (addedEngines & EngineBit(engine)) != 0; }

        // Someone else changed "wait for attack" in these engines (added,
        // removed or toggled it): whatever is there now is not the pull's.
        void Forget(unsigned engineMask) { addedEngines &= ~engineMask; }

        // The player sets "wait for attack time" while the window runs: the
        // pull keeps its delay, and the player's value is the one that comes
        // back when the window ends. False when no window runs (set it now).
        bool DeferPlayerWaitSeconds(unsigned seconds)
        {
            if (!start)
                return false;
            savedWaitSeconds = seconds;
            return true;
        }

        void Clear()
        {
            start = 0;
            addedEngines = 0;
            savedWaitSeconds = 0;
            leadKeyed = false;
            minSeconds = 0;
            landed = false;
            fightStart = false;
            pullerGuid = 0;
            pullSerial = 0;
            landedAt = 0;
            released = false;
            engage = false;
            engageRequesterGuid = 0;
            engageCombatStart = 0;
            engageDelaySeconds = kEngageDefaultDelaySeconds;
            engageTimeoutSeconds = kEngageTimeoutSeconds;
        }
    };

    constexpr unsigned kFightStartHoldSeconds = 4; // a fight-start hold ends this long after the fight starts at the latest
    constexpr unsigned kFightStartMinSeconds = 3;  // a fight-start hold keeps the DPS this long before "tank-first" (ta265 r4: the victim flips to the tank on its first swing, its threat lead is one hit; the elapsed clock counts whole seconds, so this releases 2.0-3.0 s after the start)
    static_assert(kFightStartMinSeconds < kFightStartHoldSeconds, "the minimum must fit in the hold");
    constexpr float kPullLeadPackYd = 30.0f;       // hostiles this close to the tank are "the pack"
    constexpr unsigned kPullLeadPanicHpPct = 60;   // tank below this: release (the kill matters more than the threat)
    constexpr unsigned kPullLeadCapSeconds = 10;   // a lead-keyed window ends this long after the landing at the latest, or the join delay when that is longer

    struct PullLeadFacts
    {
        bool landed = false;          // PullJoinWindow::landed
        unsigned elapsedSeconds = 0;  // now - window start (start is the landing once landed)
        unsigned minSeconds = 0;      // PullJoinWindow::minSeconds
        bool tankAlive = false;       // a live main tank in the group, on the bot's map
        bool tankLow = false;         // its health < kPullLeadPanicHpPct
        bool botIsVictim = false;     // a live hostile's victim is this bot
        // A live, in-combat, not crowd-controlled hostile's victim is a live
        // party member other than the tank and this bot: an add landed on the
        // party, and the careful pull is over however far it had got.
        bool partyMemberHit = false;
        unsigned packUnits = 0;       // live, in-combat, not crowd-controlled group attackers within kPullLeadPackYd of the tank
        unsigned packOnTank = 0;      // ... of them, the ones whose victim is the tank
    };

    // Why a lead-keyed window may end now, or nullptr to keep holding.
    // The cap never releases before the configured join delay: a server that
    // raises the setting past the cap still waits it out.
    inline const char* PullLeadReleaseReason(PullLeadFacts const& f)
    {
        // An add on a party member ends the careful pull at once, landed or
        // not: the tank has to take it and every held bot has to assist. A
        // pull that never landed still has nothing to wait for once somebody
        // else is being hit.
        if (f.partyMemberHit)
            return "party-add";
        if (!f.landed)
            return nullptr;
        unsigned const cap = f.minSeconds > kPullLeadCapSeconds ? f.minSeconds : kPullLeadCapSeconds;
        if (f.elapsedSeconds >= cap)
            return "cap";
        if (!f.tankAlive)
            return "tank-dead";
        if (f.botIsVictim)
            return "hit";
        if (f.tankLow)
            return "tank-low";
        if (f.elapsedSeconds < f.minSeconds)
            return nullptr;
        return f.packOnTank == f.packUnits ? "tank-first" : nullptr;
    }
    inline bool PullLeadReleases(PullLeadFacts const& f) { return PullLeadReleaseReason(f) != nullptr; }

    // What one report of a pull does to a held bot's window (RestampPullParty). A window takes reports only from the
    // pull that placed it: the same puller and the same pull (PullStrategy::GetPullSerial). An engage window, a
    // fight-start hold, another puller's window, a window of an earlier or a later pull of the same tank, and a window
    // the puller already let go (ReleaseHeldPartyNow) are left alone.
    enum class PullPartyReport
    {
        ClockOnly,        // a command pullback's shot or body pull: its return-covering window counts from now; no landing
        LandedLive,       // the shot poll or the body pull saw the pull engage the party now: the join delay runs from now
        LandedAtPullEnd,  // the pull end is the first to see it (an instant pull: a paladin's Judgement): back-dated, no new clock
        PullbackBack,     // a command pullback's tank is back at the anchor: the window narrows to the join delay from now
    };

    inline bool PullOwnsWindow(PullJoinWindow const& w, std::uint64_t puller, std::uint32_t serial)
    {
        return w.Running() && !w.engage && !w.fightStart && !w.released && puller != 0 && serial != 0 &&
            w.pullerGuid == puller && w.pullSerial == serial;
    }

    // Applies the report; false when the window does not take it (then the caller leaves its delay and clock alone).
    // Only the first landing counts: the shot poll and the pull end both seeing one landing keep the first one's time.
    // LandedAtPullEnd never moves the window's clock, so the window ends no later than it would have without it:
    // `engagedAt` is when the pull engaged the party (the pull action's cast; the pull end's own time when no cast is
    // known), clamped to the window's life.
    inline bool ApplyPullReport(PullJoinWindow& w, std::uint64_t puller, std::uint32_t serial, PullPartyReport report,
        std::time_t now, std::time_t engagedAt = 0)
    {
        if (!PullOwnsWindow(w, puller, serial))
            return false;
        switch (report)
        {
            case PullPartyReport::ClockOnly:
                if (w.landed)
                    return false;
                w.Restamp(now, false);
                return true;
            case PullPartyReport::LandedLive:
                if (w.landed)
                    return false;
                w.Restamp(now, true);
                return true;
            case PullPartyReport::LandedAtPullEnd:
                if (w.landed)
                    return false;
                w.landed = true;
                w.landedAt = engagedAt && engagedAt < now ? engagedAt : now;
                if (w.landedAt < w.start)
                    w.landedAt = w.start;
                return true;
            case PullPartyReport::PullbackBack:
                w.Restamp(now, true);
                return true;
        }
        return false;
    }

    // What the pull end tells the held party, or false for nothing. `partyEngaged`: the pull's target is alive and came
    // for the puller or a party member (a target in combat with somebody else is no landing). A command pullback's tank
    // is back; any other pull that engaged the party has landed, whatever kind of pull and whoever ordered it.
    inline bool PullEndReport(bool partyEngaged, bool wasCommand, bool wasPullback, PullPartyReport& report)
    {
        if (!partyEngaged)
            return false;
        report = wasCommand && wasPullback ? PullPartyReport::PullbackBack : PullPartyReport::LandedAtPullEnd;
        return true;
    }

    // The shot poll's report, or false for nothing: a landing only when the shot engaged the party; a command
    // pullback restarts its return-covering clock on the engagement or the shot's wait running out, as it always did.
    // The wait running out is never a landing: the window keeps its clock and the pull end may still see one.
    inline bool ShotPollReport(bool partyEngaged, bool shotWaitOver, bool commandPullback, PullPartyReport& report)
    {
        if (commandPullback)
        {
            if (!partyEngaged && !shotWaitOver)
                return false;
            report = PullPartyReport::ClockOnly;
            return true;
        }
        if (!partyEngaged)
            return false;
        report = PullPartyReport::LandedLive;
        return true;
    }

    struct FightStartHoldFacts
    {
        bool runningRun = false;       // TortoiseBots::BotCommands::IsInRunningDungeonRun(bot)
        bool playerInGroup = false;    // a real player (network session) other than the bot is a live member of its group
        bool pullWindow = false;       // ai->HasPullWindow(): a run-leader pull already holds it
        bool isTank = false;           // PlayerbotAI::IsTank(bot, true) or forced role tank
        bool isHealer = false;         // PlayerbotAI::IsHeal(bot, true)
        bool tankInGroup = false;      // a live tank group member (not the bot) on the bot's map
        bool botIsVictim = false;      // a live unit in bot->GetAttackers() has the bot as victim
        bool ccMark = false;           // AI_VALUE(Unit*, "rti cc target") is set: its CC must not be held
    };
    // Why a fight start holds no DPS, or nullptr when the hold opens.
    inline const char* FightStartHoldSkipReason(FightStartHoldFacts const& f)
    {
        if (!f.runningRun)    return "no-run";
        if (f.playerInGroup)  return "player-in-group";
        if (f.pullWindow)     return "pull-window";
        if (f.isTank)         return "tank";
        if (f.isHealer)       return "healer";
        if (!f.tankInGroup)   return "no-tank";
        if (f.botIsVictim)    return "hit";
        if (f.ccMark)         return "cc-mark";
        return nullptr;
    }
    inline bool FightStartHoldOpens(FightStartHoldFacts const& f) { return FightStartHoldSkipReason(f) == nullptr; }
    struct FightStartMember
    {
        bool self = false;        // the bot itself
        bool alive = false;
        bool inWorld = false;
        bool sameMap = false;     // member->GetMapId() == bot->GetMapId()
        bool tank = false;        // PlayerbotAI::IsTank(member, true)
        bool realPlayer = false;  // member->GetSession() && member->GetSession()->HasNetworkTransport()
    };
    template <class Members>
    inline void FillFightStartGroupFacts(FightStartHoldFacts& f, Members const& members)
    {
        for (FightStartMember const& m : members)
        {
            if (m.self || !m.inWorld)
                continue;
            if (m.realPlayer)
                f.playerInGroup = true;           // alive or dead, any map: still that player's party
            if (m.alive && m.sameMap && m.tank)
                f.tankInGroup = true;
        }
    }

    struct EngageReleaseFacts
    {
        bool requesterAlive = false;      // requester is alive, in world, and on the bot's map
        bool requesterInCombat = false;   // requester is currently in combat
        bool mobInMelee = false;          // a live in-combat hostile unit is within melee range of requester or group tank
        bool botIsVictim = false;         // a live hostile's victim is this bot (self-defence)
        // A live, in-combat hostile's victim is a live party member other than
        // the requester, the tank and this bot: an add landed on the party.
        bool partyMemberHit = false;
        unsigned elapsedSinceOrder = 0;   // seconds since the engage order was issued
        unsigned timeoutSeconds = kEngageTimeoutSeconds;
        bool combatStarted = false;       // requester entered combat since the engage order
        unsigned elapsedSinceCombat = 0;  // seconds since requester entered combat
        unsigned delaySeconds = kEngageDefaultDelaySeconds;
    };

    // Why an engage hold may end now, or nullptr to keep holding.
    inline const char* EngageReleaseReason(EngageReleaseFacts const& f)
    {
        if (!f.requesterAlive)
            return "requester-gone";
        if (f.botIsVictim)
            return "hit";
        // An add on a party member ends the careful pull at once, before the
        // join delay: the tank has to take it and the held bots have to assist.
        if (f.partyMemberHit)
            return "party-add";
        if (f.mobInMelee)
            return "melee";
        if (f.combatStarted && f.elapsedSinceCombat >= f.delaySeconds)
            return "delay";
        if (!f.combatStarted && f.elapsedSinceOrder >= f.timeoutSeconds)
            return "timeout";
        if (f.elapsedSinceOrder >= f.timeoutSeconds + f.delaySeconds)
            return "timeout";
        return nullptr;
    }

    inline bool EngageReleases(EngageReleaseFacts const& f) { return EngageReleaseReason(f) != nullptr; }
}
