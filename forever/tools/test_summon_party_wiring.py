"""`.bot summon` into an instance (#842, review of PR #844): the party change is made only by a summon that goes ahead.

The rule is pure (forever/src/host/TbSummonPartyPure.h) and is driven through every fact set by
forever/tools/test_summon_party.cpp, which this file compiles and runs, also against mutants of the header. The glue pins below
hold the order the rule relies on:

  * HandleSummon asks the rule before the summon service, and changes no party itself (no Ungroup, GroupWith or claim);
  * h4::TeleportBotNextTo makes the join after every other check of the teleport, takes it back on each refusal after it (the
    core's entry check, Player::TeleportTo), and binds the master and claims the copy only after the teleport started;
  * BotMgr's staged join never moves a bot that is in a party, binds nothing, and its undo takes the bot out of a party it made.

Run: python3 -m unittest forever/tools/test_summon_party_wiring.py
"""
import pathlib
import re
import subprocess
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
SRC = ROOT / "forever" / "src"
HEADER = SRC / "host" / "TbSummonPartyPure.h"
TEST = ROOT / "forever" / "tools" / "test_summon_party.cpp"


def read(path):
    return path.read_text(encoding="utf-8")


def function_body(text, signature_regex):
    m = re.search(signature_regex, text)
    if not m:
        raise AssertionError(f"signature not found: {signature_regex}")
    depth, i = 1, m.end()
    while depth:
        c = text[i]
        depth += c == "{"
        depth -= c == "}"
        i += 1
    return text[m.end():i - 1]


def run_unit(header_text):
    """Compile the unit test against `header_text`; (passed, output)."""
    with tempfile.TemporaryDirectory() as tmp:
        holder = pathlib.Path(tmp) / "host"
        holder.mkdir(parents=True)
        (holder / "TbSummonPartyPure.h").write_text(header_text)
        exe = pathlib.Path(tmp) / "test_summon_party"
        built = subprocess.run(["g++", "-std=c++17", "-O0", "-Wall", "-Wextra", "-I", tmp, str(TEST), "-o", str(exe)],
                               capture_output=True, text=True)
        if built.returncode != 0:
            return False, built.stderr
        ran = subprocess.run([str(exe)], capture_output=True, text=True)
        return ran.returncode == 0, ran.stdout


MUTANTS = [
    ("pull-out-of-other-party", "if (f.botHasGroup && !f.botInCallersGroup)", "if (false)"),
    ("enter-foreign-copy", "if (f.instanceOwned && !f.instanceOwnedByCallersGroup)", "if (false)"),
    ("claim-owned-copy", "plan.claim = !f.instanceOwned;", "plan.claim = true;"),
    ("no-join", "plan.join = !f.botInCallersGroup;", "plan.join = false;"),
    ("gm-bot-joins", "if (!f.destInstanceable || f.botIsGameMaster)", "if (!f.destInstanceable)"),
]


class SummonPartyRule(unittest.TestCase):
    def test_unit_passes(self):
        ok, out = run_unit(read(HEADER))
        self.assertTrue(ok, out)
        self.assertIn(" 0 failed", out)

    def test_unit_kills_every_mutant(self):
        header = read(HEADER)
        for name, original, mutant in MUTANTS:
            with self.subTest(mutant=name):
                self.assertEqual(header.count(original), 1, f"{name}: anchor not unique")
                ok, _ = run_unit(header.replace(original, mutant, 1))
                self.assertFalse(ok, f"mutant {name} survived the unit test")


class SummonPartyWiring(unittest.TestCase):
    TELEPORT = r"TeleportResult TeleportBotNextTo\(Player\* source, Player\* dest, bool revive, Rec& rec,[^)]*bool joinDestParty\)\s*\{"
    SUMMON = r"bool HandleSummon\(Player\* player, Caller const& caller, OwnerScope const& scope, std::string_view tail\)\s*\{"

    def test_handler_asks_the_rule_first_and_moves_no_party(self):
        body = function_body(read(SRC / "host" / "player" / "TbPlayerCmd.cpp"), self.SUMMON)
        for gone in ("Ungroup(", "GroupWith(", "TrySetOwningGroup(", "JoinPartyStaged("):
            self.assertNotIn(gone, body)                                   # the handler changes no party itself
        plan = body.index("h4::PlanSummonParty(")
        self.assertIn("plan.Refused()", body)
        self.assertLess(plan, body.index("RequestGroupSummon("))            # before the service (which may raise the bot)
        self.assertLess(plan, body.index("h4::TeleportBotNextTo("))
        self.assertIn("party.botInCallersGroup = inCallersParty;", body)
        self.assertIn("/*joinDestParty*/ true", body[body.index("RequestGroupSummon("):])
        tele = body[body.index("h4::TeleportBotNextTo("):]
        self.assertIn("/*joinDestParty*/ true", tele[:tele.index(";")])

    def test_service_passes_the_join_through(self):
        cpp = read(SRC / "host" / "TbHostSummon.cpp")
        self.assertIn("conditions.allowMasterDead, joinDestParty);", cpp)
        self.assertIn("allowDeadDestination, true,\n        joinDestParty);", cpp)
        # The group-accept route keeps the old rule (no join).
        flow = read(SRC / "host" / "TbHostSummonFlow.cpp")
        self.assertIn("RequestGroupSummon(inviter, bot, conditions);", flow)

    def test_teleport_joins_after_every_check_and_undoes_on_refusal(self):
        body = function_body(read(SRC / "host" / "TbH4.cpp"), self.TELEPORT)
        plan = body.index("PlanSummonParty(facts)")
        join = body.index("JoinPartyStaged(")
        self.assertLess(plan, join)
        # Every refusal of the teleport's own checks comes before the join ...
        before = body[:join]
        for code in ('"bad-target"', '"teleporting"', '"in-flight"', '"in-combat"', '"dead"', '"already-on-map"', "partyPlan.code"):
            self.assertIn(code, before)
        # ... the join's own failure leaves nothing (JoinParty disbands a party it made) ...
        after = body[join:]
        first = after.index("return refuse(")
        self.assertIn("if (!error.empty())", after[:first])
        # ... and every later refusal takes the join back first.
        rest = after[first + len("return refuse("):]
        segments = rest.split("return refuse(")[:-1]                       # the text leading up to each later refusal
        self.assertGreaterEqual(len(segments), 2)                            # the entry check and Player::TeleportTo
        for segment in segments:
            self.assertIn("UndoStagedJoin(staged)", segment[-400:], "a refusal after the join does not undo it")
        # The binding and the claim follow only a teleport that started.
        started = body.index("if (!started)")
        commit = body.index("CommitStagedJoin(staged)")
        claim = body.index("TrySetOwningGroup(")
        self.assertLess(started, commit)
        self.assertLess(started, claim)
        self.assertLess(body.index("source->TeleportTo(destination"), commit)
        self.assertEqual(body.count("TrySetOwningGroup("), 1)
        self.assertIn("if (partyPlan.claim)", body)

    def test_staged_join_never_moves_a_grouped_bot_and_binds_nothing(self):
        cpp = read(SRC / "TbBotMgr.cpp")
        join = function_body(cpp, r"std::string BotMgr::JoinPartyStaged\([^)]*\)\s*\{")
        self.assertIn("if (bot->GetGroup())", join)
        self.assertNotIn("RemoveFromGroup", join)
        self.assertNotIn("BindMaster", join)
        self.assertIn("JoinParty(bot, master, allowRaid)", join)
        undo = function_body(cpp, r"void BotMgr::UndoStagedJoin\([^)]*\)\s*\{")
        self.assertIn("bot->RemoveFromGroup()", undo)
        self.assertIn("RemovePlayerFlag(PLAYER_FLAGS_GROUP_LEADER)", undo)
        self.assertIn("ConvertToGroup()", undo)
        self.assertNotIn("BindMaster", undo)
        commit = function_body(cpp, r"void BotMgr::CommitStagedJoin\([^)]*\)\s*\{")
        self.assertIn("BindMaster(itr->second, staged.master)", commit)


if __name__ == "__main__":
    unittest.main()
