"""The gathering node travel destination on ForeverCore (issue #302).

Free bots travel to a herb or ore node only when the host gathers on arrival (TortoiseBots.World.Professions = 1; the bot
brain cannot loot a node, UnportedFeatures GatheringLoot). The decisions are written against ForeverCore in
forever/src/host/TbHostTravelPurposes.cpp, the pure rule in host/travel/TbGatherTripPlan.h (run by
test_gather_trip_plan.cpp). As for the trainer (ClassTrainerSearch), ONE search serves the need's probe and the chooser.

Run:
  python3 -m unittest forever/tools/test_travel_gather_wiring.py
"""
import pathlib
import re
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]
HOST = (ROOT / "forever/src/host/TbHostTravelPurposes.cpp").read_text()
HOST_H = (ROOT / "forever/src/host/TbHostTravelPurposes.h").read_text()
CORE = (ROOT / "forever/src/host/travel/TbTravelCore.cpp").read_text()
VALUES = (ROOT / "ai/playerbot/strategy/values/TravelValues.cpp").read_text()
PLAN = (ROOT / "forever/src/host/travel/TbGatherTripPlan.h").read_text()
SEARCH = (ROOT / "forever/src/host/travel/TbGatherNodeSearch.h").read_text()
CHOOSER = (ROOT / "ai/playerbot/strategy/actions/ChooseTravelTargetAction.cpp").read_text()
MGR = (ROOT / "ai/playerbot/TravelMgr.cpp").read_text()
BOTMGR = (ROOT / "forever/src/TbBotMgr.cpp").read_text()
CONF = (ROOT / "forever/conf/tortoisebots.conf.dist").read_text()


def function(text, signature):
    fn = text[text.index(signature):]
    return fn[:fn.index("\n}\n")]


class TravelGatherWiring(unittest.TestCase):
    def test_node_purposes_come_from_the_lock_and_only_with_professions_on(self):
        body = function(HOST, "uint32_t GameObjectPurposes(GameObjectTemplate const& info)")
        self.assertIn("static bool const on = ProfessionsOn();", body)
        self.assertIn("if (!on || info.type != GAMEOBJECT_TYPE_CHEST)", body)
        self.assertIn("sLockStore.LookupEntry(info.GetLockId())", body)
        self.assertIn("lock->Type[i] == LOCK_KEY_SKILL", body)
        self.assertIn("GatherPurposeForLockSkill(uint32_t(SkillByLockType(LockType(lock->Index[i]))))", body)
        on = function(HOST, "bool ProfessionsOn()")
        self.assertIn('GetBoolDefault("TortoiseBots.World.Professions", false)', on)
        # The same key the host's free gather tick reads, default 0.
        self.assertIn('GetBoolDefault("TortoiseBots.World.Professions", false)', BOTMGR)
        self.assertRegex(CONF, r"\nTortoiseBots\.World\.Professions = 0\n")
        # The game-object loop of the native purpose map adds them; the loader builds GatherTravelDestination from them.
        go_loop = CORE[CORE.index("for (auto const& [entry, info] : sObjectMgr->GetGameObjectTemplates())"):]
        go_loop = go_loop[:go_loop.index("return out;")]
        self.assertIn("purpose |= tbhost::travel::GameObjectPurposes(info);", go_loop)
        load = MGR[MGR.index("for (auto const& [entry, purpose] : tbhost::travel::PurposeMap())"):]
        self.assertRegex(load[:2500], r"case TravelDestinationPurpose::GatherMining:\s*\n\s*case TravelDestinationPurpose::GatherHerbalism:[^;]*AddDestination<GatherTravelDestination>")

    def test_need_and_chooser_run_the_same_node_search(self):
        search = function(HOST, "ai::PartitionedTravelList GatherNodeSearch(")
        self.assertIn("sTravelMgr.GetPartitions(center, ai::travelPartitions, info, purpose, {}, true, window)", search)
        window = function(HOST, "float GatherRequestWindow(bool masterless)")
        self.assertIn("return masterless ? kGatherRequestWindowYd : 10000.0f;", window)
        execute = CHOOSER[CHOOSER.index("bool RequestTravelTargetAction::Execute(Event& event)"):]
        execute = execute[:execute.index("SetStatus(TravelStatus::TRAVEL_STATUS_PREPARE)")]
        branch = execute[execute.index("if (actionPurpose == TravelDestinationPurpose::GatherMining || actionPurpose == TravelDestinationPurpose::GatherHerbalism)"):]
        branch = branch[:branch.index("else")]
        self.assertIn("tbhost::travel::GatherRequestWindow(masterless)", branch)
        self.assertIn("return tbhost::travel::GatherNodeSearch(center, travelInfo, (uint32)purpose, gatherWindow);", branch)
        self.assertNotIn("GetPartitions(", branch)
        self.assertIn("WorldPosition center = event.GetOwner() ? event.GetOwner() : (GetMaster() ? GetMaster() : bot);", execute)
        self.assertIn("bool const masterless = sRandomBotFacade.IsFreeBot(bot) && !ai->HasRealPlayerMaster();", execute)
        need = function(HOST, "bool PurposeNeeded(PlayerbotAI* ai, Player* bot, uint32_t purpose, ai::TravelProbeCache& nodeProbe)")
        probe = need[need.index("nodeProbe.Get("):]
        self.assertIn("GatherNodeSearch(ai::WorldPosition(bot), info, purpose,", probe)
        self.assertIn("GatherRequestWindow(facts.freeBot && !facts.realPlayerMaster)", probe)
        self.assertNotIn("GetDestinations(", need)
        self.assertNotIn("GetPartitions(", need)

    def test_probe_counts_only_nodes_the_pick_takes(self):
        # Issue #460 (1): the probe uses the pick's own-memory gates, so it never approves a node the pick then drops.
        need = function(HOST, "bool PurposeNeeded(PlayerbotAI* ai, Player* bot, uint32_t purpose, ai::TravelProbeCache& nodeProbe)")
        self.assertIn("GatherProbePointAccepted(node->IsActive(bot, info),", need)
        self.assertIn("ai->IsEmptyGatherSpot(position->GetMapId(), position->getX(), position->getY(), now)", need)
        self.assertIn("ai->IsErrandParked(purpose, node->GetEntry(), now)", need)
        self.assertIn("return active && !emptySpotRemembered && !errandParked;", PLAN)
        pick = CHOOSER[CHOOSER.index("ai->IsEmptyGatherSpot(position->GetMapId(), position->getX(), position->getY(), WorldTimer::getMSTime())") - 600:]
        self.assertIn("ai->IsErrandParked((uint32)destination->GetPurpose(),", CHOOSER)
        self.assertIn("IsEmptyGatherSpot", pick[:800])

    def test_need_order_and_facts(self):
        need = function(HOST, "bool PurposeNeeded(PlayerbotAI* ai, Player* bot, uint32_t purpose, ai::TravelProbeCache& nodeProbe)")
        cheap = need.index("if (!GatherTripWorthProbing(facts))")
        probe = need.index("facts.nodeInReach = nodeProbe.Get(")
        self.assertLess(cheap, probe)
        self.assertIn("facts.freeBot = sRandomBotFacade.IsFreeBot(bot);", need)
        self.assertIn("facts.realPlayerMaster = ai->HasRealPlayerMaster();", need)
        self.assertIn("facts.professionsOn = ProfessionsOn();", need)
        self.assertIn("std::min<uint32_t>(bot->GetMaxSkillValue(skill), bot->GetMaxSkillValueForLevel())", need)
        self.assertIn("return GatherTripNeeded(facts);", need)
        self.assertIn("return GatherTripWorthProbing(f) && f.nodeInReach;", PLAN)

    def test_value_reads_the_host_first(self):
        body = function(VALUES, "bool NeedTravelPurposeValue::Calculate()")
        host = body.index("tbhost::travel::PurposeNeeded(ai, bot, purpose, activeNodeProbe)")
        compat = body.index("return TravelPurposeNeedCompat(ai, getQualifier(), activeNodeProbe);")
        self.assertLess(host, compat)
        self.assertIn("std::strtoul(getQualifier().c_str(), nullptr, 10)", body)

    def test_purpose_bits_are_pinned(self):
        self.assertIn('static_assert(kGatherMiningPurpose == uint32_t(ai::TravelDestinationPurpose::GatherMining)', HOST)
        self.assertIn('static_assert(kGatherHerbalismPurpose == uint32_t(ai::TravelDestinationPurpose::GatherHerbalism)', HOST)
        self.assertIn('kSkillMining == uint32_t(SKILL_MINING) && kSkillHerbalism == uint32_t(SKILL_HERBALISM)', HOST)

    def test_no_boss_no_ah_no_mail_here(self):
        # Boss is stopped (can fight boss needs a party; free bots are solo). AH and mailbox are another member's work.
        for text in (HOST, PLAN, SEARCH):
            self.assertNotIn("TravelDestinationPurpose::Boss", text)
            self.assertNotIn("TravelDestinationPurpose::AH", text)
            self.assertNotIn("TravelDestinationPurpose::Mail", text)
        self.assertNotIn("compat", SEARCH.lower().replace("compatible", ""))


if __name__ == "__main__":
    unittest.main()
