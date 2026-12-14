// g++ -std=c++20 -Iforever/src forever/tools/test_ext_legacy.cpp && ./a.out
#include "host/ext/TbExtBuildPure.h"
#include "host/ext/TbExtLegacyFinderPure.h"
#include "host/ext/TbExtLegacyOrdersPure.h"
#include "host/ext/TbExtLegacyPure.h"
#include "host/ext/TbExtLegacyTacticsPure.h"

#include <cstdio>

using namespace TortoiseBots::ext::legacy;

static int failed = 0, checks = 0;
#define CHECK(x) do { ++checks; if (!(x)) { ++failed; std::printf("FAIL line %d: %s\n", __LINE__, #x); } } while (0)

int main()
{
    CHECK(Escape("a|b\\c\nd") == "a\\pb\\\\c d");
    CHECK((Split("a\\pb|c\\\\|") == Fields{ "a|b", "c\\", "" }));
    CHECK((Split("") == Fields{ "" }));
    CHECK((Split(Join({ "x|y", "", "\\p" })) == Fields{ "x|y", "", "\\p" }));

    Frame f;
    CHECK(ParseFrame("1|0000002a|1|1|PING|0|addon", f));
    CHECK(f.seq == 42 && f.part == 1 && f.parts == 1 && f.type == "PING" && f.payload == "0|addon");
    CHECK(ParseFrame("1|7ffffffe|2|3|SELF|", f) && f.payload.empty());
    for (char const* bad : { "", "1|", "2|1|1|1|PING|", "1|0|1|1|PING|", "1|1|0|1|PING|", "1|1|2|1|PING|", "1|1|1|99|PING|", "1|1|1|1||",
             "1|1|1|1|ping|", "1|g|1|1|PING|", "1|1|1|1|PING", "1|123456789|1|1|PING|" })
        CHECK(!ParseFrame(bad, f));

    // A long answer comes back whole, and no part cuts a character.
    std::string text;
    for (int i = 0; i < 150; ++i)
        text += i % 3 ? "\xC3\xA4" : "\xED\x95\x9C";
    std::vector<std::string> const frames = Frames(7, "ROSTER_RESP", text);
    CHECK(frames.size() == 2);
    Assembler box;
    std::string type, body;
    for (std::size_t i = 0; i < frames.size(); ++i)
    {
        CHECK(frames[i].size() <= 250);
        CHECK(ParseFrame(frames[i], f));
        CHECK((static_cast<unsigned char>(f.payload.front()) & 0xC0) != 0x80);
        CHECK(box.Add(f, 100, type, body) == (i + 1 == frames.size()));
    }
    CHECK(type == "ROSTER_RESP" && body == text);
    CHECK(Frames(1, "PONG", "").size() == 1 && Frames(1, "PONG", "").front() == "1|00000001|1|1|PONG|");

    // Out of order, repeated, stale and flooding parts.
    Assembler slow;
    CHECK(!slow.Add({ 5, 2, 2, "CMD", "b" }, 1000, type, body));
    CHECK(!slow.Add({ 5, 2, 2, "CMD", "x" }, 1000, type, body));
    CHECK(slow.Add({ 5, 1, 2, "CMD", "a" }, 1001, type, body) && body == "ab");
    CHECK(!slow.Add({ 6, 1, 2, "CMD", "a" }, 1000, type, body));
    CHECK(!slow.Add({ 6, 2, 2, "CMD", "b" }, 1000 + kOpenMs, type, body));
    Assembler flood;
    for (std::uint32_t i = 1; i <= kMaxOpen; ++i)
        CHECK(!flood.Add({ i, 1, 2, "CMD", "a" }, 0, type, body));
    CHECK(!flood.Add({ 99, 1, 2, "CMD", "a" }, 0, type, body) && !flood.Add({ 99, 2, 2, "CMD", "b" }, 0, type, body));
    CHECK(flood.Add({ 1, 2, 2, "CMD", "b" }, 0, type, body));

    CHECK(FindGmWord("status") && FindGmWord("wipefleet") && !FindGmWord("self") && !FindGmWord("delete"));
    CHECK(ChangedFeatures(0x7FFFFFFFu, 0x80000000u) == 0x7FFFFFFFu);
    CHECK(ChangedFeatures(5, 0x80000005u) == 0 && ChangedFeatures(0b101, 0b001) == 0b100);

    // Every button of the old bots panel has its order.
    for (char const* word : { "pull", "pull back", "attack", "disengage", "follow", "stay", "hold", "come", "rally here", "fall back", "resume",
             "flee", "release", "lead on", "lead pause", "go", "lead off", "ignore target", "ignore clear", "defensive", "aggressive", "passive",
             "repair", "sell junk", "loot", "loot all", "quests", "accept", "accept all", "turn in", "share", "abandonall", "who", "stats", "gear",
             "summon", "use altar", "use brazier", "use lever", "use orb", "use summoning", "formation circle", "formation arrow", "formation line", "formation wedge",
             "formation column", "formation none", "spacing tight", "spacing close", "spacing spread", "distance 8", "place circle normal here all",
             "place follow tanks", "main tank", "set main tank", "clear tanks", "assign list", "assign clear", "assign Bob skull kill", "cc on", "cc off",
             "cc fear on", "tactics: adds first", "tactics: boss first", "tactics: any order", "tactics: tank here", "tactics: no aoe", "tactics: aoe ok",
             "tactics: clear", "tactics", "mount", "dismount", "sit", "stand", "interrupt", "aoe on", "aoe off", "max dps", "save mana", "normal",
             "craft water x20", "craft food x20", "craft list", "train", "buyfood", "buypot", "buybandage", "focus heal me", "focus heal off", "pet off",
             "pet on", "stealth off", "stealth on", "gather on", "gather off", "gather_all on", "gather_all off", "hearth", "rc", "gear t1", "equip upgrades" })
        CHECK(ReadOrder(word).what != Do::None);
    CHECK(ReadOrder("hello all").what == Do::None && ReadOrder("").what == Do::None && ReadOrder("pull yourself together").what == Do::None);
    CHECK(ReadOrder("  Assign  list ").what == Do::AssignList);
    CHECK(ReadOrder("Assign Bob Skull kill").arg == "Bob Skull kill");
    CHECK(ReadOrder("use Altar of Storms").arg == "use Altar of Storms" && ReadOrder("use summoning").arg == "use summoning" && ReadOrder("use").what == Do::None);
    CHECK(ReadOrder("craft water x20").arg == "water 20" && ReadOrder("PLACE Circle").arg == "place circle");
    std::string line = "all: abandonall";
    CHECK(StripAll(line) && line == "abandonall" && !StripAll(line));
    CHECK(PartyLineIsOurs(ReadOrder("go"), false) && !PartyLineIsOurs(ReadOrder("follow"), false) && PartyLineIsOurs(ReadOrder("follow"), true));
    for (char const* word : { "circle", "arrow", "line", "wedge", "column", "none" })
        CHECK(!FormationName(word).empty());
    CHECK(FormationName("pile").empty() && SpacingYards("spread") > SpacingYards("close") && SpacingYards("x") == 0.0f);
    CHECK(ReadCc("on").ok && ReadCc("on").allow && ReadCc("on").kind.empty() && !ReadCc("off").allow);
    CHECK(ReadCc("fear off").ok && ReadCc("fear off").kind == "fear" && !ReadCc("fear off").allow);
    CHECK(ReadOrder("yes fear").arg == "fear on" && ReadOrder("No Sheep").arg == "sheep off" && ReadOrder("yes please").what == Do::None);
    CHECK(ReadCc("allow sheep").allow && ReadCc("allow sheep").kind == "sheep" && !ReadCc("moon").ok && !ReadCc("on off").ok);
    AssignOrder const assign = ReadAssign("Bob skull tank");
    CHECK(assign.icon == 7 && assign.name == "Bob" && assign.role == "tank");
    CHECK(ReadAssign("Bob pile tank").icon == -1 && ReadAssign("Bob skull").icon == -1 && ReadAssign("Bob skull heal").icon == -1);

    // dungeon finder
    for (DungeonRow const& row : kDungeons)
    {
        CHECK(FindDungeon(row.word) == &row && row.minLevel <= row.maxLevel && row.map && row.entrance);
        CHECK(DungeonOfMap(row.map) && DungeonOfMap(row.map)->map == row.map);
    }
    CHECK(!FindDungeon("x") && !DungeonOfMap(1));
    for (std::uint32_t level = 1; level <= 60; ++level)
        CHECK(!DungeonsForLevel(level).empty());
    CHECK(DungeonsForLevel(1).front()->word == "rfc");
    for (DungeonRow const* row : DungeonsForLevel(60))
        CHECK(row->size == 5 && row->maxLevel == 60);
    CHECK((MissingRoles({ kDamage }, 5) == std::vector<std::uint8_t>{ kTank, kHealer, kDamage, kDamage }));
    CHECK((MissingRoles({ kTank, kHealer, kDamage, kDamage }, 5) == std::vector<std::uint8_t>{ kDamage }));
    CHECK(MissingRoles({ kTank, kDamage, kDamage, kDamage, kDamage }, 5).empty() && MissingRoles({ kTank }, 10).size() == 9);
    CHECK(OneRole(kTank | kDamage) == kDamage && OneRole(kTank) == kTank && OneRole(0) == kDamage && RoleOfWord("healer") == kHealer && !RoleOfWord("mage"));

    // boss tactics
    BossPlan plan, copy;
    CHECK(plan.Empty() && ApplyTactic(plan, "adds first") && ApplyTactic(plan, "no aoe") && !ApplyTactic(plan, "dance"));
    CHECK(ApplyTactic(plan, "tank here"));
    plan.map = 409;
    plan.x = -12.5f;
    CHECK(ReadPlan(WritePlan(plan), copy) && copy.order == KillOrder::Adds && copy.noAoe && copy.spot && copy.map == 409 && copy.x == -12.5f);
    CHECK(ApplyTactic(plan, "clear") && plan.Empty() && !ReadPlan("", copy) && !ReadPlan("9 0 0 0 0 0 0", copy));

    // talent links
    namespace build = TortoiseBots::ext::build;
    build::Points points;
    CHECK(build::ReadLink("learn https://www.wowhead.com/forever/talent-calc/warrior/vkndmh302-05_t0x", 1, points) == build::Read::Ok);
    CHECK((points == build::Points{ { 3, 0, 2 }, { 0, 5 } }));
    CHECK(build::ReadLink("wowhead.com/forever/talent-calc/warrior/v25-1", 1, points) == build::Read::Ok && build::WriteDigits(points) == "5-1");
    CHECK(build::ReadLink("wowhead.com/forever/talent-calc/mage/5", 1, points) == build::Read::OtherClass);
    CHECK(build::ReadLink("wowhead.com/forever/talent-calc/warrior", 1, points) == build::Read::Broken);
    CHECK(build::ReadLink("hello", 1, points) == build::Read::NoLink);
    CHECK(build::ReadDigits("5-1-2-3", points) == build::Read::Broken && build::ReadDigits("00", points) == build::Read::Broken);
    build::Points const mine = { { 1 }, { 5, 3 }, { 0, 0 } };
    CHECK(build::WriteDigits(mine) == "1-53" && build::MainTab(mine) == 1);
    CHECK(build::ReadLink(build::WriteLink(8, mine), 8, points) == build::Read::Ok && build::WriteDigits(points) == "1-53");
    auto const tree = build::Sorted({ { 12, 1, 1, 0, 3 }, { 11, 1, 0, 2, 5 }, { 1, 0, 0, 0, 2 }, { 21, 2, 0, 0, 1 }, { 9, 7, 0, 0, 1 } });
    CHECK(build::Steps(mine, tree).empty());          // two talents asked of a tab with one
    CHECK((build::Steps({ { 1 }, { 5, 3 } }, tree) == std::vector<std::uint32_t>{ 11, 11, 11, 11, 11, 12, 12, 12, 1 }));
    CHECK(build::Steps({ { 3 } }, tree).empty());

    PlaceResult put = ReadPlaceAnswer({ "cmd-begin", "cmd bot=A verb=place status=refused code=unreachable", "cmd-end count=5 records=5 verb=place lead=A bots=4 placed=2 refused=2" });
    CHECK(put.done == 2 && put.refused == 2 && !put.released && !put.rally && put.error.empty());
    put = ReadPlaceAnswer({ "cmd-end count=5 records=5 verb=resume bots=4 released=4 refused=0" });
    CHECK(put.done == 4 && put.released);
    put = ReadPlaceAnswer({ "cmd-end count=1 records=1 verb=rally set=1" });
    CHECK(put.rally && !put.released);
    put = ReadPlaceAnswer({ "error code=not-bound cmd=cmd msg=you%20have%20no%25" });
    CHECK(put.error == "you have no%");

    std::printf("%d checks, %d failed\n", checks, failed);
    return failed ? 1 : 0;
}
