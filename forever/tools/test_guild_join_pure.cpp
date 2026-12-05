// Pure tests for the free-bot guild participation decisions (TbHostGuildJoinPure.h).
// Build & run:
//   g++ -std=c++17 -I. -Iforever/src forever/tools/test_guild_join_pure.cpp -o /tmp/test_guild_join_pure && /tmp/test_guild_join_pure
#include "host/TbHostGuildJoinPure.h"

#include <cassert>

using namespace tbhost::guildjoin;

int main()
{
    // An invite is accepted only when the bot is unguilded, invited, on the guild's side and the guild has room.
    assert(InviteAcceptable(false, true, true, false, 0));
    assert(InviteAcceptable(false, true, true, false, GuildMemberLimit - 1));
    assert(!InviteAcceptable(false, true, true, false, GuildMemberLimit));
    assert(!InviteAcceptable(false, true, true, false, GuildMemberLimit + 1));
    assert(!InviteAcceptable(true, true, true, false, 1));   // already in a guild
    assert(!InviteAcceptable(false, false, true, false, 1)); // nothing standing
    assert(!InviteAcceptable(false, true, false, false, 1)); // other side, two-side guilds off
    assert(InviteAcceptable(false, true, false, true, 1));   // other side, two-side guilds on

    // The stay rule: a guild at the configured limit loses its free bots; 0 means no cap.
    assert(!ShouldLeaveOversized(GuildMemberLimit - 1, GuildMemberLimit));
    assert(ShouldLeaveOversized(GuildMemberLimit, GuildMemberLimit));
    assert(ShouldLeaveOversized(GuildMemberLimit + 1, GuildMemberLimit));
    assert(!ShouldLeaveOversized(GuildMemberLimit + 1, 0));
    assert(ShouldLeaveOversized(5, 5));

    // Founding: above level 10, no guild, no invite, no charter yet, enough gold for the core's price.
    assert(FoundingLevelEligible(11));
    assert(!FoundingLevelEligible(10));
    assert(FoundingEligible(false, false, false, 11, 1000, 1000));
    assert(!FoundingEligible(false, false, false, 11, 999, 1000));
    assert(!FoundingEligible(false, false, false, 10, 5000, 1000));
    assert(!FoundingEligible(true, false, false, 40, 5000, 1000));
    assert(!FoundingEligible(false, true, false, 40, 5000, 1000));
    assert(!FoundingEligible(false, false, true, 40, 5000, 1000));

    // Turn-in only when the core's required signatures are on the charter.
    assert(CharterComplete(4, 4));
    assert(CharterComplete(5, 4));
    assert(!CharterComplete(3, 4));
    assert(!CharterComplete(0, 0)); // a zero requirement never founds by accident

    // Owner whispers: guild <verb> [name], case-insensitive.
    {
        Whisper w = ParseGuildWhisper("guild invite Bob");
        assert(w.command == Command::Invite);
        assert(w.argument == "Bob");

        w = ParseGuildWhisper("  GUILD   Join ");
        assert(w.command == Command::Join);
        assert(w.argument.empty());

        w = ParseGuildWhisper("guild leave");
        assert(w.command == Command::Leave);

        w = ParseGuildWhisper("guild promote Jane Doe");
        assert(w.command == Command::Promote);
        assert(w.argument == "Jane Doe");

        w = ParseGuildWhisper("guild demote Bob");
        assert(w.command == Command::Demote);
        assert(w.argument == "Bob");

        w = ParseGuildWhisper("guild remove Bob");
        assert(w.command == Command::Remove);

        w = ParseGuildWhisper("guild leader Bob");
        assert(w.command == Command::Leader);
        assert(w.argument == "Bob");

        // Missing the name is still the command; the handler refuses it with a reason.
        w = ParseGuildWhisper("guild invite");
        assert(w.command == Command::Invite);
        assert(w.argument.empty());

        // Not a guild command: the engine's own chat words keep working.
        assert(ParseGuildWhisper("follow").command == Command::None);
        assert(ParseGuildWhisper("guild").command == Command::None);
        assert(ParseGuildWhisper("guild somethingelse Bob").command == Command::None);
        assert(ParseGuildWhisper("my guild invite Bob").command == Command::None);
        assert(ParseGuildWhisper("").command == Command::None);
    }

    // Only the owner or a game master may manage the bot's guild.
    assert(WhisperAuthorized(true, false));
    assert(WhisperAuthorized(false, true));
    assert(WhisperAuthorized(true, true));
    assert(!WhisperAuthorized(false, false));

    // A party bot (a pool bot playing for a master) accepts only its master, a real player, in the invited guild.
    {
        PartyInviteFacts ok;
        ok.captured = true;
        ok.captureMatches = true;
        ok.inviterOnline = true;
        ok.botInGroup = true;
        ok.sameGroup = true;
        ok.inviterIsMaster = true;
        ok.inviterInGuild = true;
        ok.acceptable = true;
        assert(DecidePartyBotInvite(ok) == PartyInviteVerdict::Accept);

        PartyInviteFacts f = ok;
        f.captured = false;
        f.captureMatches = false;
        assert(DecidePartyBotInvite(f) == PartyInviteVerdict::NoInviter);
        f = ok;
        f.inviterOnline = false;
        assert(DecidePartyBotInvite(f) == PartyInviteVerdict::NoInviter);
        f = ok;
        f.inviterIsBot = true;
        assert(DecidePartyBotInvite(f) == PartyInviteVerdict::InviterIsBot);
        f = ok;
        f.inviterIsMaster = false;                 // a party member who is not its master (the reviewer's case)
        assert(DecidePartyBotInvite(f) == PartyInviteVerdict::NotMaster);
        f.sameGroup = false;                       // a player outside the party (any raid or battleground stranger)
        assert(DecidePartyBotInvite(f) == PartyInviteVerdict::NotInBotsParty);
        f = ok;
        f.botInGroup = false;
        f.sameGroup = false;                       // its master, with no shared party (a commander binding)
        assert(DecidePartyBotInvite(f) == PartyInviteVerdict::Accept);
        f = ok;
        f.inviterInGuild = false;
        assert(DecidePartyBotInvite(f) == PartyInviteVerdict::WrongGuild);
        f = ok;
        f.acceptable = false;
        assert(DecidePartyBotInvite(f) == PartyInviteVerdict::Unacceptable);

        // The order of the checks: no sender first, a bot sender before ownership, ownership before the guild.
        f = PartyInviteFacts{};
        assert(DecidePartyBotInvite(f) == PartyInviteVerdict::NoInviter);
        f.captured = true;
        f.captureMatches = true;
        assert(DecidePartyBotInvite(f) == PartyInviteVerdict::NoInviter);
        f.inviterOnline = true;
        f.inviterIsBot = true;
        assert(DecidePartyBotInvite(f) == PartyInviteVerdict::InviterIsBot);
        f.inviterIsBot = false;
        f.inviterInGuild = true;
        f.acceptable = true;
        assert(DecidePartyBotInvite(f) == PartyInviteVerdict::NotInBotsParty);

        assert(std::string(PartyInviteCode(PartyInviteVerdict::Accept)) == "accept");
        assert(std::string(PartyInviteCode(PartyInviteVerdict::NotInBotsParty)) == "not-in-bots-party");
        assert(std::string(PartyInviteCode(PartyInviteVerdict::NotMaster)) == "not-master");
        assert(std::string(PartyInviteCode(PartyInviteVerdict::NotHirer)) == "not-hirer");
        assert(std::string(PartyInviteCode(PartyInviteVerdict::NotHirersGuild)) == "not-hirers-guild");
        assert(std::string(PartyInviteCode(PartyInviteVerdict::StaleCapture)) == "stale-capture");
    }

    // Someone else's hire refuses: in a mixed party, a guild member who is not the hire's recorded hirer is not
    // accepted, whatever the party, the guild and the guild's room say (unless the hirer allowed exactly that player).
    // A hire joins only its hirer's guild.
    {
        PartyInviteFacts hire;
        hire.captured = true;
        hire.captureMatches = true;
        hire.inviterOnline = true;
        hire.botInGroup = true;
        hire.sameGroup = true;
        hire.inviterInGuild = true;
        hire.acceptable = true;
        hire.botIsHire = true;
        hire.hirersGuild = true;

        PartyInviteFacts f = hire;
        f.inviterIsHirer = false;                  // another player of the same party, in the hirer's guild
        assert(DecidePartyBotInvite(f) == PartyInviteVerdict::NotHirer);
        f.inviterIsMaster = true;                  // even when a binding made that player the hire's master
        assert(DecidePartyBotInvite(f) == PartyInviteVerdict::NotHirer);
        f = hire;
        f.hirersGuild = false;                     // a stranger's guild: never, even with the hirer's allow
        assert(DecidePartyBotInvite(f) == PartyInviteVerdict::NotHirersGuild);
        f.allowed = true;
        assert(DecidePartyBotInvite(f) == PartyInviteVerdict::NotHirersGuild);
        f.allowed = false;
        f.inviterIsHirer = true;                   // the hirer inviting to another guild (one it is not in)
        assert(DecidePartyBotInvite(f) == PartyInviteVerdict::NotHirersGuild);
        f = hire;
        f.inviterIsHirer = true;                   // the hirer itself, to its own guild
        assert(DecidePartyBotInvite(f) == PartyInviteVerdict::Accept);
        f.sameGroup = false;                       // the hirer is the owner, party or not
        assert(DecidePartyBotInvite(f) == PartyInviteVerdict::Accept);

        assert(HireMayJoinGuild(77, 77));
        assert(!HireMayJoinGuild(77, 78));
        assert(!HireMayJoinGuild(77, 0));          // a hirer with no guild: no guild for the hire either
        assert(!HireMayJoinGuild(0, 0));
    }

    // Nothing stands: every verdict but Accept is a decline on the same visit, so the owner's pre-approval is the only
    // way in for anyone else. An allow is one-shot (the host clears it on the invite it matches), bound to one player
    // and one guild, and expires after the window.
    {
        InviteAllow a;
        a.set = true;
        a.inviter = 7;
        a.guild = 77;
        a.atMs = 1000;
        assert(AllowMatches(a, 7, 77, 1000));
        assert(AllowMatches(a, 7, 77, 1000 + kInviteAllowWindowMs - 1));
        assert(!AllowMatches(a, 7, 77, 1000 + kInviteAllowWindowMs));    // expired
        assert(!AllowMatches(a, 8, 77, 1000));                            // another player
        assert(!AllowMatches(a, 7, 78, 1000));                            // another guild
        assert(!AllowMatches(InviteAllow{}, 7, 77, 1000));                // consumed (cleared) or never given
        a.atMs = 0xFFFFFFF0u;                                             // across the clock's wrap
        assert(AllowMatches(a, 7, 77, 100));
        assert(!AllowMatches(a, 0, 0, 0xFFFFFFF0u));

        // An allowed party member (or stranger) gets in; the guild checks still apply.
        PartyInviteFacts f;
        f.captured = true;
        f.captureMatches = true;
        f.inviterOnline = true;
        f.botInGroup = true;
        f.sameGroup = true;
        f.inviterInGuild = true;
        f.acceptable = true;
        assert(DecidePartyBotInvite(f) == PartyInviteVerdict::NotMaster);
        f.allowed = true;
        assert(DecidePartyBotInvite(f) == PartyInviteVerdict::Accept);
        f.acceptable = false;                       // 1000 members, other side, no such guild: never, allowed or not
        assert(DecidePartyBotInvite(f) == PartyInviteVerdict::Unacceptable);
        f.acceptable = true;
        f.inviterIsBot = true;                      // a bot is never let in, allowed or not
        assert(DecidePartyBotInvite(f) == PartyInviteVerdict::InviterIsBot);
        f.inviterIsBot = false;
        f.inviterIsMaster = true;                   // the owner's own invite also needs an acceptable guild
        f.allowed = false;
        f.acceptable = false;
        assert(DecidePartyBotInvite(f) == PartyInviteVerdict::Unacceptable);

        // A stranger looping /ginvite never blocks the owner: each of its invites is declined on the visit it
        // arrives (no verdict holds it), so the owner's next invite finds nothing standing and is accepted.
        PartyInviteFacts stranger;
        stranger.captured = true;
        stranger.captureMatches = true;
        stranger.inviterOnline = true;
        stranger.inviterInGuild = true;
        stranger.acceptable = true;
        PartyInviteFacts owner = stranger;
        owner.inviterIsMaster = true;
        owner.botInGroup = true;
        owner.sameGroup = true;
        bool standing = false;
        for (int visit = 0; visit < 100; ++visit)
        {
            if (!standing)
                standing = true;                    // the stranger's invite lands (the core takes it: nothing stands)
            if (DecidePartyBotInvite(stranger) != PartyInviteVerdict::Accept)
                standing = false;                   // declined on this visit
            assert(!standing);
        }
        assert(DecidePartyBotInvite(owner) == PartyInviteVerdict::Accept);

        // The owner hears about a declined player once per window: a looping stranger costs one whisper a minute.
        assert(OwnerNoticeDue(false, 0, 5));
        assert(!OwnerNoticeDue(true, 1000, 1000 + kInviteAllowWindowMs - 1));
        assert(OwnerNoticeDue(true, 1000, 1000 + kInviteAllowWindowMs));
        assert(OwnerCanAllow(PartyInviteVerdict::NotMaster));
        assert(OwnerCanAllow(PartyInviteVerdict::NotInBotsParty));
        assert(OwnerCanAllow(PartyInviteVerdict::NotHirer));
        assert(!OwnerCanAllow(PartyInviteVerdict::InviterIsBot));
        assert(!OwnerCanAllow(PartyInviteVerdict::NotHirersGuild));
        assert(!OwnerCanAllow(PartyInviteVerdict::Unacceptable));
        assert(!OwnerCanAllow(PartyInviteVerdict::NoInviter));
        assert(!OwnerCanAllow(PartyInviteVerdict::StaleCapture));
        assert(!OwnerCanAllow(PartyInviteVerdict::Accept));

        // Who may whisper a guild word as the owner: a hire's hirer only, another bot's master.
        assert(GuildWhisperOwner(true, true, false));
        assert(!GuildWhisperOwner(true, false, true));  // a hire's current master who is not its hirer
        assert(GuildWhisperOwner(false, false, true));
        assert(!GuildWhisperOwner(false, true, false));
    }

    // `guild allow <name>`: the owner or a GM, for a party bot or hire, naming an online real player in a guild (for a
    // hire, the hirer's guild).
    {
        AllowFacts ok;
        ok.partyBot = true;
        ok.owner = true;
        ok.hasName = true;
        ok.targetOnline = true;
        ok.targetGuild = 77;
        assert(DecideAllow(ok) == AllowVerdict::Ok);
        AllowFacts f = ok;
        f.partyBot = false;
        assert(DecideAllow(f) == AllowVerdict::NotPartyBot);
        f = ok;
        f.owner = false;
        assert(DecideAllow(f) == AllowVerdict::NotOwner);
        f.gm = true;
        assert(DecideAllow(f) == AllowVerdict::Ok);
        f = ok;
        f.hasName = false;
        assert(DecideAllow(f) == AllowVerdict::MissingName);
        f = ok;
        f.targetOnline = false;
        assert(DecideAllow(f) == AllowVerdict::NotFound);
        f = ok;
        f.targetIsBot = true;
        assert(DecideAllow(f) == AllowVerdict::TargetIsBot);
        f = ok;
        f.targetGuild = 0;
        assert(DecideAllow(f) == AllowVerdict::TargetNoGuild);
        f = ok;
        f.botIsHire = true;
        f.hirersGuild = 78;
        assert(DecideAllow(f) == AllowVerdict::NotHirersGuild);
        f.hirersGuild = 77;
        assert(DecideAllow(f) == AllowVerdict::Ok);
        assert(std::string(AllowCode(AllowVerdict::NotHirersGuild)) == "not-hirers-guild");

        Whisper w = ParseGuildWhisper("guild allow Bob");
        assert(w.command == Command::Allow);
        assert(w.argument == "Bob");
    }

    // `guild join`: a party bot or hire has nothing standing and is pointed to `guild allow`; a free bot or owned alt
    // accepts a standing invite only into a guild that would take it (size and side are checked here too).
    {
        assert(DecideJoin(true, true, true) == JoinVerdict::UseAllow);
        assert(DecideJoin(false, false, false) == JoinVerdict::NoInvite);
        assert(DecideJoin(false, true, false) == JoinVerdict::Unacceptable);
        assert(DecideJoin(false, true, true) == JoinVerdict::Accept);
    }

    // The real party in a battleground: the original group, not the battleground raid.
    {
        int party = 1, bgRaid = 2, strangersParty = 3;
        int* bot = PickRealParty(&bgRaid, true, &party);
        assert(bot == &party);
        assert(PickRealParty(&bgRaid, true, &strangersParty) != bot);   // a stranger of the same battleground
        assert(PickRealParty(&party, false, static_cast<int*>(nullptr)) == bot); // a member who stayed outside it
        assert(PickRealParty(static_cast<int*>(nullptr), false, &party) == nullptr);
    }

    // A stale sender is never reused: a capture counts only for the guild its invite named. One captured for an
    // earlier invite to another guild is refused as stale before the sender is even looked at, so it cannot vouch
    // for the core's later invite; with no capture at all the invite has no sender.
    {
        assert(CaptureMatchesInvite(true, 42, 42));
        assert(!CaptureMatchesInvite(true, 41, 42));   // an older invite to another guild
        assert(!CaptureMatchesInvite(false, 42, 42));  // nothing captured (consumed, cleared, or never sent)
        assert(!CaptureMatchesInvite(true, 0, 42));    // an unreadable guild id never matches
        assert(!CaptureMatchesInvite(true, 0, 0));

        PartyInviteFacts f;
        f.captured = true;
        f.captureMatches = CaptureMatchesInvite(true, 41, 42);
        // Everything else would accept: an online party member of the invited guild.
        f.inviterOnline = true;
        f.botInGroup = true;
        f.sameGroup = true;
        f.inviterInGuild = true;
        f.acceptable = true;
        assert(DecidePartyBotInvite(f) == PartyInviteVerdict::StaleCapture);
        f.captured = false;
        f.captureMatches = CaptureMatchesInvite(false, 0, 42);
        assert(DecidePartyBotInvite(f) == PartyInviteVerdict::NoInviter);
    }

    return 0;
}
