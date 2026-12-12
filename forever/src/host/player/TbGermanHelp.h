#pragma once
#include <string>
#include <string_view>
#include <utility>

namespace TortoiseBots::tbtext
{
// Translate descriptions only. Commands, arguments and addon output are stable.
inline std::string GermanHelp(std::string const& line)
{
    constexpr std::string_view prefix = "TortoiseBots: help: ";
    auto split = line.find(" - ");
    if (line.compare(0, prefix.size(), prefix) != 0 || split == std::string::npos)
        return line;
    static constexpr std::pair<std::string_view, std::string_view> descriptions[] = {
        { "this list", "Diese Übersicht anzeigen" },
        { "the bots you may order, one line each", "Bots auflisten, denen du Befehle geben kannst" },
        { "spec, hit and defense progress and the equipped slots of your bots", "Spezialisierung, Trefferwertung, Verteidigung und Ausrüstung anzeigen" },
        { "every bot in the world (GameMasters)", "Alle Bots der Welt anzeigen (Spielleitung)" },
        { "the auction-house seller (GameMasters)", "Auktionshausverkäufer verwalten (Spielleitung)" },
        { "follow a member or your target", "Einem Gruppenmitglied oder deinem Ziel folgen" },
        { "stand where it is", "An Ort und Stelle bleiben" },
        { "attack your selected target", "Dein ausgewähltes Ziel angreifen" },
        { "run from the fight", "Aus dem Kampf fliehen" },
        { "TB's party orders (attack, pull, stance, engage, sell, repair, rest, use, trade, ...)", "Gruppenbefehle für Angriff, Haltung, Verkauf, Reparatur und mehr" },
        { "raid tactics for your bots", "Schlachtzugstaktiken festlegen" },
        { "hold the spot it stands on", "Die aktuelle Position bewachen" },
        { "put your bots in a shape and keep them there", "Bots in Formation aufstellen und die Position halten" },
        { "set or clear the point a fall back runs to", "Sammelpunkt setzen oder löschen" },
        { "every bot drops its target and forms up at the rally point", "Ziele aufgeben und am Sammelpunkt aufstellen" },
        { "end a fall back or a placement: back to follow", "Rückzug oder Aufstellung beenden und wieder folgen" },
        { "let it move on its own", "Den Bot selbstständig bewegen lassen" },
        { "it interrupts your selected caster", "Den Zauber deines Ziels unterbrechen" },
        { "the tank opens from range and returns to you", "Der Tank eröffnet aus der Entfernung und kehrt zu dir zurück" },
        { "the camp chores at a nearby vendor", "Reparieren, verkaufen oder rasten" },
        { "party formation", "Gruppenformation wählen" },
        { "the bot's strategies", "Strategien des Bots ändern" },
        { "the nearest usable object is used for you", "Das nächste benutzbare Objekt verwenden" },
        { "open a trade window with the bot", "Handelsfenster mit dem Bot öffnen" },
        { "your bot fleet in one line", "Deine Bots im Überblick" },
        { "its level, class, health, mana, money, zone and movement", "Stufe, Klasse, Gesundheit, Mana, Geld, Gebiet und Bewegung anzeigen" },
        { "its lifecycle, AI, movement, focus mark and master", "Status, KI, Bewegung, Zielmarkierung und Anführer anzeigen" },
        { "the activity lease each online bot holds", "Aktuelle Aufgabe jedes angemeldeten Bots anzeigen" },
        { "hand the words to that bot as if you whispered them", "Dem Bot eine Nachricht wie beim Flüstern senden" },
        { "the crowd-control mark on your target", "Dein Ziel für die Gegnerkontrolle markieren" },
        { "that bot runs its readiness check", "Bereitschaft des Bots prüfen" },
        { "the corpse-looting toggle (a bare word flips it)", "Plündern ein- oder ausschalten" },
        { "the raid mark a bot attacks first", "Bevorzugtes Schlachtzugsziel festlegen" },
        { "release, run back, train", "Geist freilassen, zum Körper laufen oder trainieren" },
        { "module version and credits", "Modulversion und Mitwirkende anzeigen" },
        { "the server's player-facing switches", "Verfügbare Serverfunktionen anzeigen" },
        { "bots on your quest target may offer you a group (off stops them, until the server restarts)", "Gruppeneinladungen für gemeinsame Questziele bis zum Serverneustart ein- oder ausschalten" },
        { "choose your bot language or follow the client language", "Botsprache wählen oder automatisch der Clientsprache folgen" },
        { "stop or restore the bots' party/raid mechanic calls for you (until the server restarts)", "Gruppen- und Schlachtzugsansagen bis zum Serverneustart ein- oder ausschalten" },
        { "bring your own bot or your hire to your side (a short per-bot wait; not in a battleground)", "Eigenen oder angeheuerten Bot herbeirufen (mit Wartezeit, außerhalb von Schlachtfeldern)" },
        { "your own bot or a guild bot you control joins your party", "Eigenen oder steuerbaren Gildenbot in die Gruppe einladen" },
        { "raise a dead bot of yours with full health and mana (out of combat; a short per-bot wait)", "Eigenen Bot außerhalb des Kampfes mit voller Gesundheit und vollem Mana wiederbeleben" },
        { "travel to one of your own bots (the server's switch, wait and fee apply)", "Zu einem deiner Bots reisen (je nach Server mit Wartezeit und Gebühr)" },
        { "log one of your own characters in as a bot (it joins your party; an alt that plays on its own is taken back)", "Eigenen Charakter als Bot anmelden und in die Gruppe holen" },
        { "log your bot out", "Bot abmelden" },
        { "your alts playing on their own, and what they did since your last logout", "Selbstständige Charaktere und ihre Aktivitäten seit deiner Abmeldung anzeigen" },
        { "the combat role and spec (the kit and gear follow)", "Kampfrolle und Spezialisierung mit passender Ausrüstung wählen" },
        { "combat assistance", "Kampfhilfe einstellen" },
        { "spend the bot's free talent points, or reset and re-spend its build", "Freie Talentpunkte vergeben oder Talente neu verteilen" },
        { "refresh your bot's kit and repair (when enabled)", "Ausrüstung aktualisieren und reparieren, sofern aktiviert" },
        { "re-roll a companion's gear (varied companion gear; needs the switch)", "Ausrüstung eines Begleiters neu auswürfeln, sofern aktiviert" },
        { "a shaman's totems, until logout", "Schamanentotems bis zur Abmeldung wählen" },
        { "behaviour toggles, until logout", "Verhalten bis zur Abmeldung einstellen" },
        { "a paladin's blessing orders, until logout", "Paladinsegen bis zur Abmeldung festlegen" },
        { "the ordered buff, poison or demon, until logout", "Stärkung, Gift oder Dämon bis zur Abmeldung wählen" },
        { "what a bot can conjure or portal", "Verfügbare Beschwörungen und Portale anzeigen" },
        { "hire a companion (recruiter unless HireAnywhere)", "Begleiter beim Anwerber oder mit HireAnywhere überall anheuern" },
        { "customize a hire (professions from level 5)", "Begleiter anpassen (Berufe ab Stufe 5)" },
        { "hire a whole raid (needs HireAnywhere; presets zg, aq20, onyxia, mc, bwl, aq40, naxx)", "Schlachtzug anheuern (benötigt HireAnywhere, Vorlagen zg, aq20, onyxia, mc, bwl, aq40, naxx)" },
        { "the dungeon fill for your own character; bot crews advertise in LookingForGroup (whisper inv)", "Dungeon-Gruppe auffüllen oder im Gruppensuchkanal mit inv anfragen" },
        { "command every bot of your party; the lead is the one that can tank, or the one you name", "Alle Gruppenbots befehligen und einen Anführer bestimmen" },
        { "command your own bots from outside their party, or from inside it", "Eigene Bots auch außerhalb ihrer Gruppe befehligen" },
        { "release them; they keep you as master and hold where they stand", "Bots freigeben, sie bleiben dir zugeordnet und halten ihre Position" },
        { "the group you command", "Die von dir geführte Gruppe anzeigen" },
        { "the bots' perception feed (who they see and the fight's threat)", "Sichtbare Einheiten und Bedrohung im Kampf anzeigen" },
        { "order the group you command (tokens and cursor are for .tb)", "Deiner Gruppe Befehle geben (Tokens und Cursor nur mit .tb)" },
        { "lead the group you command through a dungeon plan", "Gruppe nach einem Dungeonplan führen" },
        { "pause, go on, end or read the run", "Lauf pausieren, fortsetzen, beenden oder Status anzeigen" },
    };
    auto const description = std::string_view(line).substr(split + 3);
    for (auto const& [source, translated] : descriptions)
        if (source == description)
            return "TortoiseBots: Hilfe: " + line.substr(prefix.size(), split + 3 - prefix.size()) + std::string(translated);
    return line;
}
}
