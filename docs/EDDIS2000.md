# EddiS2000 – Editor für Software-2000-Managerspiele

`eddis2000.exe` erkennt den Spielordner und zeigt die Seiten des passenden Spiels. Ein Ordner mit
`BMH.exe` und `M3D.MAN` ist **Bundesliga Manager Hattrick**, ein Ordner mit `EM.EXE` und `KB` der
**Eishockey Manager** (dessen Seiten sind der bisherige `em_editor`, siehe [EDITOR.md](EDITOR.md)).
Start: `eddis2000.exe` in den Spielordner kopieren, oder `eddis2000.exe --data "<Ordner>"`.
Weitere Optionen: `--save "<Datei.FBM>"` öffnet gleich ein Savegame, `--page <n>` wählt die Seite.

Vor dem ersten Überschreiben legt jede Datei eine `.bak` neben sich (eine vorhandene `.bak` wird nie
überschrieben). Geschrieben wird über eine Temp-Datei, ein Absturz lässt also keine halbe Datei zurück.

## Bundesliga Manager Hattrick

| Seite | Datei | Inhalt |
|---|---|---|
| Vereine | `M3D.MAN` | Vereinsname, Trikotwahl, Kurzname (Ausschnitt des Namens) |
| Spieler | `M3D.MAN` | Name, Position, Nation, Alter, Form/Technik/Kondition, Bonus, 7 Fähigkeiten; Filter nach Verein; Verein wechseln (freier Kaderplatz) oder Tausch mit einem anderen Spieler |
| Savegame | `*.FBM` | Manager: Name, Guthaben. Spieler wie oben (Wechsel nur als Tausch zweier KI-Vereine) |
| Stadien und Schiedsrichter | `M3D.MAN` oder `*.FBM` | Namen |

- **Werte** werden gegen die Originalbereiche geprüft (Fähigkeiten 0–3, Form/Technik/Kondition 0–99,
  Alter 16–47, Nation 0–61). Bits, die noch nicht verstanden sind, bleiben unverändert.
- **Namen** werden als ISO 646-DE gespeichert (Umlaute werden umgesetzt). Ein neuer Name wird hinten an
  den Namenspool gehängt, der Verweis zeigt darauf; der alte Text bleibt als ungenutzte Bytes. Ein Pool
  fasst höchstens 65535 Bytes. Schiedsrichter und Stadien haben keine Verweise, ihr Pool wird neu
  zusammengesetzt.
- **Savegame**: Der Klartext-Kopf vor der Kennung (Datum und Namen der Ladeliste) bleibt unverändert,
  die Ladeliste zeigt nach einer Namensänderung also eventuell den alten Managernamen. Die Prüfsumme wird
  beim Speichern neu berechnet. Vereine menschlicher Manager werden nicht getauscht, weil Aufstellungen
  und Taktiken auf die Spieler verweisen.
- **Beim Speichern** warnt der Editor vor doppelten Spielernamen in der Datenbank (das Original hat
  teils selbst doppelte).

## Aufbau

- `src/core`: Spielerkennung (`game_module`), sicheres Schreiben (`safe_write`).
- `src/formats`: `m3d` (M3D.MAN) und `fbm` (Savegame) lesen und schreiben, jeweils byte-identisch.
- `src/editor`: Dokumentklassen ohne Oberfläche (`bmh_db_doc`, `bmh_save_doc`, gemeinsame
  Spielerfelder in `player_fields`) und die Win32-Oberfläche `eddi_main.cpp`. Die EM-Seiten laufen über
  `win_main.cpp`, dessen `wWinMain` für diese Exe umbenannt ist.
- Tests: `eddi_core` (ohne Spieldaten), `bmh_db_original`, `bmh_save_original` (brauchen
  `-DBMH_DATA=<BMH-Ordner>`; `*.FBM` darin werden mitgetestet) – Round-Trip, Bearbeiten, Neuladen.

## Noch nicht enthalten

BMP und BM97/98, weitere Savegame-Felder (Finanzen im Detail, Tabellen, Kalender, Transfermarkt),
Wappen/Grafiken von BMH. Ob das Original eine bearbeitete Datei lädt, ist nur durch Probieren im Spiel
zu prüfen; die Tests prüfen Format und Round-Trip, nicht das Spielverhalten.
