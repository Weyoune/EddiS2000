// SPDX-License-Identifier: GPL-3.0-only
#include "editor/text_hints.hpp"

#include <cctype>
#include <map>

namespace eddi {
namespace {

const TextHint kHints[] = {
#include "editor/text_hints.inc"
};
const size_t kCount = sizeof kHints / sizeof kHints[0];

const std::map<std::string, std::string>& titles() {
    static const std::map<std::string, std::string> t = {
        {"transfer", "Transfermarkt"}, {"stadium", "Stadion"}, {"contract", "Verträge"}, {"competition", "Wettbewerbe"},
        {"injury", "Verletzungen"}, {"bank", "Bank"}, {"camp", "Trainingslager"}, {"series", "Serien"},
        {"sponsor", "Sponsoren"}, {"results", "Ergebnisse"}, {"empty", "Leer (Platzhalter)"}, {"finance", "Finanzen"},
        {"table", "Tabellen"}, {"offer", "Angebote"}, {"help", "Hilfetexte"}, {"error", "Fehlermeldungen"},
        {"records", "Rekorde"}, {"player", "Spieler"}, {"match", "Spiel"}, {"balance", "Bilanz"},
        {"lineup", "Aufstellung"}, {"event", "Ereignisse"}, {"advertising", "Werbung"}, {"disk", "Laden und Speichern"},
        {"season", "Saison"}, {"calendar", "Kalender"}, {"stats", "Statistik"}, {"skill", "Fähigkeiten"},
        {"round", "Runden"}, {"position", "Positionen"}, {"strength", "Stärken"}, {"graph", "Kurven und Grafik"},
        {"weekday", "Wochentage"}, {"toto", "Toto"}, {"label", "Beschriftungen"}, {"expense", "Ausgaben"},
        {"rating", "Bewertungen"}, {"month", "Monate"}, {"license", "Lizenz"}, {"answer", "Antworten"},
        {"tax", "Steuern"}, {"loan", "Kredite"}, {"real", "Ist-Werte"}, {"squad", "Kader"},
        {"honour", "Ehrungen"}, {"file", "Dateien"}, {"credit", "Guthaben"}, {"button", "Schaltflächen"},
        {"availability", "Verfügbarkeit"}, {"weather", "Wetter"}, {"pairings", "Paarungen"}, {"scorers", "Torschützen"},
        {"save", "Speichern"}, {"league", "Ligen"}, {"history", "Verlauf"}, {"attendance", "Zuschauer"},
        {"article", "Zeitungsartikel"}, {"side", "Seiten"}, {"search", "Suche"}, {"role", "Rollen"},
        {"referee", "Schiedsrichter"}, {"manager", "Manager"}, {"hazard", "Gefahren"}, {"menu", "Menü"},
        {"income", "Einnahmen"}, {"friendly", "Freundschaftsspiele"}, {"award", "Auszeichnungen"}, {"youth", "Jugend"},
        {"type", "Arten"}, {"substitution", "Auswechslung"}, {"size", "Größen"}, {"settings", "Einstellungen"},
        {"scouting", "Beobachtung"}, {"quality", "Qualität"}, {"pitch", "Rasen"}, {"opportunity", "Chancen"},
        {"lib", "System"}, {"highscore", "Highscore"}, {"fan", "Fans"}, {"dialog", "Dialoge"},
        {"cheat", "Schummelschutz"}, {"career", "Karriere"}, {"training", "Training"}, {"place", "Plätze"},
        {"path", "Pfade"}, {"loading", "Laden"}, {"filter", "Filter"}, {"fairplay", "Fairplay"},
        {"debug", "Debug"}, {"years", "Jahre"}, {"team", "Mannschaft"}, {"suffix", "Endungen"},
        {"style", "Spielstil"}, {"spacer", "Abstand"}, {"possessive", "Besitzform"}, {"outro", "Abspann"},
        {"insurance", "Versicherung"}, {"info", "Information"}, {"hooligans", "Hooligans"}, {"home", "Heim"},
        {"currency", "Währung"}, {"credits", "Mitwirkende"}, {"back", "Zurück"}, {"away", "Auswärts"},
        {"adjective", "Beiwörter"}, {"account", "Konto"}, {"versus", "Gegeneinander"}, {"until", "Bis"},
        {"total", "Gesamt"}, {"television", "Fernsehen"}, {"tactics", "Taktik"}, {"strengths", "Stärken (Übersicht)"},
        {"sports", "Sport"}, {"spectators", "Zuschauer (Anzahl)"}, {"record", "Rekord"}, {"quote", "Zitat"},
        {"points", "Punkte"}, {"paging", "Blättern"}, {"nameless", "Namenlos"}, {"months", "Monate (Mehrzahl)"},
        {"message", "Meldung"}, {"marker", "Markierung"}, {"load", "Laden"}, {"leagues", "Ligen (Mehrzahl)"},
        {"games", "Spiele"}, {"environment", "Umfeld"}, {"easter", "Osterei"}, {"demo", "Demo"},
        {"date", "Datum"}, {"control", "Steuerung"}, {"bonus", "Prämien"}, {"ban", "Sperren"},
        {"admission", "Eintritt"},
    };
    return t;
}

} // namespace

// The table was made for the DIAMOND texts with the injury "Knorpelabsplitterung (Knie)" (text 719, 0 based). DIAMOND 3.7 has no such
// text (one text fewer, so everything behind it moves up by one), hence the table index skips that entry for such a file.
constexpr size_t kSkipAt = 719;
bool g_skip = false;

void text_hint_layout(size_t text_count) {
    const bool skip = text_count + 1 == kCount;
    if (skip != g_skip) {
        g_skip = skip;
        const_cast<std::vector<HintGroup>&>(hint_groups()).clear();   // rebuilt on the next use
    }
}

size_t text_hint_count() { return g_skip ? kCount - 1 : kCount; }

const TextHint& text_hint(size_t i) {
    static const TextHint none{"", "", ""};
    if (g_skip && i >= kSkipAt) ++i;
    return i < kCount ? kHints[i] : none;
}

std::string hint_group_key(size_t i) {
    std::string n = text_hint(i).name, k;
    for (char c : n) {
        if (std::isupper(static_cast<unsigned char>(c)) || std::isdigit(static_cast<unsigned char>(c))) break;
        k.push_back(c);
    }
    return k;
}

std::string group_title(const std::string& key) {
    auto it = titles().find(key);
    return it == titles().end() ? key : it->second;
}

std::string kind_title(const std::string& kind) {
    if (kind == "label") return "Beschriftung: kurzer Text in einem Feld, Knopf oder Tabellenkopf";
    if (kind == "message") return "Meldung: ganzer Satz oder Hinweis, der angezeigt wird";
    if (kind == "fragment") return "Textbaustein: wird vom Spiel mit anderen Teilen oder Zahlen zusammengesetzt";
    if (kind == "dialog") return "Dialogtext: Frage oder Auswahl in einem Dialog";
    if (kind == "file") return "Dateiname oder Pfad: nicht ändern";
    if (kind == "empty") return "leer: Platzhalter ohne Text";
    return kind;
}

std::string name_words(const std::string& name) {
    std::string out;
    for (size_t i = 0; i < name.size(); ++i) {
        if (i > 0 && std::isupper(static_cast<unsigned char>(name[i])) && !std::isupper(static_cast<unsigned char>(name[i - 1]))) out.push_back(' ');
        out.push_back(name[i]);
    }
    return out;
}

const std::vector<HintGroup>& hint_groups() {
    static std::vector<HintGroup> g;
    if (!g.empty()) return g;
    std::map<std::string, size_t> at;
    for (size_t i = 0; i < text_hint_count(); ++i) {
        std::string k = hint_group_key(i);
        if (k.empty()) k = "?";
        auto it = at.find(k);
        if (it == at.end()) {
            at[k] = g.size();
            g.push_back({k, group_title(k), i, 1});
        } else {
            ++g[it->second].count;
        }
    }
    return g;
}

} // namespace eddi
