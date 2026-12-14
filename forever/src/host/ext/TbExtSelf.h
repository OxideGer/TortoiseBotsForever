// The assistance of a real player's own character: the live side of TbExtSelfPure.h. A player with assistance stays a player:
// nothing here registers it with the bot manager or gives it an engine. The state is keyed by guid, lives for the session and
// holds no Player*. Everything runs on the world thread but NoteInput (TbExtSelf.cpp), which has its own lock.
#pragma once

#include "host/ext/TbExtSelfPlanPure.h"
#include "host/ext/TbExtSelfPure.h"
#include "host/ext/TbExtSelfRotationPure.h"

#include "Define.h"
#include "ObjectGuid.h"

#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

class Group;
class Player;
class SpellInfo;
class Unit;

namespace TortoiseBots::ext::self
{
// What the raid plan says to one character; empty without a plan.
struct PlanView
{
    bool active = false;
    uint32 at = 0;
    HealDuty duty;
    std::string focus;         // a tank's name or G13
    std::string rule;          // soak, front, hold, freeze or a creature entry
    ObjectGuid priority;       // the enemy to go for without a selection
    bool freeze = false;
    bool noStep = false;
    std::vector<ObjectGuid> spare;      // no new attacks on these
    std::vector<ObjectGuid> noMelee;
    std::vector<ObjectGuid> noSpell;
    std::vector<uint32> keepAuras;
    std::vector<uint32> cleanseNow;
};

struct State
{
    Settings set;
    uint32 nextTick = 0;
    uint32 stillSince = 0;
    uint32 combatSince = 0;            // 0: out of combat
    // The spellbook by English name, ranks ascending; rebuilt when its size or the level changes.
    std::unordered_map<std::string_view, std::vector<uint32>> book;
    std::size_t bookSize = 0;
    uint8 bookLevel = 0;
    uint8 tree = 0;
    std::unordered_map<uint32, uint32> blockedUntil;   // spell the core refused a moment ago
    uint32 gcdSpell = 0;
    uint32 nextBuff = 0;
    uint32 nextCure = 0;
    uint32 nextStep = 0;
    uint32 nextItem = 0;
    uint32 nextTrinket = 0;
    uint32 nextReply = 0;              // why a key press did nothing, said now and then
    ObjectGuid offered;                // the member a resurrection went to
    uint32 offeredUntil = 0;
    ObjectGuid window;                 // the creature whose window was opened for this selection
    bool ownShoot = false;
    ObjectGuid noSwing;                // the player ended the auto attack on it
    uint8 form = 0;                    // the core's shapeshift form at the last tick
    bool ownForm = false;              // the next change of it is ours
    uint32 formHoldUntil = 0;          // the player chose a stance or form: it stays for a while
    PlanView plan;
};

// TbExtSelf.cpp
bool SelfEnabled();
uint32 Now();
State* Find(ObjectGuid const& guid);          // null: never used the assistance in this session
State const* Attached(Player const* player);  // null: no assistance running
bool German(Player const* player);
// One command of the older panel (TbExtLegacy.cpp). Returns the error code, empty when done; `text` says it in the player's
// language and `now` is the state afterwards.
std::string RunPanel(Player* player, std::string_view command, Settings& now, std::string& text);
// The cast our own step started, so that manual input may end it.
void NoteOwnCast(Player* player);

// TbExtSelfRotation.cpp
Role RoleOf(Player* player, State const* state);
void RefreshBook(Player* player, State& state);
SpellInfo const* Known(State const& state, std::string_view spell);
std::vector<uint32> const* Ranks(State const& state, std::string_view spell);
bool HasNamedAura(Unit const* unit, std::string_view names);
// One cast through every check of the core. `target` null: the spell needs none.
bool TryCast(Player* player, State& state, SpellInfo const* info, Unit* target, bool ground = false);
// The ready interrupt of a member that reaches `target`; null: none.
SpellInfo const* ReadyInterrupt(Player* player, State const& state, Unit* target);
// One step; true when something was cast or started.
bool Step(Player* player, State& state, Settings const& set, bool press);
Unit* EnemyOf(Player* player, State const& state, std::uint32_t features, Role role, bool press);

// TbExtSelfPlan.cpp
void RefreshPlan(Player* player, State& state);
ObjectGuid KickLeadOf(Player* player, Unit* target);
bool SharesKicks(Settings const& set);
GroupView ViewGroup(Player* player, State& state);
bool IsTankMember(Player* member);

// TbExtSelfActions.cpp
// The opt-in actions: potions, food, short steps, facing, windows. True when the step is used up.
bool OptInActions(Player* player, State& state, std::uint32_t features, Unit* enemy);
bool UseTrinkets(Player* player, State& state);
bool PullOnce(Player* player);

// TbExtSelfProfiles.cpp
using ProfileAnswer = void (*)(Player* player, std::string const& request, std::string_view kind, std::string const& body);
void ProbeProfiles();
void PollProfiles();
// `request` is the panel's sequence number, empty for chat; `answer` runs later on the world thread, never for a player gone.
void RunProfile(Player* player, State& state, Outcome const& out, std::string request, ProfileAnswer answer);
}
