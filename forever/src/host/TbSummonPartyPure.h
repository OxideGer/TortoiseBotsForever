#pragma once

// `.bot summon` into an instance (#842): which party change the summon needs, decided before anything is changed. Pure: no core types,
// tested by forever/tools/test_summon_party.cpp. The live facts are read by h4::TeleportBotNextTo (TbH4.cpp), which asks this rule
// after every other check of the teleport, and by HandleSummon (TbPlayerCmd.cpp), which asks it first so a refusal comes before the
// summon service touches the bot.
//
// The core lets a character into an instance only through the party that owns the copy (InstanceMap::CannotEnter, the owning-group
// test), and sends a character that is not in that party back out after 60 s (Player::CheckInstanceValidity). So a summon into an
// instance may need two changes:
//   * join:  the bot, in no party, joins the caller's party (a party is made for a caller who has none);
//   * claim: a copy no party owns (the caller entered it alone) is claimed for the caller's party.
// Neither is ever made on the way to a refusal: TeleportBotNextTo makes the join just before Player::TeleportTo (the core's entry
// check reads the party, so it cannot come later) and takes it back when the entry check or the teleport refuses; the master binding
// and the claim follow only a teleport that started.
//
// A bot in another party is never pulled out of it: that summon is refused `in-other-group`. A copy owned by a party the caller is not
// in is refused `not-in-group` (the core would refuse it at the worldport ack and send the bot home).

namespace TortoiseBots
{
namespace h4
{
struct SummonPartyFacts
{
    bool destInstanceable = false;            // the caller (the landing side) stands in a dungeon or raid copy
    bool botIsGameMaster = false;             // a GM may enter any copy: no party change
    bool callerHasGroup = false;
    bool botHasGroup = false;
    bool botInCallersGroup = false;           // both in the same party (implies callerHasGroup and botHasGroup)
    bool instanceOwned = false;               // the copy has an owning party
    bool instanceOwnedByCallersGroup = false; // ... and it is the caller's party (implies callerHasGroup)
};

struct SummonPartyPlan
{
    char const* code = "";   // empty = go ahead; else the refusal code
    char const* text = "";
    bool join = false;       // the bot joins the caller's party just before the teleport
    bool claim = false;      // the caller's party claims the copy once the teleport started
    bool Refused() const { return code[0] != '\0'; }
};

inline SummonPartyPlan PlanSummonParty(SummonPartyFacts const& f)
{
    SummonPartyPlan plan;
    if (!f.destInstanceable || f.botIsGameMaster)
        return plan;
    if (f.botHasGroup && !f.botInCallersGroup)
    {
        plan.code = "in-other-group";
        plan.text = "the bot is in another party: it must leave that party before it can be summoned into your instance";
        return plan;
    }
    if (f.instanceOwned && !f.instanceOwnedByCallersGroup)
    {
        plan.code = "not-in-group";
        plan.text = "the instance you stand in belongs to another party: the core would refuse the bot and send it home";
        return plan;
    }
    plan.join = !f.botInCallersGroup;
    plan.claim = !f.instanceOwned;
    return plan;
}
} // namespace h4
} // namespace TortoiseBots
