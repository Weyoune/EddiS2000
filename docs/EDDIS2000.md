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
| Savegame | `*.FBM` | Manager: Name, Guthaben, Festgeld, Aktiendepot. Spieler wie oben (Wechsel nur als Tausch zweier KI-Vereine) |
| Tabelle | `*.FBM` | Ligatabelle aller 168 Vereine (Punkte, Tore, Siege/Unentschieden/Niederlagen), Filter nach Liga; Punkte = 3 x Siege + Unentschieden gilt in den geprüften Saves, der Editor prüft das nicht |
| Rohdaten | `*.FBM` | Hex-Ansicht aller 125 Blöcke und Zahlen setzen (1/2/4 Bytes) für Kenner |
| Stadien und Schiedsrichter | `M3D.MAN` oder `*.FBM` | Namen |
| Bilder | `KB/*.VGA`, `W/*.VGA` | Alle 107 Bilder: zeichnen (Stift, Linie, Rechteck, Gefüllt, Füllen, Pipette), Rückgängig/Wiederholen, Zoom 1-8x, PNG speichern, PNG/BMP/GIF/JPG importieren (Farben werden der Palette angepasst) |
| Palette | `M3PC.COL` | 256 Farben, Werte 0-63 wie die VGA-Karte sie bekommt |
| Töne | `S/2000` bis `S/2003` | Samples ansehen, abspielen, als WAV speichern und aus WAV ersetzen |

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

BMP und BM97/98, weitere Savegame-Felder (Finanzen im Detail, Tabellen, Kalender, Transfermarkt), Schriften (`F*.FNT`), Musik-Sequenzen,
Ob das Original eine bearbeitete Datei lädt, ist nur durch Probieren im Spiel
zu prüfen; die Tests prüfen Format und Round-Trip, nicht das Spielverhalten.

## Bilder, Palette, Töne (BMH)

- **Bilder:** Die Palette wählt der Editor wie das Original: sieben Vollbilder (KB128, 131, 132, 136, 137,
  138, 139) tragen eine eigene, KB40-46 und 48 benutzen die von KB128, KB47 die von KB131, alle anderen
  `M3PC.COL`. Im Auswahlfeld lässt sich das ändern (nur die Anzeige und die Farbzuordnung beim Import, nicht
  was gespeichert wird). Beim Speichern wird das Bild neu gepackt (die Bytes müssen nicht dem Original
  entsprechen, die Pixel schon) und eine eigene Palette bleibt erhalten. Die Bildgröße legt BMH teils im
  Programm fest, ändern Sie sie nur, wenn Sie wissen, wie das Spiel das Bild verwendet.
- **Töne:** Ersetzt werden die 8-Bit-Samples (mono). Ein WAV mit 8 oder 16 Bit, mono oder stereo, beliebiger
  Rate wird auf die Rate des Originals (22050 oder 11025 Hz) umgerechnet. Anfang und Länge eines Samples
  haben nur 16 Bit, daher fasst eine Klangdatei höchstens rund 64 KB (`2003` ist schon fast voll).
  Die Musik (`SONG`, `TRCK`, `PART`, `INST`) bleibt unverändert: ihr Aufbau ist noch nicht entschlüsselt.
  Eine unveränderte Klangdatei wird byte-identisch neu geschrieben (getestet).

## Torszenen

Der Eishockey Manager spielt Torszenen aus Skripten ab (Editor-Tab „Spielszenen“). Bundesliga Manager
Hattrick hat **keine** solchen Skripte: die Live-Szene („Torchance“) wird im Programm aus Ballkoordinaten
berechnet (Routine `FUN_0002e60e`). Es gibt dort nichts zu bearbeiten außer den Grafiken. Die Sprites der
Live-Szene stehen in `KB/68` (Atlas 256x199), die Anzeigetafel in `KB/50` und `KB/66` (Torchancen-Hintergrund);
alle drei lassen sich unter „Bilder“ bearbeiten. Ein Torszenen-Editor wie beim Eishockey Manager ist für BMH
nur nach einer Änderung des Programms selbst möglich, nicht durch Datenänderung.

## Savegame: Tabelle und Rohdaten

- **Tabelle**: Die Zahlen stehen im Block `bb1ec` (168 Datensätze zu je 0x4a Bytes: +0x1e Punkte, +0x20/+0x22
  Tore, +0x24/+0x26/+0x28 Siege, Unentschieden, Niederlagen). Die Spiele ergeben sich aus der Summe. Die
  Zugehörigkeit zu einer Liga folgt aus der Nummer (5 x 18 Vereine, dann 4 x 12, ab 138 reine Pokalvereine).
  Die Spielergebnisse einzelner Spieltage (Block `ba3c4`) und der Spielplan sind nicht als Seite enthalten;
  den Block gibt es unter „Rohdaten“.
- **Festgeld** (+0x318) und **Aktiendepot** (+0x324) sind 32-Bit-Zahlen im Managerdatensatz.
- **Rohdaten**: Offsets sind relativ zum Blockanfang. Das Werkzeug dient dazu, Felder zu finden und zu setzen,
  die der Editor noch nicht als eigene Seite kennt; es prüft nur, ob der Wert in den Block passt.
- Das Werkzeug `bmh_save_dump <Datei.FBM> [Liga]` (gebaut mit den Tests) gibt Manager und Tabelle auf der
  Konsole aus.
