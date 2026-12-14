// The order words of the older panels and what this server does for each, without the core. One table serves every way an order
// comes in: the hidden group message, a party line, a whisper to one bot and the bot window. The live half is
// TbExtLegacyOrders.cpp. Tested standalone by forever/tools/test_ext_legacy.cpp.
#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace TortoiseBots::ext::legacy
{
enum class Do : std::uint8_t
{
    None,          // not a word of the panels
    Target,        // the action executor with the player's target: attack, pull
    Each,          // the action executor, every bot by name
    Strategy,      // engine strategies: "nc +a,-b;co +c"
    Engine,        // one engine action now
    Tell,          // the engine's own chat word
    Place,         // the placement commands: place, rally here, fall back, resume
    Run,           // the dungeon run
    Summon,
    Stance, Ignore, IgnoreClear, Spacing, Distance, Formation,
    Cc, MainTank, ClearTanks, Assign, AssignList, AssignClear,
    Tactics, Gear, GearText, Share, Mount, Dismount, Sit, Stand, HealMe, Object, Conjure, CraftList, Shop, GatherAll,
};

struct Order
{
    Do what = Do::None;
    std::string arg;
};

struct WordRow
{
    std::string_view word;
    Do what;
    std::string_view arg;
};

inline constexpr WordRow kWords[] = {
    // fight
    { "pull", Do::Target, "pull" },
    { "pull back", Do::Target, "pullback" },
    { "attack", Do::Target, "attack" },
    { "kill", Do::Target, "attack" },
    { "disengage", Do::Each, "stop" },
    { "stop", Do::Each, "stop" },
    { "interrupt", Do::Each, "interrupt" },
    { "aoe on", Do::Each, "aoe on" },
    { "aoe off", Do::Each, "aoe off" },
    // place
    { "follow", Do::Each, "follow" },
    { "stay", Do::Each, "stay" },
    { "hold", Do::Each, "guard" },
    { "flee", Do::Each, "flee" },
    { "release", Do::Each, "release" },
    { "come", Do::Summon, "" },
    { "summon", Do::Summon, "" },
    { "rally here", Do::Place, "rally here" },
    { "fall back", Do::Place, "fallback" },
    { "retreat", Do::Place, "fallback" },
    { "resume", Do::Place, "resume" },
    // dungeon lead
    { "lead on", Do::Run, "on" },
    { "lead pause", Do::Run, "pause" },
    { "lead off", Do::Run, "stop" },
    { "go", Do::Run, "resume" },
    { "ignore target", Do::Ignore, "" },
    { "ignore clear", Do::IgnoreClear, "" },
    { "defensive", Do::Stance, "defensive" },
    { "aggressive", Do::Stance, "aggressive" },
    { "passive", Do::Stance, "passive" },
    // vendor, loot, quests
    { "repair", Do::Each, "repair" },
    { "sell junk", Do::Each, "sell" },
    { "loot", Do::Each, "loot on" },
    { "loot all", Do::Tell, "ll all" },
    { "quests", Do::Tell, "quests" },
    { "accept", Do::Tell, "accept *" },
    { "accept all", Do::Tell, "accept *" },
    { "turn in", Do::Tell, "talk" },
    { "share", Do::Share, "" },
    { "abandonall", Do::Tell, "drop all" },
    { "who", Do::Tell, "who" },
    { "stats", Do::Tell, "stats" },
    { "gear", Do::GearText, "" },
    { "equip upgrades", Do::Engine, "equip upgrades" },
    { "use altar", Do::Object, "use altar" },
    { "use brazier", Do::Object, "use brazier" },
    { "use lever", Do::Object, "use lever" },
    { "use orb", Do::Object, "use orb" },
    { "use summoning", Do::Object, "use summoning" },
    // tanks, raid icons
    { "main tank", Do::MainTank, "" },
    { "set main tank", Do::MainTank, "" },
    { "clear tanks", Do::ClearTanks, "" },
    { "assign list", Do::AssignList, "" },
    { "assign clear", Do::AssignClear, "" },
    { "tactics", Do::Tactics, "list" },
    // one bot
    { "mount", Do::Mount, "" },
    { "dismount", Do::Dismount, "" },
    { "sit", Do::Sit, "" },
    { "stand", Do::Stand, "" },
    { "max dps", Do::Strategy, "co -threat,-conserve mana,+dps debuff,+boost" },
    { "save mana", Do::Tell, "save mana *" },
    { "normal", Do::Strategy, "co +threat,-boost" },
    { "craft list", Do::CraftList, "" },
    { "train", Do::Each, "learn" },
    { "buyfood", Do::Shop, "food" },
    { "buypot", Do::Shop, "potion" },
    { "buybandage", Do::Shop, "bandage" },
    { "focus heal me", Do::HealMe, "on" },
    { "focus heal off", Do::HealMe, "off" },
    { "pet off", Do::Tell, "pet dismiss" },
    { "pet on", Do::Tell, "pet call" },
    { "stealth on", Do::Strategy, "co +stealth;nc +stealth" },
    { "stealth off", Do::Strategy, "co -stealth;nc -stealth" },
    { "gather on", Do::Strategy, "nc +gather" },
    { "gather off", Do::Strategy, "nc -gather" },
    { "gather_all on", Do::GatherAll, "on" },
    { "gather_all off", Do::GatherAll, "off" },
    { "hearth", Do::Engine, "hearthstone" },
    { "rc", Do::Each, "ready" },
};

// Words with something behind them.
inline constexpr WordRow kOpenings[] = {
    { "formation ", Do::Formation, "" },
    { "spacing ", Do::Spacing, "" },
    { "distance ", Do::Distance, "" },
    { "place ", Do::Place, "" },
    { "gear ", Do::Gear, "" },
    { "cc ", Do::Cc, "" },
    { "yes ", Do::Cc, "on" },
    { "no ", Do::Cc, "off" },
    { "assign ", Do::Assign, "" },
    { "main tank ", Do::MainTank, "" },
    { "set main tank ", Do::MainTank, "" },
    { "tactics: ", Do::Tactics, "" },
    { "tactics ", Do::Tactics, "" },
    { "craft water x", Do::Conjure, "water" },
    { "craft food x", Do::Conjure, "food" },
    { "use ", Do::Object, "use " },
};

// One line as a player or a panel writes it: case and blanks do not matter, a closing mark does not either. `names` keep their case
// in `arg` only as far as the table needs no word of theirs.
inline std::string Tidy(std::string_view text)
{
    std::string out;
    for (char c : text)
    {
        if (c == '\t' || c == '\r' || c == '\n')
            c = ' ';
        if (c == ' ' && (out.empty() || out.back() == ' '))
            continue;
        out += c;
    }
    while (!out.empty() && (out.back() == ' ' || out.back() == '!' || out.back() == '.'))
        out.pop_back();
    return out;
}

inline std::string LowerAscii(std::string_view text)
{
    std::string out(text);
    for (char& c : out)
        if (c >= 'A' && c <= 'Z')
            c = char(c + 32);
    return out;
}

inline constexpr std::array<std::string_view, 8> kCcKinds = { "fear", "sheep", "sap", "trap", "banish", "shackle", "sleep", "charm" };

inline bool IsCcKind(std::string_view word)
{
    for (std::string_view kind : kCcKinds)
        if (word == kind)
            return true;
    return false;
}

inline Order ReadOrder(std::string_view text)
{
    std::string const plain = Tidy(text);
    std::string const lower = LowerAscii(plain);
    for (WordRow const& row : kWords)
        if (lower == row.word)
            return { row.what, std::string(row.arg) };
    for (WordRow const& row : kOpenings)
        if (lower.size() > row.word.size() && std::string_view(lower).substr(0, row.word.size()) == row.word)
        {
            std::string const rest = plain.substr(row.word.size());
            switch (row.what)
            {
                case Do::Place:
                    return { row.what, lower };
                case Do::Cc:
                    // `yes` and `no` are everyday words: an order only in front of a kind.
                    if (row.arg.empty())
                        return { row.what, LowerAscii(rest) };
                    return IsCcKind(LowerAscii(rest)) ? Order{ row.what, LowerAscii(rest) + " " + std::string(row.arg) } : Order{};
                case Do::Conjure:
                    return { row.what, std::string(row.arg) + " " + rest };
                case Do::Object:
                    return { row.what, std::string(row.arg) + rest };       // an item link keeps its letters
                case Do::Assign:
                case Do::MainTank:
                    return { row.what, rest };       // a name
                default:
                    return { row.what, LowerAscii(rest) };
            }
        }
    return {};
}

// `all: <order>` in party chat goes to every bot; so does a bare order. Anything else is ordinary talk unless it is a word that
// only comes from the panels.
inline bool StripAll(std::string& text)
{
    std::string const lower = LowerAscii(text);
    for (std::string_view head : { std::string_view("all: "), std::string_view("all, ") })
        if (lower.size() > head.size() && std::string_view(lower).substr(0, head.size()) == head)
        {
            text.erase(0, head.size());
            return true;
        }
    return false;
}

// What a typed party line may trigger on its own. The engine answers the plain words itself, for each bot it lets.
inline bool PartyLineIsOurs(Order const& order, bool toAll)
{
    switch (order.what)
    {
        case Do::None:
            return false;
        case Do::Tactics:
        case Do::Ignore:
        case Do::IgnoreClear:
        case Do::Assign:
        case Do::AssignList:
        case Do::AssignClear:
        case Do::ClearTanks:
        case Do::Spacing:
        case Do::Run:
        case Do::Cc:
            return true;
        default:
            return toAll;
    }
}

// Formation names of the panels and the engine's nearest one.
inline std::string_view FormationName(std::string_view word)
{
    if (word == "circle" || word == "arrow" || word == "line")
        return word;
    if (word == "wedge")
        return "shield";
    if (word == "column")
        return "queue";
    if (word == "none")
        return "default";
    return {};
}

// Yards a bot keeps to the next one.
inline float SpacingYards(std::string_view word)
{
    return word == "tight" ? 1.5f : word == "close" ? 3.0f : word == "spread" ? 8.0f : 0.0f;
}

struct CcOrder
{
    bool ok = false;
    bool allow = false;
    std::string kind;      // empty: every kind
};

// `on`, `off`, `<kind> on|off`, `allow|deny <kind>`.
inline CcOrder ReadCc(std::string_view arg)
{
    CcOrder out;
    std::size_t const space = arg.find(' ');
    std::string_view const first = arg.substr(0, space);
    std::string_view const second = space == std::string_view::npos ? std::string_view{} : arg.substr(space + 1);
    auto const isSwitch = [](std::string_view word) { return word == "on" || word == "off" || word == "allow" || word == "deny"; };
    auto const on = [](std::string_view word) { return word == "on" || word == "allow"; };
    if (second.empty())
    {
        if (!isSwitch(first))
            return out;
        out.allow = on(first);
    }
    else if (isSwitch(first) && !isSwitch(second))
    {
        out.allow = on(first);
        out.kind = std::string(second);
    }
    else if (isSwitch(second) && !isSwitch(first))
    {
        out.allow = on(second);
        out.kind = std::string(first);
    }
    else
        return out;
    out.ok = out.kind.find(' ') == std::string::npos;
    return out;
}

struct AssignOrder
{
    int icon = -1;         // 0 star ... 7 skull
    std::string name;
    std::string role;      // tank, cc, kill
};

inline constexpr std::array<std::string_view, 8> kIcons = { "star", "circle", "diamond", "triangle", "moon", "square", "cross", "skull" };

// `<name> <icon> <role>`.
inline AssignOrder ReadAssign(std::string_view arg)
{
    AssignOrder out;
    std::vector<std::string> words(1);
    for (char c : arg)
    {
        if (c == ' ')
            words.emplace_back();
        else
            words.back() += c;
    }
    if (words.size() != 3)
        return out;
    std::string const icon = LowerAscii(words[1]);
    out.role = LowerAscii(words[2]);
    if (out.role != "tank" && out.role != "cc" && out.role != "kill")
        return out;
    for (std::size_t i = 0; i < kIcons.size(); ++i)
        if (icon == kIcons[i])
            out.icon = int(i);
    out.name = words[0];
    return out;
}

// What the records of a placement command add up to (`cmd-end ... placed=4 refused=1`, `cmd-end ... released=2`, `error code=.. msg=..`).
struct PlaceResult
{
    int done = 0;
    int refused = 0;
    bool released = false;
    bool rally = false;
    std::string error;
};

inline std::string RecordField(std::string_view line, std::string_view key)
{
    for (std::size_t at = 0; at < line.size();)
    {
        std::size_t const end = std::min(line.find(' ', at), line.size());
        std::string_view const word = line.substr(at, end - at);
        if (word.size() > key.size() && word.substr(0, key.size()) == key && word[key.size()] == '=')
        {
            std::string out;
            std::string_view const value = word.substr(key.size() + 1);
            auto const hex = [](char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'F' ? c - 'A' + 10 : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1; };
            for (std::size_t i = 0; i < value.size(); ++i)
            {
                if (value[i] == '%' && i + 2 < value.size() && hex(value[i + 1]) >= 0 && hex(value[i + 2]) >= 0)
                {
                    out += char(hex(value[i + 1]) * 16 + hex(value[i + 2]));
                    i += 2;
                }
                else
                    out += value[i];
            }
            return out;
        }
        at = end + 1;
    }
    return {};
}

inline PlaceResult ReadPlaceAnswer(std::vector<std::string> const& lines)
{
    PlaceResult out;
    auto const number = [](std::string const& text)
    {
        int value = 0;
        for (char c : text)
            if (c >= '0' && c <= '9' && value < 1000)
                value = value * 10 + (c - '0');
        return value;
    };
    for (std::string const& line : lines)
    {
        if (line.rfind("error ", 0) == 0)
            out.error = RecordField(line, "msg").empty() ? RecordField(line, "code") : RecordField(line, "msg");
        if (line.rfind("cmd-end", 0) != 0)
            continue;
        out.rally = RecordField(line, "verb") == "rally";
        out.released = !RecordField(line, "released").empty();
        out.done = number(RecordField(line, out.released ? "released" : "placed"));
        out.refused = number(RecordField(line, "refused"));
    }
    return out;
}
}
