// The host's answers in the player's language: each row is the English sentence the code writes and its German one, with the same
// {1}..{9}. Looked up by the English text, so a sentence nobody translated stays English. The bytes are UTF-8, written as octal
// escapes. Bots' own whispers live in host/TbTextCatalog.h. Tested by forever/tools/test_ext_language.cpp.
#pragma once

#include <cstddef>
#include <cstdint>
#include <iterator>
#include <string>
#include <string_view>
#include <vector>

namespace TortoiseBots::ext::phrases
{
struct Row
{
    std::string_view en;
    std::string_view de;
};

inline constexpr Row kRows[] = {
    // ext: permission
    { "name a bot",
      "Nenne einen Bot." },
    { "that bot is not online",
      "Dieser Bot ist nicht online." },
    { "that character is not a bot",
      "Dieser Charakter ist kein Bot." },
    { "that bot is busy with a dungeon run",
      "Dieser Bot ist gerade in einem Dungeonlauf." },
    { "that is not your bot",
      "Das ist nicht dein Bot." },
    // quest log
    { "questlog <bot> <token> list | accept, share, turnin or drop <quest id>",
      "questlog <Bot> <Nummer> list | accept, share, turnin oder drop <Quest-ID>" },
    { "That was just done; wait a moment.",
      "Das wurde gerade erledigt; warte einen Moment." },
    { "There is no quest with the ID {1}.",
      "Es gibt keine Quest mit der ID {1}." },
    { "{1} is already on that quest.",
      "{1} hat diese Quest bereits." },
    { "{1} is not on that quest.",
      "{1} hat diese Quest nicht." },
    { "{1} has already done that quest.",
      "{1} hat diese Quest schon abgeschlossen." },
    { "{1} must be alive.",
      "{1} muss am Leben sein." },
    { "That quest is switched off on this server.",
      "Diese Quest ist auf diesem Server abgeschaltet." },
    { "{1} has the wrong class for that quest.",
      "{1} hat die falsche Klasse f\303\274r diese Quest." },
    { "{1} has the wrong race for that quest.",
      "{1} hat das falsche Volk f\303\274r diese Quest." },
    { "{1} needs level {2} for that quest.",
      "{1} braucht Stufe {2} f\303\274r diese Quest." },
    { "{1} is too high in level for that quest.",
      "{1} ist f\303\274r diese Quest zu hoch in der Stufe." },
    { "{1} lacks the profession or skill for that quest.",
      "{1} fehlt der Beruf oder die Fertigkeit f\303\274r diese Quest." },
    { "{1} lacks the reputation for that quest.",
      "{1} fehlt der Ruf f\303\274r diese Quest." },
    { "{1} must finish an earlier quest first.",
      "{1} muss zuerst eine fr\303\274here Quest abschlie\303\237en." },
    { "{1} has taken another quest that rules this one out.",
      "{1} hat eine andere Quest gew\303\244hlt, die diese ausschlie\303\237t." },
    { "{1} is already on a timed quest.",
      "{1} hat bereits eine Quest mit Zeitlimit." },
    { "{1} can do that quest again only after the reset.",
      "{1} kann diese Quest erst nach dem Zur\303\274cksetzen wieder machen." },
    { "{1} does not meet the requirements of that quest.",
      "{1} erf\303\274llt die Voraussetzungen dieser Quest nicht." },
    { "The quest log of {1} is full.",
      "Das Questlog von {1} ist voll." },
    { "{1} has no bag space for the quest item.",
      "{1} hat keinen Taschenplatz f\303\274r den Questgegenstand." },
    { "{1} is too far from the quest giver.",
      "{1} ist zu weit vom Questgeber entfernt." },
    { "No giver of that quest is near {1}.",
      "In der N\303\244he von {1} gibt es keinen Geber dieser Quest." },
    { "{1} is too far from the one who takes that quest.",
      "{1} ist zu weit von der Questabgabe entfernt." },
    { "Nobody near {1} takes that quest.",
      "In der N\303\244he von {1} nimmt niemand diese Quest an." },
    { "The quest could not be accepted.",
      "Die Quest konnte nicht angenommen werden." },
    { "{1} accepted: {2}",
      "{1} hat angenommen: {2}" },
    { "{1} has not finished that quest.",
      "{1} hat diese Quest noch nicht erf\303\274llt." },
    { "Choose a reward first.",
      "W\303\244hle zuerst eine Belohnung." },
    { "That reward is not offered for this quest.",
      "Diese Belohnung gibt es f\303\274r diese Quest nicht." },
    { "{1} cannot pay what that quest costs.",
      "{1} kann die Kosten dieser Quest nicht bezahlen." },
    { "{1} does not carry the quest items (the bank does not count).",
      "{1} hat die Questgegenst\303\244nde nicht dabei (die Bank z\303\244hlt nicht)." },
    { "{1} may not turn that quest in right now.",
      "{1} kann diese Quest gerade nicht abgeben." },
    { "{1} has no bag space for the reward.",
      "{1} hat keinen Taschenplatz f\303\274r die Belohnung." },
    { "{1} cannot carry another one of that reward.",
      "{1} kann diese Belohnung nicht noch einmal tragen." },
    { "The quest could not be turned in.",
      "Die Quest konnte nicht abgegeben werden." },
    { "{1} turned in: {2}",
      "{1} hat abgegeben: {2}" },
    { "{1} is in no party.",
      "{1} ist in keiner Gruppe." },
    { "That quest cannot be shared.",
      "Diese Quest kann nicht geteilt werden." },
    { "Nobody in the party can take that quest.",
      "Niemand in der Gruppe kann diese Quest annehmen." },
    { "{1} shared with {2} of {3}: {4}",
      "{1} hat mit {2} von {3} geteilt: {4}" },
    { "That quest cannot be abandoned.",
      "Diese Quest kann nicht abgebrochen werden." },
    { "{1} abandoned: {2}",
      "{1} hat abgebrochen: {2}" },
    { "Quest {1}",
      "Quest {1}" },
    { "Money",
      "Geld" },
    // queue
    { "tank",
      "Tank" },
    { "healer",
      "Heiler" },
    { "damage",
      "Schaden" },
    { "nobody",
      "niemand" },
    { "lfg join <dungeon id> <tank|healer|dps>, lfg status or lfg leave",
      "lfg join <Dungeon-ID> <tank|healer|dps>, lfg status oder lfg leave" },
    { "player commands are switched off on this server",
      "Spielerbefehle sind auf diesem Server abgeschaltet." },
    { "Queued for {1} as {2}. Still needed: {3}. Bots join one at a time.",
      "Angemeldet f\303\274r {1} als {2}. Noch gesucht: {3}. Die Bots kommen nacheinander dazu." },
    { "Waiting for {1} as {2}. Still needed: {3}. Joined: {4}.",
      "Warteschlange f\303\274r {1} als {2}. Noch gesucht: {3}. Beigetreten: {4}." },
    { "No free bot right now for: {1}.",
      "Derzeit kein freier Bot f\303\274r: {1}." },
    { "The party for {1} is complete: {2}.",
      "Die Gruppe f\303\274r {1} ist vollst\303\244ndig: {2}." },
    { "You are not in the queue.",
      "Du bist nicht in der Warteschlange." },
    { "You left the queue.",
      "Du hast die Warteschlange verlassen." },
    { "You left the queue; {1} bots left the party.",
      "Du hast die Warteschlange verlassen; {1} Bots haben die Gruppe verlassen." },
    { "{1} is for up to {2} players. The queue fills parties of five; use the raid recruitment for it.",
      "{1} ist f\303\274r bis zu {2} Spieler. Die Warteschlange f\303\274llt nur F\303\274nfergruppen; nutze daf\303\274r die Raid-Anwerbung." },
    { "That ID is not a dungeon.",
      "Diese ID geh\303\266rt zu keinem Dungeon." },
    { "the engine configuration is not loaded yet; the fill cannot start",
      "Die Bot-Konfiguration ist noch nicht geladen; die Suche kann nicht starten." },
    { "the fill is off (AiPlayerbot.RandomBotLftEnabled = 0)",
      "Die Gruppensuche mit Bots ist abgeschaltet (AiPlayerbot.RandomBotLftEnabled = 0)." },
    { "the player must be in the world",
      "Du musst in der Spielwelt sein." },
    { "no dungeon with that id in the client's dungeon list",
      "In der Dungeonliste gibt es keinen Dungeon mit dieser ID." },
    { "that player is already waiting (leave first)",
      "Du stehst schon in der Warteschlange (verlasse sie zuerst)." },
    { "raids are not filled: a party holds five",
      "Schlachtz\303\274ge werden nicht aufgef\303\274llt: Eine Gruppe hat f\303\274nf Pl\303\244tze." },
    { "the player must lead the party the bots join",
      "Du musst die Gruppe anf\303\274hren, der die Bots beitreten." },
    { "the party already holds five",
      "Die Gruppe hat bereits f\303\274nf Mitglieder." },
    { "the role is tank, healer (heal) or dps (damage)",
      "Die Rolle ist tank, healer (Heiler) oder dps (Schaden)." },
    // language
    { "TortoiseBots: language: auto {1}",
      "TortoiseBots: Sprache: auto {1}" },
    { "TortoiseBots: language: {1} saved for your account",
      "TortoiseBots: Sprache: {1} f\303\274r deinen Account gespeichert" },
    { "TortoiseBots: language: {1} until the server restarts (it could not be saved)",
      "TortoiseBots: Sprache: {1} bis zum Neustart des Servers (Speichern nicht m\303\266glich)" },
    { "no Battle.net session",
      "Keine Battle.net-Sitzung." },
    { "no Battle.net account on this session",
      "Diese Sitzung hat keinen Battle.net-Account." },
    // answers of the upstream verbs
    { "not available on this server yet",
      "Auf diesem Server noch nicht verf\303\274gbar." },
    { "request rejected",
      "Anfrage abgelehnt." },
    { "no reply",
      "Keine Antwort." },
    { "Too many bot commands at once: {1} ignored.",
      "Zu viele Bot-Befehle auf einmal: {1} ignoriert." },
    { "no such online bot",
      "Kein solcher Bot ist online." },
    { "No such bot.",
      "Diesen Bot gibt es nicht." },
    { "no such character",
      "Diesen Charakter gibt es nicht." },
    { "there is no such character",
      "Diesen Charakter gibt es nicht." },
    { "that character is not yours",
      "Dieser Charakter geh\303\266rt dir nicht." },
    { "that character is not a logged-in bot",
      "Dieser Charakter ist kein eingeloggter Bot." },
    { "that character is already in the world",
      "Dieser Charakter ist bereits in der Welt." },
    { "that bot is not logged in",
      "Dieser Bot ist nicht eingeloggt." },
    { "that bot must be alive",
      "Dieser Bot muss am Leben sein." },
    { "that bot is in a dungeon run; pause or stop the run first",
      "Dieser Bot ist in einem Dungeonlauf; halte den Lauf zuerst an oder beende ihn." },
    { "that bot is being teleported; try again when it lands",
      "Dieser Bot wird gerade teleportiert; versuche es nach der Ankunft erneut." },
    { "that bot is dead; raise it first with `.bot revive <bot>`",
      "Dieser Bot ist tot; belebe ihn zuerst mit `.bot revive <Bot>` wieder." },
    { "that bot was raised moments ago; try again in {1}",
      "Dieser Bot wurde gerade erst wiederbelebt; versuche es erneut in {1}" },
    { "you summoned that bot moments ago; try again in {1}",
      "Du hast diesen Bot gerade erst herbeigerufen; versuche es erneut in {1}" },
    { "you went to a bot moments ago; try again in {1}",
      "Du bist gerade erst zu einem Bot gereist; versuche es erneut in {1}" },
    { "no such command; try .bot help",
      "Diesen Befehl gibt es nicht; versuche .bot help" },
    { "player commands are off (TortoiseBots.Player.Commands = 0)",
      "Spielerbefehle sind abgeschaltet (TortoiseBots.Player.Commands = 0)." },
    { "select a target first",
      "W\303\244hle zuerst ein Ziel." },
    { "the order was refused",
      "Der Befehl wurde abgelehnt." },
    { "the owned-bot cap is reached",
      "Du hast die H\303\266chstzahl eigener Bots erreicht." },
    { "the summon did not start",
      "Das Herbeirufen konnte nicht starten." },
    { "the teleport did not start",
      "Die Teleportation konnte nicht starten." },
    { "none of your bots is dead",
      "Keiner deiner Bots ist tot." },
    { "nothing to raise",
      "Niemand muss wiederbelebt werden." },
    { "revive is off on this server",
      "Wiederbeleben ist auf diesem Server abgeschaltet." },
    { "revive is out of combat for both of you",
      "Wiederbeleben geht nur, wenn ihr beide au\303\237erhalb des Kampfes seid." },
    { "a battleground is no place to raise a bot",
      "Auf einem Schlachtfeld kann kein Bot wiederbelebt werden." },
    { "a battleground is not a place to summon to or from",
      "Auf Schlachtfeldern kann nicht herbeigerufen werden." },
    { "you are being teleported; summon when you land",
      "Du wirst gerade teleportiert; rufe den Bot nach der Ankunft." },
    { "you are being teleported; bring it over when you land",
      "Du wirst gerade teleportiert; hole ihn nach der Ankunft." },
    { "you are being teleported; go when you land",
      "Du wirst gerade teleportiert; reise nach der Ankunft." },
    { "you ride a taxi; summon when you land",
      "Du bist im Flug; rufe den Bot nach der Landung." },
    { "you ride a taxi; bring it over when you land",
      "Du bist im Flug; hole ihn nach der Landung." },
    { "you ride a taxi; go when you land",
      "Du bist im Flug; reise nach der Landung." },
    { "you are dead; you must be alive to bring a bot here",
      "Du bist tot; nur lebend kannst du einen Bot holen." },
    { "you are dead; you must be alive to revive",
      "Du bist tot; nur lebend kannst du wiederbeleben." },
    { "you are in a group led by someone else",
      "Du bist in einer Gruppe, die jemand anderes anf\303\274hrt." },
    { "you are in combat; go when the fight ends",
      "Du bist im Kampf; reise, wenn er vorbei ist." },
    { "you can only go to your own bots",
      "Du kannst nur zu deinen eigenen Bots reisen." },
    { "you must be alive to go to a bot",
      "Du musst am Leben sein, um zu einem Bot zu reisen." },
    { "going to your own bots is off (AiPlayerbot.PlayerGotoOwnBot = 0)",
      "Das Reisen zu eigenen Bots ist abgeschaltet (AiPlayerbot.PlayerGotoOwnBot = 0)." },
    { "you may not change that bot's talents",
      "Du darfst die Talente dieses Bots nicht \303\244ndern." },
    { "you may not invite that bot",
      "Du darfst diesen Bot nicht einladen." },
    { "you may not log that bot out",
      "Du darfst diesen Bot nicht ausloggen." },
    { "you may not maintain that bot",
      "Du darfst diesen Bot nicht versorgen." },
    { "you may not order that bot",
      "Du darfst diesem Bot keine Befehle geben." },
    { "You may not order that bot.",
      "Du darfst diesem Bot keine Befehle geben." },
    { "You may not order those bots.",
      "Du darfst diesen Bots keine Befehle geben." },
    { "you may not order those bots",
      "Du darfst diesen Bots keine Befehle geben." },
    { "You may not inspect that bot.",
      "Du darfst diesen Bot nicht betrachten." },
    { "You may not configure that bot.",
      "Du darfst diesen Bot nicht einstellen." },
    { "you may not read that bot",
      "Du darfst diesen Bot nicht abfragen." },
    { "you may not revive that bot",
      "Du darfst diesen Bot nicht wiederbeleben." },
    { "you may not set that bot's role",
      "Du darfst die Rolle dieses Bots nicht \303\244ndern." },
    { "you may not summon that bot",
      "Du darfst diesen Bot nicht herbeirufen." },
    { "tank, healer, dps, clear or a class spec word such as holy, bear or shadow",
      "tank, healer, dps, clear oder eine Spezialisierung wie holy, bear oder shadow" },
    { "owned-bot maintenance is disabled (AiPlayerbot.OwnedBotMaintenanceEnabled = 0)",
      "Die Versorgung eigener Bots ist abgeschaltet (AiPlayerbot.OwnedBotMaintenanceEnabled = 0)." },
    { "pool bots keep progressing organically",
      "Freie Weltbots entwickeln sich von selbst weiter." },
    { "Unknown or uncontrollable bot name.",
      "Unbekannter Bot, oder du darfst ihn nicht steuern." },
    { "No live owned party bots are controllable.",
      "In deiner Gruppe ist kein lebender Bot, den du steuern darfst." },
    { "No online bots in your party.",
      "In deiner Gruppe ist kein Bot online." },
    { "No scoped bot has a running engine.",
      "Keiner dieser Bots ist aktiv." },
    { "No scoped bot could act.",
      "Keiner dieser Bots konnte handeln." },
    { "The bot has no running engine.",
      "Der Bot ist nicht aktiv." },
    { "The bot must be alive.",
      "Der Bot muss am Leben sein." },
    { "The bot is in a running dungeon run.",
      "Der Bot ist in einem laufenden Dungeonlauf." },
    { "Requester must be in world.",
      "Du musst in der Spielwelt sein." },
    { "Requester must be alive, in world, and not teleporting.",
      "Du musst am Leben und in der Spielwelt sein und darfst nicht teleportiert werden." },
    { "Select a live non-bot target first.",
      "W\303\244hle zuerst ein lebendes Ziel, das kein Bot ist." },
    { "Your target is dead. Select a live enemy first.",
      "Dein Ziel ist tot. W\303\244hle zuerst einen lebenden Gegner." },
    { "No owned bot can crowd-control that target.",
      "Keiner deiner Bots kann dieses Ziel kontrollieren." },
    { "No owned bot has a ready interrupt for this target.",
      "Keiner deiner Bots hat eine Unterbrechung f\303\274r dieses Ziel bereit." },
    { "Healers have no focus mark.",
      "Heiler haben keine Fokusmarkierung." },
    { "No free bag space for it.",
      "Daf\303\274r ist kein Taschenplatz frei." },
    { "You have no bag space for it.",
      "Du hast daf\303\274r keinen Taschenplatz." },
    { "The bot cannot equip this item.",
      "Der Bot kann diesen Gegenstand nicht anlegen." },
    { "The bot cannot equip this item there.",
      "Der Bot kann diesen Gegenstand dort nicht anlegen." },
    { "The equip was refused (combat, level, or skill).",
      "Das Anlegen wurde abgelehnt (Kampf, Stufe oder Fertigkeit)." },
    { "The item cannot be removed right now.",
      "Der Gegenstand kann gerade nicht abgelegt werden." },
    { "Unequip the item first.",
      "Lege den Gegenstand zuerst ab." },
    { "That item is not equipped.",
      "Dieser Gegenstand ist nicht angelegt." },
    { "That item is in a trade window.",
      "Dieser Gegenstand liegt in einem Handelsfenster." },
    { "That item is no longer there; refresh the bag view.",
      "Dieser Gegenstand ist nicht mehr da; aktualisiere die Taschenansicht." },
    { "That item cannot be handed over.",
      "Dieser Gegenstand kann nicht \303\274bergeben werden." },
    { "That item is conjured and cannot be handed over.",
      "Dieser Gegenstand ist herbeigezaubert und kann nicht \303\274bergeben werden." },
    { "This item cannot be traded (soulbound or quest item).",
      "Dieser Gegenstand ist nicht handelbar (seelengebunden oder Questgegenstand)." },
    { "The give was refused.",
      "Die \303\234bergabe wurde abgelehnt." },
    { "Trade could not be opened (busy, too far, or in combat).",
      "Der Handel konnte nicht ge\303\266ffnet werden (besch\303\244ftigt, zu weit weg oder im Kampf)." },
    { "Trade is not available right now.",
      "Handel ist gerade nicht m\303\266glich." },
    { "The trade window is full.",
      "Das Handelsfenster ist voll." },
    { "The trade refused this item.",
      "Der Handel hat diesen Gegenstand abgelehnt." },
    { "You cannot trade with that bot.",
      "Du kannst mit diesem Bot nicht handeln." },
    { "You are not in a guild.",
      "Du bist in keiner Gilde." },
    { "The bot is not in a guild.",
      "Der Bot ist in keiner Gilde." },
    { "That bot has no order.",
      "Dieser Bot hat keinen Auftrag." },
    { "The order could not be stored.",
      "Der Auftrag konnte nicht gespeichert werden." },
    { "The order could not be checked.",
      "Der Auftrag konnte nicht gepr\303\274ft werden." },
    { "The bot cannot get that item.",
      "Der Bot kann diesen Gegenstand nicht beschaffen." },
    { "Only the guild's own bots and your alts take guild orders, not a hired companion.",
      "Gildenauftr\303\244ge nehmen nur Gildenbots und deine eigenen Charaktere an, keine angeheuerten Begleiter." },
    { "already in your party",
      "Schon in deiner Gruppe." },
    { "joined your party",
      "Ist deiner Gruppe beigetreten." },
    { "logged out",
      "Ausgeloggt." },
    { "started; it arrives next to you",
      "Unterwegs; er erscheint neben dir." },
    { "queued for login; it joins your party",
      "Wird eingeloggt und tritt deiner Gruppe bei." },
    { "taken back into your party",
      "Wieder in deine Gruppe geholt." },
    { "raised with full health and mana",
      "Mit voller Gesundheit und vollem Mana wiederbelebt." },
    { "dismissed the hire (its character is deleted, no fee is returned)",
      "Begleiter entlassen (der Charakter wird gel\303\266scht, keine Geb\303\274hr wird erstattet)." },
    { "TortoiseBots: alts: no alt of yours is playing on its own.",
      "TortoiseBots: alts: Keiner deiner Charaktere spielt gerade selbst\303\244ndig." },
    { "TortoiseBots: offers: off (no bot will offer you a group until you type .bot offers on)",
      "TortoiseBots: offers: aus (kein Bot bietet dir eine Gruppe an, bis du .bot offers on eingibst)" },
    { "TortoiseBots: offers: on",
      "TortoiseBots: offers: an" },
    { "TortoiseBots: raidchat: off (no bot call lines in your groups until you type .bot raidchat on)",
      "TortoiseBots: raidchat: aus (keine Bot-Ansagen in deinen Gruppen, bis du .bot raidchat on eingibst)" },
    { "TortoiseBots: raidchat: on",
      "TortoiseBots: raidchat: an" },
    { "TortoiseBots: who: {1} bot(s)",
      "TortoiseBots: who: {1} Bot(s)" },
    { "TortoiseBots: lfg: not queued",
      "TortoiseBots: lfg: nicht in der Warteschlange" },
    { "TortoiseBots: lfg: left; released {1} bot(s)",
      "TortoiseBots: lfg: verlassen; {1} Bot(s) freigegeben" },
    { "TortoiseBots: lfg: queued {1} for {2}; need {3}",
      "TortoiseBots: lfg: angemeldet als {1} f\303\274r {2}; gesucht: {3}" },
};

inline constexpr std::uint8_t kGerman = 3;   // LOCALE_deDE

// The sentence to fill for that locale; the English one when there is no translation.
inline std::string_view Template(std::uint8_t locale, std::string_view english)
{
    if (locale == kGerman)
        for (Row const& row : kRows)
            if (row.en == english)
                return row.de;
    return english;
}

inline bool IsSlot(std::string_view text, std::size_t at)
{
    return at + 2 < text.size() && text[at] == '{' && text[at + 1] >= '1' && text[at + 1] <= '9' && text[at + 2] == '}';
}

// Whether `text` is `pattern` with its slots filled; the values go to `args` by slot number. A slot never holds an empty value and
// ends at the first place the following literal fits.
inline bool Match(std::string_view pattern, std::string_view text, std::vector<std::string_view>& args)
{
    args.assign(9, {});
    std::size_t p = 0, t = 0;
    while (p < pattern.size())
    {
        if (!IsSlot(pattern, p))
        {
            if (t >= text.size() || pattern[p] != text[t])
                return false;
            ++p;
            ++t;
            continue;
        }
        std::size_t const slot = std::size_t(pattern[p + 1] - '1');
        p += 3;
        std::size_t next = p;
        while (next < pattern.size() && !IsSlot(pattern, next))
            ++next;
        std::string_view const literal = pattern.substr(p, next - p);
        std::size_t const end = literal.empty() || (next == pattern.size() && text.size() >= literal.size() &&
            text.substr(text.size() - literal.size()) == literal) ? text.size() - literal.size() : text.find(literal, t + 1);
        if (end == std::string_view::npos || end <= t || end > text.size())
            return false;
        args[slot] = text.substr(t, end - t);
        t = end;
    }
    return t == text.size();
}

inline std::string Fill(std::string_view text, std::vector<std::string_view> const& args)
{
    std::string out;
    for (std::size_t i = 0; i < text.size(); ++i)
    {
        if (IsSlot(text, i))
        {
            out += args[std::size_t(text[i + 1] - '1')];
            i += 2;
        }
        else
            out.push_back(text[i]);
    }
    return out;
}

inline bool Whole(std::string_view english, std::string& out)
{
    std::vector<std::string_view> args;
    for (Row const& row : kRows)
    {
        // A single word (`tank`) is only a value inside an answer, and alone it may be one an add-on reads.
        if (row.en.find(' ') == std::string_view::npos || (row.en.front() != '{' && row.en.front() != english.front()))
            continue;
        if (Match(row.en, english, args))
        {
            out = Fill(row.de, args);
            return true;
        }
    }
    return false;
}

// A finished English answer: the whole line, or what follows `TortoiseBots: <verb>: refused <code>: ` and
// `TortoiseBots: <verb> <bot>: ok `. Those openings stay, they are the shape the add-ons and the docs know.
inline std::string Line(std::uint8_t locale, std::string_view english)
{
    std::string out;
    if (locale != kGerman || english.empty())
        return std::string(english);
    if (Whole(english, out))
        return out;
    if (english.substr(0, 14) != "TortoiseBots: ")
        return std::string(english);
    std::size_t at = english.find(": refused ");
    if (at != std::string_view::npos)
    {
        at = english.find(": ", at + 10);
        at = at == std::string_view::npos ? at : at + 2;
    }
    else if (at = english.find(": ok "); at != std::string_view::npos)
        at += 5;
    if (at == std::string_view::npos || at >= english.size() || !Whole(english.substr(at), out))
        return std::string(english);
    return std::string(english.substr(0, at)) + out;
}
}
