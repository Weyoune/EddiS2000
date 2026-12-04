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
| Vereine | `M3D.MAN` | Vereinsname, Trikotwahl, Kurzname (Ausschnitt des Namens) ; Wappen direkt daneben (siehe unten) |
| Spieler | `M3D.MAN` | Name, Position, Nation, Alter, Form/Technik/Kondition, Bonus, 7 Fähigkeiten; Filter nach Verein; Verein wechseln (freier Kaderplatz) oder Tausch mit einem anderen Spieler |
| Savegame | `*.FBM` | Manager: Name, Guthaben, Festgeld, Aktiendepot. Spieler wie oben (Wechsel nur als Tausch zweier KI-Vereine) |
| Tabelle | `*.FBM` | Ligatabelle aller 168 Vereine (Punkte, Tore, Siege/Unentschieden/Niederlagen), Filter nach Liga; Punkte = 3 x Siege + Unentschieden gilt in den geprüften Saves, der Editor prüft das nicht |
| Rohdaten | `*.FBM` | Hex-Ansicht aller 125 Blöcke und Zahlen setzen (1/2/4 Bytes) für Kenner |
| Schreibtisch | `*.MEN`, Savegame | Editor für die Desktop-Anordnung, siehe unten |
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


### Ligen und Football Limited (FLTD)

- Die Vereinsliste hat oben einen **Liga-Filter** (wie die Gruppen im EM-Editor): alle Vereine, je eine Liga oder „Ohne Liga“ (Pokal,
  Nationalmannschaften ...), dazu eine Spalte „Liga“. Die 138 Ligavereine stehen in der Datenbank hintereinander; Ligen sind
  zusammenhängende Bereiche: BMH/BM97/BM98 1. Bundesliga, 2. Bundesliga, Regionalliga A, Regionalliga B, Oberliga (je 18) und vier
  Auslandsligen (je 12). Dasselbe Filter gibt es bei BM97/98 auf der Seite „Namen“ (Vereine); dort wurde die Aufteilung nur aus
  dem BMH-Aufbau übernommen, an den Daten nicht gesondert geprüft. In einem laufenden Spiel werden die Vereine einer Liga
  gemischt, aber nicht über Ligagrenzen hinweg.
- **Football Limited (FLTD.EXE, englisch)**: ein Ordner mit `FLTD.EXE` und `M3E.MAN` wird als BMH-Variante erkannt (die
  Unterordner `EM`, `BMH`, `FTL`, `FLTD` werden mitgesucht). `M3E.MAN` und `TEXTE.BLK` haben dasselbe Format wie `M3D.MAN` und `TEXTD.BLK`.
  Ligen: 20 20 20 20 10 und vier internationale mit je 12. Geprüft wurde das Laden von Datenbank (419 Vereine, 2574 Spieler) und
  Texten (1382). **Ohne Savegame-Seiten** (Savegame, Tabelle, Rohdaten): der Blockaufbau des englischen Spielstands (V2.20) ist
  nicht bekannt. Die Vorschau des Schreibtischs braucht `BMH.exe` und fehlt deshalb; die Hilfetexte zu den Texten gelten für
  die deutschen Nummern. Bilder, Palette, Töne, Schriften, Wappen und Schreibtisch nutzen dieselben Dateien wie BMH, wurden aber
  an FLTD nicht einzeln getestet. Test: `fltd_tests <Ordner>` (`-DFLTD_DATA=<Ordner>`).


## Einheitliche Oberfläche

Alle Fenster (BMH/FLTD, BM97/98, BMP) haben denselben Rahmen wie der Eishockey-Manager-Editor
(`src/editor/ui_shell.*`):

- **Menü** Datei (Speichern, Beenden, bei BMH „Savegame öffnen…“), Bearbeiten (Rückgängig/Wiederholen, wirkt wie der Knopf, den die
  Seite anbietet, z. B. die Knöpfe „Rückgängig“/„Wiederholen“ der Bildseiten; sonst grau), Ansicht (Vergrößern/Verkleinern
  schaltet das „Zoom“-Auswahlfeld der Seite weiter, nächste/vorherige Seite), Hilfe
  (Anleitung = diese Datei, Info).
- **Werkzeugleiste** mit Rückgängig, Wiederholen und Speichern; Speichern ist nur aktiv, wenn es etwas zu speichern gibt.
- **Seitenreiter** gleich breit (höchstens 120 Pixel), passen immer ins Fenster.
- **Statusleiste** zweigeteilt (Meldung | Zusatzinfo), Titelzeile mit `*` bei ungespeicherten Änderungen.
- **Tastatur:** Strg+S speichern, Strg+Z/Strg+Y rückgängig/wiederholen, F1 Anleitung, Strg+Tab nächste Seite.
  Die Tasten + und - sowie Strg+Z/Y gehen nicht verloren, wenn gerade in einem Eingabefeld getippt wird.
- **Beenden** fragt bei ungespeicherten Änderungen nach (Speichern / Verwerfen / Abbrechen).
- Bildflächen sind wie im EM-Editor dunkelgrau hinterlegt.

Das Eishockey-Manager-Fenster ist die Vorlage dieses Rahmens und hat dieselben Menüpunkte (Hilfe → Anleitung mit F1,
Strg+Tab für die nächste Seite, Titel „EddiS2000 - Eishockey Manager“).

Getestet nur per Screenshot und Unit-Tests, nicht im echten Spiel.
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

## Schreibtisch (Desktop-Anordnung)

Das Spiel kennt keine Hilfslinien. Dieser Editor zeigt den Schreibtisch im Original (Hintergrund `KB/129`,
Symbole `KB/3`, Schubladen als beschriftete Flächen) und bearbeitet die Anordnung aus `M3.MEN`,
`STANDARD.MEN`, eigenen `*.MEN`-Dateien oder dem Schreibtisch eines Managers im geöffneten Savegame.
Eine `.MEN`-Datei hat 864 Bytes (54 Einträge zu 16 Bytes); Beschreibung: OpenBMH `docs/formats/M3MEN.md`.

- **Verschieben** mit der Maus (mehrere Elemente: Umschalt- oder Strg-Klick, oder einen Rahmen aufziehen,
  Strg+A = alle) oder mit den Pfeiltasten (Umschalt = 5 Pixel). Alt hält das Einrasten beim Ziehen aus.
- **Hilfslinien**: Beim Ziehen rasten Kanten und Mitten an anderen Elementen, an den Bildschirmrändern und an
  der Bildschirmmitte ein. Die Linie, an der eingerastet wurde, erscheint in Magenta. Die Mittellinien des
  Bildschirms sind gestrichelt eingezeichnet.
- **Raster**: aus, 1, 2, 4, 5 (wie im Original), 8 oder 10 Pixel; die Rasterpunkte lassen sich ausblenden.
- **Ausrichten** (links, rechts, oben, unten, Mitten) und **gleiche Abstände** (waagerecht oder senkrecht, ab
  drei Elementen), **Links/rechts spiegeln** (Auswahl, ohne Auswahl alle Elemente).
- **Ebenen**: „Nach vorn“ und „Nach hinten“ ändern die Zeichenreihenfolge; „Auf dem Schreibtisch“ nimmt ein
  Element aus der Kette oder legt es wieder auf.
- **Zahlen**: X, Y (und bei Schubladen Breite und Höhe) lassen sich eintippen. Symbole sind immer 32 x 25.
- Rückgängig/Wiederholen (Strg+Z, Strg+Y), Speichern unter einem neuen Namen im Spielordner.
- Ein Savegame-Schreibtisch wird beim Speichern in das Savegame geschrieben, das danach wie gewohnt
  gespeichert wird (Strg+S macht beides). Symbole in Ordnern (Ordner-Nummer im Datensatz) bleiben unverändert und
  erscheinen in der Liste ohne Schreibtischplatz.
- Geschlossene Schubladen sind im Spiel kleiner gezeichnet, hier immer in voller Größe. Die Schubladen-Namen
  sind aus den OpenBMH-Quellen übernommen, unbekannte heißen „Schublade n“.

### Spielvorschau

Das Häkchen „Spielvorschau“ zeichnet den Schreibtisch so, wie das Spiel ihn zeichnet: Schubladen mit dem
Rahmen aus der Original-Textur (aus `BMH.exe`), Kalender, Konto mit Eintrittspreis, Fanbalken, Porträt,
Vereinswappen, Manager- und Vereinsname, Automatik-Fächer, Warnlampen und Ordner mit den Symbolen darin.
Mit einem geöffneten Savegame kommen Name, Verein, Wappen, Kontostand, Festgeld, Fans, Porträt und Eintrittspreis
des Managers aus dem Spielstand (bei einem Savegame-Schreibtisch der gewählte Manager, sonst Manager 1), sonst
stehen Beispielwerte da. Das Datum im Kalender, die Platzierung, die Warnlampen und die Namen der Gegner sind
immer Beispielwerte. Tabellenkurve, „Letzte Spiele“ und „Direkter Vergleich“ zeigen nur Rahmen und Überschrift.
Die Vorschau ist eine Nachbildung nach den OpenBMH-Quellen, kein Bildschirmfoto des Spiels: Abweichungen im
Detail sind möglich.

### Ordner

Die Größe der drei Ordner-Schubladen berechnet das Spiel aus der Zahl der Symbole darin (Tabelle in `BMH.exe`);
Breite und Höhe lassen sich deshalb nicht einstellen. Ein Symbol, das nicht auf dem Schreibtisch liegt, steckt
in einem Ordner (Datensatz +13, Bits 0-6). Bei den Symbolen wählt man deshalb unter „Ort“ den Schreibtisch oder
Ordner 1 bis 3; der Editor passt die Größe der Ordner-Schubladen an. Schubladen lassen sich über „Angezeigt“
ausblenden.

## Wappen (Seite „Vereine“)

Neben den Feldern des gewählten Vereins steht sein Wappen (38 x 38 Pixel, 5-fach vergrößert) mit der Palette:
- **Zeichnen**: linke Maustaste zeichnet mit der gewählten Farbe, Strg+Klick füllt eine Fläche, rechte Maustaste
  nimmt die Farbe unter dem Zeiger auf. Strg+Z/Strg+Y oder die Knöpfe machen rückgängig und wiederholen.
- **PNG**: „Wappen als PNG speichern…“ und „Wappen aus PNG ersetzen…“ (PNG, BMP, GIF, JPG; jede Größe wird auf 38 x 38
  verkleinert). Beim Ersetzen werden durchsichtige Stellen mit dem typischen Hintergrundmuster der Wappen (Farben 92
  bis 95, je Pixel das häufigste der ersten 90 Vereine) gemischt und alle Farben der Palette angepasst.
- **Teilen**: Die Wappen stammen aus Atlas-Dateien `W\<n>.VGA` (8 Wappen je Datei, Wappen Nr. c in Datei c >> 3).
  Teilen sich mehrere Vereine eine Wappennummer, legt die erste Änderung automatisch eine eigene Kopie in einer freien
  Zelle an und trägt sie beim Verein ein (Nr. steht unter dem Bild). Sind alle Zellen der vorhandenen Dateien belegt,
  entsteht die nächste Datei. Höchstens 512 Wappen.
- **Speichern** (Strg+S) schreibt die geänderten Atlas-Dateien (mit einmaliger `.bak`) und `M3D.MAN`.
- In dieser Spieledatei haben 224 der 419 Vereine noch keine Atlas-Datei (das Spiel zeigt für sie ein Standardbild); sie
  bekommen die Datei beim ersten Zeichnen.
- Auf der Seite „Tabelle“ gibt es dasselbe Feld für ein Savegame: die Wappennummer des gewählten Vereins steht im
  Savegame (Block `ba378`, 419 Zellen zu 16 Bit; die oberen Bits bleiben). Gezeichnet und ausgetauscht wird in den
  gemeinsamen Dateien `W*.VGA`, umgehängt in der Datenbank (Seite „Vereine“) oder im Savegame (Seite „Tabelle“).
- Unter dem Bild steht „Wappen-Nr.“ mit „Zuweisen“: damit bekommt ein Verein ein anderes, schon vorhandenes Wappen.
  Die Tabelle zeigt nur die 168 Vereine der Ligen und Pokalrunden.

## Schriften

**BMH**: Tab „Schriften“, die zwei Dateien `F\BMH2.FNT` (Höhe 8) und `F\BMH3.FNT` (Höhe 6). **Eishockey Manager**: Menü
„Werkzeug › Schriften-Editor (EM.EXE)…“ öffnet ein eigenes Fenster; die drei Schriften Mini, Flow und NewBold sind in
`EM.EXE` eingebaut (Tabelle `1bbf:06cd`). Die vierte, „normal.font“, hat in der EXE nur einen Kopf und keine Zeichen.

- Links das Zeichenraster (96 Zeichen ab Code 32, in der BMH-Schrift ein Ersatzzeichen dazu), rechts das gewählte
  Zeichen stark vergrößert mit der Grundlinie in Rot. Ein Klick setzt oder löscht einen Punkt (je nachdem, was der
  erste Punkt der Mausbewegung war), die rechte Taste löscht. Rückgängig, Wiederholen, „Zeichen leeren“, Kopieren und
  Einfügen (auf ein Zeichen anderer Breite, abgeschnitten oder aufgefüllt).
- Die Sieben Zeichen `[ \ ] { | } ~` sind im Spiel die Umlaute Ä Ö Ü ä ö ü und ß (ISO 646-DE); das Feld über dem Raster
  nennt den Buchstaben. Die Textvorschau setzt einen beliebigen Text mit der Schrift, wie das Spiel es täte (Umlaute
  eingeben wie gewohnt).
- Bearbeitet werden die Punkte; die **Breite eines Zeichens bleibt**, damit Dateigröße und Aufbau unverändert bleiben.
  Bei BMH lässt sich zusätzlich der **Vorschub** (Abstand zum nächsten Zeichen, 0 bis 64 Pixel) setzen.
- Speichern schreibt die geänderten Schrift-Dateien beziehungsweise `EM.EXE` (jeweils mit einmaliger `.bak`). Eine
  unveränderte Schrift wird byte-identisch zurückgeschrieben (getestet). `EM.EXE` ist das Programm selbst: eine
  Sicherheitskopie vorher ist sinnvoll.

## Texte (BMH)

Der Tab „Texte“ bearbeitet `TEXTD.BLK` (bei der englischen Ausgabe `TEXTE.BLK`): die 1383 Texte des Spiels, Nummer =
laufende Nummer (0 = „Heim“, 1 = „Auswärts“, …). Die Datei hat einen 7-Byte-Kopf (Kennung, Puffergröße, eine unbekannte
Zahl) und danach die Texte mit 0-Byte getrennt (Format: OpenBMH `docs/formats/TEXTD.md`).

- **Liste** mit Nummer, Text, Länge in Bytes und der Breite in Pixeln mit der kleinen (BMH3) und der mittleren (BMH2)
  Schrift, damit man sieht, ob ein Text noch in sein Feld passt. Geänderte Texte tragen ein „*“.
- **Suchen** (Teil des Textes oder die Nummer) und „nur geänderte“. Das Eingabefeld unter der Liste ändert den gewählten
  Text; „Übernehmen“ oder ein Klick auf einen anderen Text übernimmt ihn (bei ungültiger Eingabe bleibt man auf dem
  Text und die Statusleiste sagt warum). „Auf Original“ stellt den Text der geladenen Datei wieder her, darunter steht
  der Originaltext. Rückgängig und Wiederholen gelten für alle Änderungen.
- **Schreibweise**: Die sieben Zeichen `[ \ ] { | } ~` sind im Spiel die Umlaute Ä Ö Ü ä ö ü und ß; sie werden als diese
  Buchstaben angezeigt und eingegeben. Zeichen, die der Editor nicht darstellt (Steuerzeichen, Codes ab 127), stehen als
  `\n`, `\r` und `\xNN`; ein getippter Rückstrich beginnt so eine Schreibweise. Andere Zeichen (zum Beispiel „€“) gibt
  das Spiel nicht aus und werden abgelehnt.
- **Länge**: Texte dürfen länger oder kürzer werden, das Spiel liest sie beim Start der Reihe nach ein. Der Puffer im
  Kopf (DIAMOND: 25735 Bytes für 25321 Bytes Text) wächst beim Speichern mit, wenn nötig (höchstens 65535 Bytes).
  Einige Routinen im Spiel kopieren eine feste Zahl Bytes ab einem Text und nehmen die folgenden Texte mit; ändert man die
  Länge eines solchen Textes, kann das Folgen haben (OpenBMH: `TextDb::raw`). Beim Ändern von Texten mit Platzhaltern
  (zum Beispiel `%`) lieber Länge und Zeichen beibehalten.
- Eine unveränderte Datei wird nicht neu geschrieben; sonst entsteht einmalig `TEXTD.BLK.bak`.

### Hilfe zu den Texten

- **Bereich**: Die Spalte „Bereich“ und das Auswahlfeld daneben gruppieren die Texte (zum Beispiel Bank, Stadion,
  Transfermarkt, Verträge, Fehlermeldungen; 133 Bereiche). Die Suche findet auch den Bereich und den vorgeschlagenen Namen.
- **Hilfefeld** unter den Schaltflächen: Bereich, vorgeschlagener Name des Textes (zum Beispiel `bankButtonWithdraw`), die
  Art (Beschriftung, Meldung, Textbaustein, Dialogtext, Dateiname, leer) und, wo bekannt, eine kurze englische Angabe zur
  Verwendung. Textbausteine setzt das Spiel mit anderen Teilen oder Zahlen zusammen: dort Länge und Platzhalter erhalten.
- **Vergleich**: „Vergleichsdatei laden…“ zeigt zu jedem Text den Text einer zweiten Datei (zum Beispiel der englischen
  `TEXTE.BLK`) schreibgeschützt daneben, zum Übersetzen oder Abgleichen. Liegt eine `TEXTE.BLK` im Spielordner, wird sie
  automatisch geladen.
- Die Namen, Arten und Hinweise stammen aus dem Textverzeichnis von OpenBMH (`docs/formats/TEXTD_INVENTORY.md`), das sie aus
  dem Programm abgeleitet hat. Die deutschen Bereichsnamen sind eine Deutung dieser Namen, keine Dokumentation des Spiels.
  Spieltexte selbst sind nicht im Editor enthalten. Neu erzeugen: `perl tools/gen_text_hints.pl <textd_inventory.csv> > src/editor/text_hints.inc`.

## Bundesliga Manager 97 / 98

`eddis2000.exe` erkennt den Ordner von **BM98** (`BM98.EXE`, `DATEN\M3D.MAN`) und von **BM97** (`BM97.EXE`) und öffnet ein eigenes
Fenster. Es gibt dort keine Quellen des Spiels; die Dateiformate stammen aus den Analysen von OpenBM98 (die Datenbank
von BM98 ist die von BMH, erweitert) und wurden hier an den Dateien geprüft. Bearbeitet wird nur, was entschlüsselt ist:

| Seite | Datei | Inhalt |
|---|---|---|
| Namen | `DATEN\M3D.MAN` | Namen der Vereine (419), Schiedsrichter (50), Stadien (168) und der Zusatznamen (168, vermutlich Städte) |
| Spieler | `DATEN\M3D.MAN` | Name und Position der 2574 Spieler, Verein (Kader nach dem BMH-Schema gelesen, in den Ligen 138 Vereine mit mindestens 11 Spielern) |
| Texte | `TEXT\TEXTD.BLK` | wie bei BMH (7-Byte-Kopf, 1382 Texte), aber mit der Zeichentabelle von Windows/DOS (ä = 0x84, ö = 0x94, ü = 0x81, ß = 0xE1, Ä = 0x8E, Ö = 0x99, Ü = 0x9A); alle anderen Codes ab 127 stehen als `\xNN`. Es gibt noch keine Hilfe zu den Texten (die Nummern der Hilfe gelten für BMH) |
| Bilder | `GRAFIK\GFX.BIN` | 969 Bilder (die Tabelle hat Platz für 4000), jedes `Breite x Höhe x 2` Bytes RGB565 ohne Palette und ohne Packen; Zeichnen mit freier Farbwahl (Stift, Füllen, Pipette), PNG speichern und ersetzen |
| Spielstand | `SAVE\SPIELn\game.97` | Spielstand V2.80 öffnen (Dialog, Startordner `SAVE`): Kasse, Kreditlimit, Tageszähler, Namen; siehe unten |
| Töne | `SOUNDS\`, `KOMMENT\`, `CDSOUND\` | Die WAV-Dateien des Spiels (einfache RIFF/WAVE-Dateien): Liste mit Format und Dauer, Abspielen, als WAV speichern, durch eine andere PCM-WAV ersetzen. Die Sicherung `<Name>.wav.bak` entsteht beim ersten Ersetzen; es wird sofort geschrieben, nicht erst mit Strg+S |
| Manager-Fotos | `MANAGER\M01.PCX` … | Die 13 Porträts (104 x 112, 256 Farben, ZSoft-PCX): Anzeige 3-fach, als PNG speichern, aus PNG ersetzen (auf Größe und Palette der Datei gebracht, nächste Palettenfarbe), „Auf Original“. Strg+S schreibt, `.bak` je Datei beim ersten Mal; alle 13 Originale werden byte-identisch wieder kodiert |
| Bilder (ALL) | `WAPPEN\*.ALL`, `FASTGFX\*.ALL`, `GRAFIK\*.ALL` | Alle Bilddateien der Kennung „ALLF“: die 280 Vereinswappen (256 x 256, gepackt), die Symbolblätter und die Bilder in GRAFIK. Anzeige, als PNG speichern, aus PNG ersetzen (auf die Größe angepasst; durchsichtig = Schlüsselfarbe Grün 0x07E0), „Auf Original“. Das Spiel speichert jedes Bild zweimal (RGB565 und RGB555); beim Ersetzen werden beide geschrieben, ein gepacktes Bild wird wieder gepackt (die Datei wird meist kleiner). Bilder, die nur 8 Bit haben, werden gezeigt, aber nicht bearbeitet |
| Schriften | `FONT\*.FNT` | Die sechs Schriften (HELV08/09/11/13, AR20, AR24): Zeichenliste mit Breite, Vergrößerung des Zeichens zum Malen (Klick = malen, Rechtsklick = Farbe aufnehmen), Beispieltext in der Schrift, ganzen Schriftstreifen als PNG speichern oder aus PNG ersetzen. Breite und Lage der Zeichen bleiben, nur die Pixel in den Farben der Schrift ändern sich; das Leerzeichen wird nicht bearbeitet |

- Eine unveränderte `M3D.MAN` wird byte-identisch zurückgeschrieben (getestet mit `M3D.MAN` und `M3DE.MAN`). Neue Namen werden
  hinten an den Pool gehängt, die Verweise zeigen darauf. Alle anderen Tabellen bleiben, wie sie sind (auch die noch nicht
  verstandenen Spielerwörter, Bewertungen und Flags).
- Namen enthalten das Spiel nur im Zeichensatz oben; andere Zeichen (zum Beispiel „€“) werden abgelehnt. Einzelne Zeichen mit
  anderen Codes ab 127 im Original zeigt der Editor als „?“; sie bleiben in der Datei, solange der Name nicht bearbeitet wird.
- `GFX.BIN` ist 51 MB groß. Beim ersten Speichern entsteht eine Sicherungskopie `GFX.BIN.bak` (gleich groß), danach werden nur
  die geänderten Bilder an ihrer Stelle in die Datei geschrieben. Ein Bild behält immer seine Größe; beim Ersetzen aus einer
  Bilddatei wird sie auf die Größe des Bildes im Spiel angepasst (durchsichtige Stellen lassen das alte Bild stehen).
- **Nicht enthalten**, weil das Format noch nicht entschlüsselt ist: `ALPHA1.IMG` (kein Ladecode gefunden),
  die Aufstellungsvorlage `M3.DAT` (anders als bei BMH) und der Schreibtisch `M3.MEN`
  (Größe und Symbole von BM98 sind nicht belegt). Für **BM97** wurde nichts davon an Originaldateien geprüft; die Seiten sind
  dieselben, aber ohne Gewähr.
- Die Seite „Namen“ und die Club-Filter der Spielerseite nennen die Liga; Test: `bm98_tests <BM98-Ordner>` (`-DBM98_DATA=<Ordner>` beim Konfigurieren).

### Spielstand (game.97)

- Das Format ist der Behälter des BMH-Savegames (`KRON_FBM`, rollender Schlüssel, Prüfsumme), aber mit der Version **V2.80** und einem
  eigenen Zustandsaufbau (nach den Analysen von OpenBM98). Andere Versionen werden abgelehnt. Die Seite „Spielstand“ öffnet eine
  Datei über einen Dialog; Strg+S speichert sie zusammen mit den anderen geänderten Dateien.
- Bearbeitbar: **Kasse** und **Kreditlimit** des gewählten Managers (vier Menschen-Slots und ein Hilfskontext), der **Tageszähler**
  (0 = 04.07.1998; das Datum wird nach dem gregorianischen Kalender ab diesem Tag gezeigt) und die **Namen** der vier Namenspools.
  Die Kopfzeile zeigt die lesbaren Angaben aus dem Vorspann (Datum, Manager, Verein) und warnt, wenn die Prüfsumme nicht stimmt.
- Alles andere (der übrige Zustand, 7780 Zusatzbytes, Vorspann, Schlüssel) bleibt Byte für Byte erhalten. Ein unverändert
  gespeicherter Spielstand ist byte-identisch; beim ersten Speichern entsteht `game.97.bak`, danach wird die geschriebene
  Datei erneut gelesen und geprüft.
- Getestet mit einem echten Spielstand der Referenz-Installation (`bm98_save_tests <game.97>`, beim Konfigurieren
  `-DBM98_SAVE=<Datei>`): Prüfsumme, Verein des Managers, Namen, Bearbeitung, Neu-Laden. **Nicht** geprüft: dass das Spiel einen
  bearbeiteten Spielstand lädt; bitte zuerst an einer Kopie ausprobieren. Der Tageszähler wird vom Spiel mit seinem eigenen Kalender
  gedeutet; weite Sprünge können Ereignisse (Saisonwechsel, Verträge) überspringen.

### Wappen und andere ALLF-Bilder (Entschlüsselung)

Das Packverfahren der Wappen stammt aus dem Spielcode: `BM98.EXE` lädt ALLF-Dateien in `sub_40E4C7` und entpackt mit `sub_4DB554`
(rückwärts laufendes LZ: gepackte Bytes werden vom Ende zum Anfang gelesen, das Ergebnis vom Ende zum Anfang geschrieben). Der
Entpacker ist in `src/formats/bm98_allf.cpp` nachgebaut; alle 279 lesbaren Wappen von BM98 und alle ALLF-Dateien von BM97
(1140 Dateien in WAPPEN, FASTGFX und GRAFIK) entpacken mit der im Spiel gebildeten Prüfsumme, `WAPPEN\FLAG41.ALL` hat im Original eine
falsche Prüfsumme (das Spiel lehnt sie ebenfalls ab) und bleibt unlesbar. Der eigene Packer ist ein einfacher
Greedy-Packer (kleiner als roh, größer als das Original); sein Ergebnis wird beim Speichern wieder entpackt und verglichen.
Ungeänderte Bilder werden Byte für Byte aus der Originaldatei zurückgeschrieben. Test: `allf_tests <Spielordner> [Ordner für BMP-Abzüge]`.

### ALPHA-Überlagerungen (`GRAFIK\ALPHA<n>.IMG`)

Auch diese Dateien („IMAG“, Menü- und Fensterhintergründe, Balken) werden mit dem Entpacker des Spiels gelesen (`sub_40DC84`,
dasselbe Packverfahren wie bei ALLF). Entpackt sind es fünf Teile je Pixel: eine 8-Bit-Alpha-Ebene (Stufen 0 bis 15), danach das
Farbbild als RGB555 und als RGB565. Die Bildgröße steht nicht in der Datei, das Spiel kennt sie je Dateinummer (Tabelle in der EXE,
im Editor nachgebaut). Alle 40 lesbaren Dateien von BM98 und BM97 entpacken. Bearbeitet werden nur Dateien mit bekannter Größe
(beim Ersetzen werden beide Farbebenen geschrieben, die Alpha-Ebene bleibt); bei den anderen (zum Beispiel `ALPHA15` bis `ALPHA19`,
bei denen die Tabelle nicht zu den Daten passt) wird die Form nur geschätzt und das Bild nur angezeigt und exportiert. Andere `.IMG`-Dateien
sind kein IMAG: `SPIESTAT.IMG` ist ein ALLF und erscheint bei „GRAFIK (Bilder)“; `STADION.IMG`, `SPKO0.IMG`, `HAND.IMG`, `KARTEN.IMG`
und `ALPHA41.IMG` (roher Block ohne Kennung) sind nicht entschlüsselt.

### Schriften (`FONT\*.FNT`)

Auch das Schriftformat stammt aus dem Spielcode (`BM98.EXE`, Laderoutine `sub_40B01A`); die genaue Dateigröße aller sechs Dateien von BM98 und
BM97 stimmt mit dem Aufbau überein: 4 Byte Kennung („FONT“, bei AR20/AR24 „TNOF“), 768 Byte Palette, erstes und letztes Zeichen (32 bis 255), Höhe,
ein Wert „extra“, pro Zeichen die x-Lage im Streifen und die Breite, danach der Streifen als 8-Bit-Bild (Palettenindizes, Index 0 =
Hintergrund) und ein Endbyte. Die Vorschau nimmt die Palette der Datei; eine Palette aus lauter Nullen ersetzt das Spiel durch Schwarz/Weiß, das macht der
Editor ebenso. Eine unveränderte Schrift wird Byte für Byte zurückgeschrieben (geprüft an allen Dateien). Nicht untersucht: das genaue Verhalten
des Spiels beim Zeichnen (Zeilenabstand = Wert „extra“ ist vermutet) und wozu bei AR20/AR24 das Leerzeichen dieselben Spalten wie das „!“ belegt.

### Rohbilder, Spielerbilder und ALPHA41

Die übrigen Bilddateien haben keinen Kopf und werden mit festen Größen gelesen, wie es der Spielcode tut (nach den Stellen in `BM98.EXE`):

| Datei | Inhalt |
|---|---|
| `GRAFIK\HAND.IMG` | 5 Bilder 60 x 54, nur RGB565 |
| `GRAFIK\KARTEN.IMG` | 1 Bild 114 x 23 (Karten), RGB565 und dahinter die RGB555-Fassung |
| `GRAFIK\SPKO0.IMG` | 1 Bild 160 x 90 (ein Torwart-Foto), RGB565 und RGB555; im gefundenen Code wird der Dateiname nicht verwendet |
| `GRAFIK\STADION.IMG` | 116 Bilder, eine Tabelle von Adressen am Anfang, je Bild Breite, Höhe, RGB565, RGB555 (das Stadion von oben, Rahmen, Tafeln) |
| `WAPPEN\WAPPEN.IMG` | 131 kleine Wappen 56 x 56 (Listen, Namensleisten, Statistikseite), je Wappen zwei Bilder hintereinander: RGB555, dann RGB565; Farbe 0 = durchsichtig |
| `SPBILDER\SPPIC.BIN` | 2600 Spielerporträts 40 x 46, RGB565, je 3680 Byte; das Spiel liest Bild Nr. (Spieler-Nr. modulo 2599) |
| `GRAFIK\ALPHA41.IMG` | wie die anderen ALPHA-Dateien, aber ohne „IMAG“-Kopf: roh 5 Ebenen für 640 x 480 |

**Spielerfoto-Assistent (BM97/98):** Auf der Seite „Spieler“ öffnet **Spielerfoto ändern…** den Porträt-Assistenten (Foto laden, Ausschnitt, Helligkeit/Kontrast/Sättigung,
Vorschau „Neu“ gegen „Bisher“) mit dem Kader des Vereins des gewählten Spielers; der gewählte Spieler ist vorausgewählt. BM98 schreibt das Bild als RGB565 in `SPBILDER\SPPIC.BIN`,
BM97 in die PCX `SPBILDER\nnnn.PCX` des Spielers (8 Bit, eigene Palette der Datei, Farben werden darauf abgebildet). Das Spiel wählt das Foto so (BM97.EXE `sub_AADF5`, bestätigt
durch die Dokumentation von OpenBM98): Spielernummer der `M3D.MAN` (= Nummer in der Spielerliste, 12 Bit des Kaderworts) modulo 2599; Kahn ist Nr. 180, sein Foto also `0180.PCX`
bzw. Bild 180 in `SPPIC.BIN`. Die mitgelieferten Fotos sind einheitlich aufgenommene Köpfe (gleiches Trikot, gleicher Hintergrund); ob ein Foto dem echten Spieler ähnelt,
legt allein die Datei fest. Test `portraits` (BM98 und BM97: ersetzen, schreiben, neu lesen, andere Fotos unverändert, Sicherung).

Alle erscheinen auf der Seite „Bilder (ALL)“ unter „GRAFIK (Rohbilder)“ (dort auch die kleinen Wappen „Wappen klein n“ aus `WAPPEN.IMG`) und „SPBILDER (Spielerbilder)“ (Anzeige, PNG speichern, aus PNG ersetzen).
Beim Ersetzen wird in der Containerdatei nur der Bereich des Bildes geändert (getestet: bei SPPIC.BIN und STADION.IMG ändern sich nur Bytes des
gewählten Bildes, die Dateigröße bleibt); die RGB555-Fassung wird mitgeführt. `SPPIC.BIN` ist 9,5 MB, die Sicherung `.bak` entsteht beim ersten Speichern.
Offen bleiben: `ALPHA0.IMG` (kein Bild im Format Breite mal Höhe, das Spiel liest Kacheln zu 4096 Byte) und `ALPHA1.IMG`, `ALPHA50.IMG`, `ALPHA51.IMG` (Größen unbekannt, nur Anzeige geschätzt).

### Kacheln (`ALPHA0.IMG`, `ALPHA50.IMG`, `ALPHA51.IMG`)

Diese drei IMAG-Dateien enthalten keine Bilder im Format „Breite mal Höhe mal fünf Ebenen“, sondern Kacheln. Die Anordnung steht in den Ladefunktionen
des Spiels (`sub_4A030E`, `sub_4A18BF`, `sub_48E9DB`) und wurde an den entpackten Größen geprüft (40960, 62720 und 400 Byte):

| Datei | Inhalt |
|---|---|
| `ALPHA0.IMG` | 64 x 64: zwei 8-Bit-Masken, danach zwei Knopfbilder (zum Beispiel der Fußball) je als RGB565 und RGB555 |
| `ALPHA50.IMG` | zwei 8-Bit-Streifen 98 x 320 |
| `ALPHA51.IMG` | ein 8-Bit-Bild 20 x 20 (eine weiche Maske) |

Auf der Seite „Bilder (ALL)“ unter „GRAFIK (Kacheln ALPHA0, 50, 51)“. 8-Bit-Kacheln sind Stufen (0 bis 15, gezeigt als Grau, beim Ersetzen aus Graustufen zurückgerechnet);
bei den Knöpfen wird die RGB555-Fassung mitgeführt. Beim Speichern wird die IMAG-Datei neu gepackt (kleiner als roh, größer als das Original), gelesen und verglichen.
Die Bedeutung der Masken (Überblendung im Spiel) ist vermutet. `ALPHA1.IMG` (253440 Byte entpackt) wird im gefundenen Code nirgends geladen und bleibt bei den Überlagerungen mit geschätzter Form.

## Bundesliga Manager Professional (BMP)

Der Editor erkennt den Spielordner von **BMP** (`BMP.EXE`, `MANA.DAT`, Ordner `PIC`; auch ein Oberordner mit einem Unterordner `BMP`) und öffnet ein eigenes
Fenster. Die Formate stammen aus der Dokumentation des Ports **bundesliga-manager-rs** (MIT-Lizenz, `docs/re/*.md`, aus `BMMAIN.EXE` abgeleitet) und wurden hier an den echten
Dateien (BMP 2025-26 aus der Sammler-Box) geprüft.

| Seite | Datei | Inhalt |
|---|---|---|
| Vereine | `MANA.DAT` | 200 Vereine (Name bis 22 Zeichen, Stärke Abwehr/Mittelfeld/Angriff, Wappennummer der 64 deutschen); Filter nach Liga (1. und 2. Bundesliga, Amateure, Ausland) |
| Spieler | `MANA.DAT` | 20 Spielernamen (bis 25 Zeichen) je deutschem Verein |
| Spielstand | `*.MAN` | Spielstand öffnen (Dialog): Namen der Manager (4), der Vereine (200) und der Spieler (151) im Spielstand; Spielstand-Nr., Stufe, Prüfsumme |
| Bilder | `PIC\*.VGA`, `PIC\*.CP`, `PIC\1.PAL` | Alle 162 Bilder: 154 Sprites (Wappen, Stadien, Symbole, Fotos) und 8 Vollbilder (320 x 240). Anzeige mit einer der 3 Paletten, als PNG speichern, aus PNG ersetzen (auf Größe und Palettenfarben gebracht), „Auf Original“ |
| Wappen | `PIC\80..143.VGA`, `MANA.DAT` | Die 64 deutschen Vereine mit ihrem Wappen (38 x 38): Malen mit den 32 Spielfarben (Klick = malen, Rechtsklick = Farbe aufnehmen), aus PNG ersetzen, auf Original. Die Wappennummer ändert man auf der Seite „Vereine“ |

- `MANA.DAT` (38864 Byte) ist unverschlüsselt und wird byte-genau zurückgeschrieben; Namen im Zeichensatz des Spiels (Großbuchstaben, ä ö ü ß). Neue Namen füllen das Feld mit Nullen auf.
  Das Team-Programm `TEAMED.EXE` des Spiels berechnet die Stärken der Vereine 0 bis 63 beim Speichern neu; hier werden die Werte so übernommen, wie man sie eingibt.
- Spielstände (`*.MAN`, 34381 Byte): rollender Schlüssel (`c = K + (K xor p)`, `K += 0xd7`), zwei Prüfsummen, Rohbytes am Anfang und Ende. Ein unveränderter Spielstand wird Byte für Byte
  zurückgeschrieben (geprüft). Die Vereinsreihenfolge im Spielstand ist gemischt: der Verein eines Managers steht über seinen Index in der **Tabelle des Spielstands**, nicht in `MANA.DAT`.
  Weitere Zahlenfelder bearbeitet die Seite „Spielstand-Werte“ (siehe unten); Kalender, Tabellen und Spielplan sind nicht dabei. Das Spiel verweigert das mehrfache Laden desselben
  Spielstands in einer Sitzung (Spielstand-Nr.); bearbeitete Spielstände zuerst an einer Kopie ausprobieren.
- Test: `bmp_tests <BMP-Ordner>` (`-DBMP_DATA=<Ordner>` beim Konfigurieren). **Nicht geprüft:** dass das Spiel bearbeitete Dateien lädt.
- Bilder: Die Dateien enthalten nur Palettenindizes (Sprites 0 bis 31, Fotos 0 bis 15 als Graustufen, Vollbilder bis 254); die Farben stammen aus `PIC\1.PAL`. Das Packverfahren (RLE) ist das des Spiels:
  von den 162 Dateien packt der Editor 155 Byte für Byte genauso; bei 7 (6 Vollbilder und 1 Sprite) trennt die Originaldatei lange Läufe anders (vermutlich mit einem anderen Programm erzeugt), das Bild bleibt
  in jedem Fall gleich. Unveränderte Bilder werden nicht neu geschrieben, beim Speichern entsteht je Bild einmalig `.bak`. `WAPPEN*.LBM` (IFF-Vorlagen für den Import im Team-Programm) werden nicht gelesen; Wappen
  kommen aus PNG. Die Wappennummer (Bild) eines Vereins ändert man auf der Seite „Vereine“.
- Geplant (noch nicht enthalten): Wiedergabe der FM-Musik (OPL2-Nachbau); weitere Spielstandfelder, die auch im Port noch nicht gedeutet sind.

### Torszenen (BMP)

Die Szenen liegen in `TORE\<Nr>.T` (Tor) und `.V` (Chance vergeben), mit dem Zusatz `E` (Elfmeter) oder `J` (Scherzszene). Die Formatbeschreibung stammt aus dem Port
bundesliga-manager-rs (`docs/re/tore.md`); alle **174 Dateien** dieser Ausgabe werden eingelesen und Byte für Byte identisch zurückgeschrieben. Eine Szene besteht aus bis zu 127 Bildern mit je einer Kamera
(Ausschnitt 182 x 96 im Spielfeldbild) und 27 Figuren (x, y, Figurennummer); dazu kommen vier Ton-Auslöser (Bildnummer für die Töne 2 bis 5) und der Name des Autors.

Seite „Torszenen“ des BMP-Fensters:

- Liste der Szenen, Bildregler und **Abspielen** (etwa 9 Bilder pro Sekunde wie im Spiel).
- Das Bild wird wie im Spiel zusammengesetzt (Spielfeld `PIC\26`, Figurentafel `PIC\27`, Tore `PIC\29`, Palette 1); ein weißer Rahmen zeigt die Kamera, ein roter die gewählte Figur.
- **Klick auf eine Figur** wählt sie, **Ziehen** verschiebt sie; die Zahlen x, y und die Figurennummer lassen sich auch eintippen. Ein **Klick in die Figurentafel** setzt die Figur (0 bis 58 Mannschaft A, 59 bis 117 Mannschaft B, 118 bis 139 Schiedsrichter u. a., ab 142 Ball, 1000/1024 die Tore).
- **Bild kopieren / löschen** (1 bis 127 Bilder; die Ton-Auslöser wandern mit), Kamera, Ton-Bilder und Autor pro Szene.
- Das Spiel spiegelt Szenen beim Tor der zweiten Mannschaft selbst; der Editor zeigt und speichert die Datei, wie sie ist. Strg+S schreibt (beim ersten Mal `.bak`). Test: `bmp_tests` prüft Einlesen, Rückschreiben, Rendern, Bearbeiten und Speichern.
- **Nicht geprüft:** dass das Spiel eine bearbeitete Szene abspielt. Das Zeichnen ist nach der Beschreibung im Port nachgebaut; ein Vergleich mit dem laufenden Spiel Bild für Bild wurde hier nicht gemacht.

### Töne (BMP)

Seite „Töne“: die fünf Töne von `SOUND\DIGI.VOC` (Pfiff bei Karten, Torjubel, Publikum als Schleife, Verletzung, Chance vergeben) und die FM-Titelmusik `SOUND\BM2TITLE.CMF`.
Formate nach `docs/re/voc.md` und `cmf.md` des Ports bundesliga-manager-rs. `DIGI.VOC` besteht aus **fünf vollständigen Creative-Voice-Dateien hintereinander**; das Spiel liest sie mit festen Längen
(7018, 16080, 29084, 22331 und 15813 Byte, eine Tabelle in der EXE). Darum bleibt die Dateigröße beim Ersetzen immer gleich.

- **Abspielen** (Windows), **als WAV speichern** (8 Bit, Mono, mit der Abtastrate des Platzes: 10000 oder 20000 Hz).
- **Durch WAV ersetzen**: PCM-WAV mit 8 oder 16 Bit, Mono oder Stereo, beliebige Rate; der Ton wird auf die Rate des Platzes umgerechnet (linear), auf die Länge gebracht (zu lang = abgeschnitten, zu kurz = Stille)
  und in den Block des Platzes geschrieben. Alle anderen Bytes (Kopf, Wiederholungsblock des Publikums, Endekennzeichen) bleiben (im Test geprüft: es ändern sich nur Samplebytes des gewählten Platzes).
- **Titelmusik**: als Datei speichern oder durch eine andere CMF-Datei ersetzen (Kennung „CTMF“ wird geprüft). Die Noten bearbeitet die Seite „Musik“ (siehe unten).
- Strg+S schreibt; beim ersten Mal entsteht `.bak`. **Nicht geprüft:** dass das Spiel einen ersetzten Ton abspielt; die Wiedergabe der Titelmusik und der Töne im Spiel geschieht mit Sound-Blaster-Treiber (im DOSBox-Aufbau der Sammler-Box).

### Schriften (BMP)

BMP hat keine Schriftdateien: drei einfarbige Schriften (`micro4` 6 Pixel hoch, `flow` 8 Pixel, die Hauptschrift der Oberfläche, und `newbold` 16 Pixel, nur Großbuchstaben) sind in `BMP.EXE` eingebaut
(Beschreibung in `docs/re/font.md` des Ports bundesliga-manager-rs). Die EXE ist mit **EXEPACK** gepackt. Der Editor entpackt sie, merkt sich für jedes Byte, woher es in der gepackten Datei stammt, und ändert
Glyphbits **direkt in der gepackten Datei**, wo EXEPACK sie als einfache Bytes (Kopierbefehl) abgelegt hat. Die Dateigröße bleibt gleich; beim Speichern wird die geänderte Datei erneut entpackt und mit dem
bearbeiteten Abbild verglichen.

- Seite „Schriften“: Schrift wählen, Zeichen wählen (Slots 0x20 bis 0x7E; die Umlaute sitzen auf `[ \ ] { | } ~` = Ä Ö Ü ä ö ü ß), Zeichen vergrößert bearbeiten (Klick = Pixel setzen, Rechtsklick = löschen;
  rote Linie = Grundlinie), Beispieltext in der Schrift.
- Breite und Lage der Zeichen bleiben. Zeichen, die in einem gepackten Lauf der EXE liegen (zum Beispiel leere Zeichen), sind mit „(fest)“ markiert und lassen sich nicht ändern: in `micro4` 95 von 95 Zeichen bearbeitbar, in
  `flow` 88 und in `newbold` 63. Einige Zeichen teilen sich ein Bild (zum Beispiel die Kleinbuchstaben von `newbold` mit den Großbuchstaben); der Editor weist darauf hin.
- Strg+S schreibt die EXE (beim ersten Mal `BMP.EXE.bak`). Test: Entpacken und Lesen der echten `BMP.EXE`, Ändern eines Bits ändert genau ein Byte der Datei, erneutes Entpacken passt.
- **Nicht geprüft:** dass das Spiel mit der geänderten EXE startet und die Schrift zeigt; geändert wird nur ein Datenbyte, aber die EXE wird von keinem Prüfsummenverfahren im Editor geschützt (EXEPACK hat keine).
  Bitte zuerst an einer Kopie des Spielordners probieren.

### Spielstand-Werte (BMP)

Die Seite „Spielstand-Werte“ bearbeitet die Zahlenfelder des geöffneten Spielstands (Seite „Spielstand“ → „Spielstand öffnen“). Der Aufbau der Datensätze stammt aus `docs/re/logic/state.md` und dem Quelltext
`state.rs` des Ports bundesliga-manager-rs; an der echten Datei bestätigt: Manager 0 hat Kontostand 1 500 000 DM (Startwert) und den Verein 42 (Borussia Dortmund), der erste Kaderplatz ist der Torwart „G. KOBEL“.
Oben wählt man die Tabelle, links die Zeile, rechts ändert man die Zahlen und drückt „Übernehmen“.

| Tabelle | Zeilen | Felder |
|---|---|---|
| Manager | 4 | Verein-Nr., Kontostand, Fans, Beliebtheit, Meistertitel, Pokalsiege, Liga, Trainingsstärke, Aufstellungsregler, 7 Stadionwerte (aktuell), Bankkredite (Restschuld, Zins) |
| Vereine | 200 | Form, aktuelle Stärke und Basisstärke (Abwehr, Mittelfeld, Angriff) |
| Spieler | 151 | Alter, drei Fähigkeiten (der Mittelwert wird mitgeführt), Positionswert (0–24 Tor, 25–49 Abwehr, 50–74 Mittelfeld, 75–99 Sturm), Besitzer, Saisontore und -spiele, Verein |
| Kader | 25 Plätze je Kader (4 Manager und Transferliste) | Spieler-Nr., Karten, Tore, Spiele, Status (frei, gesperrt, verletzt), Aufstellungsplatz, Vertragsjahre, Leihe, Sperre, Tendenz, Fähigkeiten, Erschöpfung |

- Geprüft wird nur der Zahlenbereich des Feldes (Byte 0 bis 255, 32-Bit-Zahlen mit Vorzeichen), **nicht der Sinn**: ein Kader mit doppelter Spieler-Nr. oder ein Kontostand von mehreren Milliarden kann das Spiel durcheinanderbringen.
  Der Kontostand wird in DM als 32-Bit-Zahl gespeichert. Bearbeitete Spielstände zuerst an einer Kopie ausprobieren; das Spiel lehnt außerdem einen Spielstand ab, dessen Nummer in der laufenden Sitzung schon geladen wurde.
- Die Stadionwerte heißen nach dem Port: Eintrag 4 Flutlicht, 5 Anzeigetafel, 6 Zustand, 7 Komfort (die ersten drei sind Größenwerte); es werden die aktuellen Werte bearbeitet, nicht die im Bau befindlichen.

### Musik (BMP)

Die Seite „Musik“ zerlegt `SOUND\BM2TITLE.CMF` (Creative Music File, nach `docs/re/cmf.md` des Ports bundesliga-manager-rs): 12 FM-Instrumente (je 16 Byte OPL-Registerwerte), danach eine MIDI-ähnliche Spur ohne
„MTrk“-Kopf (hier 7871 Ereignisse, davon 3926 Noten, 18761 Ticks bei 96 Ticks je Sekunde = 195 Sekunden). Die unveränderte Datei wird Byte für Byte zurückgeschrieben (geprüft), einschließlich
Running Status und Längenangaben.

- **Ereignisliste:** Nr., Zeit, Delta, Kanal, Ereignis (Note an/aus, Controller, Programm, System), Werte (bei Noten die Tonhöhe mit Namen, zum Beispiel „45 A2“, und die Anschlagstärke). Zeile wählen, **Delta** und
  **Werte** ändern (0 bis 127), „Ereignis übernehmen“; **Ereignis löschen** schiebt die Zeit auf das nächste Ereignis (die Zeitpunkte der übrigen bleiben).
- **Instrumente:** die 11 Registerwerte (Modulator m und Träger c: 20, 40, 60, 80, E0 und C0) ändern.
- **Tempo** (Ticks je Sekunde, im Original 96) und **alle Noten transponieren** (±48 Halbtöne, nur wenn keine Note den Bereich 0 bis 127 verlässt).
- Änderungen gehen sofort in die Seite „Töne“ (Titelmusik, ganze Datei); Strg+S schreibt `BM2TITLE.CMF` (beim ersten Mal `.bak`).
- Es gibt **keine Wiedergabe**: die Musik ist für den FM-Chip (OPL2) geschrieben und der Editor enthält keinen Nachbau. Zum Hören bitte im Spiel (DOSBox mit Sound-Blaster-Emulation) starten.
  Nicht geprüft: dass das Spiel eine geänderte Musik spielt; der Treiber des Spiels erwartet, dass die Spur mit dem Ende-Ereignis (FF 2F) endet, das der Editor nicht löschen lässt.

## Diamond 3.7

Der BMH-Teil ist gegen die Dateien von BMH 2026-27 DIAMOND-Edition 3.7 geprüft (alle Tests mit diesem Ordner grün):
`M3D.MAN`, Savegames, `TEXTD.BLK`, Schriften, Bilder, Schreibtisch und die Wappen. Die Wappen liegen in `W\<n>.VGA`
(je 8 Wappen, Nummer 0 bis 511); 3.7 hat 30 solcher Dateien (bis `52.VGA`), also deutlich mehr internationale
Wappen als das Originalspiel, und der Editor liest und schreibt sie wie die übrigen.

Ein Unterschied: `TEXTD.BLK` von 3.7 hat 1382 statt 1383 Texte (die Verletzung „Knorpelabsplitterung (Knie)“ fehlt, alles
dahinter rückt um eins nach vorn). Die Hilfe zu den Texten (Name, Bereich) berücksichtigt das automatisch.

### Ein Vereinswappen steckt in BM97/98 an vier Stellen

Wer ein Wappen austauscht, muss alle vier ändern, sonst bleibt irgendwo das Original zu sehen:
`WAPPEN
nnT.ALL` (256 x 256, großes Bild), `WAPPEN\Wnn.ALL` (Streifen mit 64 Wappen zu 56 x 56, Schreibtisch oben rechts), `GRAFIK\WAPICONS.ALL`
(Symbolblatt) und `WAPPEN\WAPPEN.IMG` (131 Wappen 56 x 56: Listen, Titelleiste, Statistikseite). Die letzte Datei war bis 0.1 im Editor nicht
enthalten; sie steht jetzt unter „GRAFIK (Rohbilder)“ als „Wappen klein n“. Offen: welche Nummer in `WAPPEN.IMG` zu welchem Verein gehört (bei Dresden Nr. 3 als
Vermutung aus der Reihenfolge der Bilder) und das große Vereinsbild der Zentrale (Wappen vor dem Spieler), dessen Datei noch nicht gefunden ist.

### Wappen-Assistent (BM97/98)

Auf der Seite „Bilder (ALL)“ öffnet der Knopf **Wappen-Assistent…** ein Fenster, das aus einem einzigen Logo alle Wappen-Versionen eines Vereins baut:

1. **Logo laden**: PNG (mit Transparenz), SVG (gezeichnet mit Direct2D, Windows 10 ab 1703), JPEG, BMP, GIF, auch per Drag and Drop. Ein Bild ohne Transparenz wird
   automatisch freigestellt (Hintergrundfarbe vom Rand, Flutfüllung mit Toleranz, weicher Rand). Danach von Hand nachbessern: **Zauberstab** (Klick entfernt die
   zusammenhängende Fläche ähnlicher Farbe), **Radierer**, **Zurückholen**, Rückgängig (Strg+Z), Zurücksetzen. Entfernte Teile bleiben blass sichtbar.
2. **Einstellungen mit Vorschau** (Drehung läuft live, Regler für ein bestimmtes Bild): Dicke der Platte (0 bis 14 Pixel, Original etwa 6), Perspektive,
   Größe des Logos (Original 54 Pixel in 56 x 56), Randfarbe (Silber, Gold, Weiß, Anthrazit, eigene), Glanz, Abdunklung des Hintergrundwappens
   (Original etwa 75 %), **Rückseite gespiegelt** (an: wie bei den meisten Originalen; aus: Rückseite wie die Vorderseite, so ist es bei Dresden).
3. **Ins Spiel übernehmen**: wählt das Wappen (Nummer und Vereine) und schreibt alle Dateien, jede mit einmaliger `.bak`-Sicherung.

Die Zuordnung ist am Spiel gemessen (alle 108 Drehstreifen, `WAPPEN.IMG` und `WAPICONS.ALL` mit den Originalen verglichen):

| Datei | Inhalt |
|---|---|
| `WAPPEN\Wnn.ALL` | 3584 x 56: 64 Bilder zu 56 x 56, das drehende Wappen der Zentrale. Das Logo steckt in einer 54 x 54 Fläche und dreht sich als etwa 6 Pixel dicke Platte mit hellem Rand; Bild 16 ist die Kante, Bild 16 + k ist (meist) das gespiegelte Bild 16 - k, Bild 8 liegt links der Mitte. Hintergrund = Schlüsselfarbe der Datei (Wappen 15: 0x07C0) |
| `WAPPEN\nnnT.ALL` | 256 x 256, das große Hintergrundwappen der Zentrale, im Original etwa 25 % dunkler als der Streifen |
| `GRAFIK\WAPICONS.ALL` | Atlas 624 x 120 aus 24 x 24 Symbolen (26 je Zeile): Wappen nn steht in Zelle nn - 1 |
| `WAPPEN\WAPPEN.IMG` | Bild nn = genau Bild 0 des Streifens Wnn (je zweimal: RGB555, dann RGB565) |
| `wap_sup.bin`, `lomemwap.img` | **Zwischenspeicher, die das Spiel selbst anlegt** (Niedrigspeicher-Modus, `BM98.EXE` 0x497F8F und 0x49805A). Sie halten die alten Wappen fest: wer die Wappendateien ändert und diese Dateien nicht löscht, sieht an manchen Stellen weiter das Original. Der Assistent bietet an, sie zu löschen; das Spiel legt sie neu an |

Das Wappen eines Vereins hat die Nummer `(Wappen-Wort in M3D.MAN ab Byte 78351) & 0x1FF` (nicht +1: Dresden hat das Wort 15 und sein Wappen ist `W15.ALL`); nur die Vereine 0 bis 89
und 138 bis 167 haben ein eigenes Wappen, alle anderen zeigen die Landesflagge `FLAGnn.ALL`.

Abgleich mit dem Original (`tools/bm98_crests.cpp`, `spin-test`): baut man jeden der 108 Streifen aus seinem eigenen ersten Bild nach, deckt sich die Silhouette über alle 64 Bilder zu etwa 86 %
(Perspektive 100, Dicke 6). Die Farben und der Rand weichen im Einzelnen ab, das Original ist ein gerendertes 3D-Objekt. Die Kommandozeile kann auch ohne Fenster arbeiten:
`bm98_crests build <logo> <blatt.png>` (Vorschaublatt), `apply <logo> <Spielordner> <Nr> [Dicke]`, `names <Spielordner>` (Nummer -> Vereine), `dump <datei.ALL> <aus.ppm>`.
Test `bm98_crest` (Freistellen, Drehung, Schreiben, Nachbarwappen bleiben unverändert, Zwischenspeicher).

Auf der Seite **Namen** (Vereine) zeigt der Editor unter der Liste das große Wappen des gewählten Vereins (`WAPPEN\nnnT.ALL`) mit Dateinamen; der Knopf **Wappen-Assistent…**
daneben öffnet den Assistenten gleich mit diesem Wappen als Ziel. Vereine ohne eigenes Wappen (Auslandsvereine zeigen im Spiel eine Landesflagge) haben keine Anzeige.
**Anderes Wappen zuweisen…** ändert, welche Wappennummer ein Verein verwendet (die unteren 9 Bit seines Wappenworts in `DATEN\M3D.MAN`; die übrigen Bits bleiben).
Man wählt ein vorhandenes Wappen aus der Liste (mit den Vereinen, die es nutzen) oder tippt eine neue Nummer 0–511; gespeichert wird mit Strg+S. Hat die Nummer noch keine
Bilder, bietet der Editor den Wappen-Assistenten an, der `Wnn.ALL` und `nnnT.ALL` dann neu anlegt (Dateiformat von einem vorhandenen Wappen übernommen). Zeigt ein
Verein „kein Wappen“, weil für seine Nummer keine Dateien existieren, sagt der Editor das im Infotext. Nur Vereine 0..89 und 138..167 haben ein eigenes Wappen (Test `bm98_crest`).
Bei BM97 gibt es die Datei `GRAFIK\GFX.BIN` nicht (nur BM98); die Seite „Bilder“ bleibt dort leer und weist darauf hin, die Bilder stehen auf der Seite „Bilder (ALL)“.

### Rekorde, Mauszeiger, Aufstellung (BM97/98)

**Rekorde** (Spielstand `game.97`): Im Spielstand führt das Spiel je Verein einen Block von 78 Byte (`club-records.md` in OpenBM98): sieben Serien in den Spalten gesamt / Heim / Auswärts
(Siege, Niederlagen, Unentschieden, ohne Sieg, ohne Niederlage, ohne Gegentor, ohne Torerfolg), acht Rekorde als Nibblepaare (höchster Sieg und höchste Niederlage, meiste Tore und Gegentore, je als Heim-
und als Gastverein), die sechs Zahlen der Ewigen Tabelle (Punkte, Tore, Gegentore, Siege, Unentschieden, Niederlagen) und der Tag jedes Rekordspiels. Die Seite „Rekorde“ zeigt links die 168 Vereine
und rechts die 43 Felder; ein Feld wählen, unten den Wert ändern, „Übernehmen“. Gespeichert wird mit dem Spielstand (Prüfsumme wird neu berechnet). Hat ein Spielstand noch keine Rekordtabelle, sagt die Seite das
(das Original legt sie erst an, wenn Spiele gebucht wurden). Der Gegner eines Rekords ist nur ein Namenswort und wird nicht bearbeitet.

**Mauszeiger** (`PTR\STD.PTR`, `UHR.PTR`, `LOW.PTR`, `KRZ.PTR`): Das Spiel benutzt keine Windows-Zeiger, sondern zeichnet diese Bilder selbst. Format (aus `cursor.md`): sechs u32 (Breite eines
Bildes, Höhe, Anzahl Bilder, Tempo in Takten zu 55 ms, Klickpunkt X und Y), die Bildpunkte als Palettenindizes (die Bilder liegen nebeneinander) und eine Palette aus 32 Einträgen (6 Bit). Schwarz ist
durchsichtig. `UHR.PTR` ist der Wartezeiger, ein drehendes „BM98“-Logo aus 32 Bildern zu 32 x 32. Die Seite zeigt den Zeiger animiert (mit dem Klickpunkt als rotes Kreuz), ändert Klickpunkt und Tempo,
speichert und ersetzt die Bilder als PNG (höchstens 31 Farben plus Schwarz, Median-Cut) und baut mit **Drehendes Logo bauen…** aus einem Logo (PNG oder SVG) einen neuen Wartezeiger mit 32 Drehbildern.
Größe und Bildanzahl der Datei bleiben unverändert.

**Aufstellung** (`DATEN\M3.DAT`, 2112 Byte): Vorlagen, die das Spiel in die vier Managerzustände kopiert. 2 Vorlagen mit je 8 Formationen und 11 Spielern; je Spieler X (0 bis 331 von der eigenen Torlinie) und Y (0 bis 178 quer)
als i32 sowie vier Attributbytes. Vorlage 1 enthält die acht klassischen Formationen (4-4-2, 4-3-3, 3-5-2, 5-3-2, 4-5-1, 3-4-3, 5-4-1, 4-2-4), Vorlage 2 eine zweite Positionsreihe (die achte ist leer).
Die Seite zeigt ein Spielfeld, auf dem man die Spieler mit der Maus verschiebt, dazu die Zahlen. Die Bedeutung der vier Attribute und die Verwendung von Vorlage 2 sind nicht belegt (Rohwerte).
Test `bm98_extra` (Vorlagen schreiben, Zeiger neu quantisieren ohne Verlust, Rekorde schreiben).

## Manager-Porträt-Assistent (alle Spiele)

Viele wollen die Manager-Bilder durch eigene ersetzen. Der Porträt-Assistent macht aus einem beliebigen Foto (PNG, JPEG, SVG, BMP, GIF, auch per Drag and Drop) ein Bild in den **Farben des Spiels**.
Aufruf: Menü **Bearbeiten → Manager-Porträt-Assistent…** (Eishockey Manager: Menü **Werkzeuge**), bei BM97/98 zusätzlich der Knopf **Porträt-Assistent…** auf der Seite „Manager-Fotos“.

1. **Foto öffnen**. Der Ausschnitt (weißer Rahmen im Seitenverhältnis des Zielbildes) lässt sich mit der Maus verschieben; Mausrad oder Regler „Ausschnitt“ ändern die Größe, „Spiegeln“ dreht das Bild um.
2. **Helligkeit, Kontrast, Sättigung**, **Hintergrund…** (die Farbe hinter durchsichtigen Teilen des Fotos) und **Rasterung (Dithering)**.
3. **Neu (Spielfarben)** zeigt genau das Ergebnis, daneben steht **Bisher**. Das Bild wird auf die Farben des Spiels verkleinert: bei BMP sind das nur 31 Farben, dort helfen Rasterung und mehr Kontrast.
4. Unten das **Ziel** wählen (die Köpfe des Spiels als Bilderreihe) und **Ins Spiel übernehmen**. Von jeder Datei bleibt einmalig eine Sicherung (`.bak`).

| Spiel | Datei | Bilder |
|---|---|---|
| BMP | `PIC\0.VGA` | 4 Köpfe zu 40 x 40 in einem Streifen 163 x 40 (Trennspalten bei x = 40, 81, 122), 31 Farben aus `PIC\1.PAL` |
| Eishockey Manager | `KB\0.vga` | 12 Köpfe (3 Damen, 9 Herren) zu 40 x 40 auf einem Bogen 122 x 163, Spielpalette `KB\21.vga` |
| BMH, Diamond, Football Limited | `KB\26.VGA` | 12 Köpfe zu 38 x 38 (6 je Reihe, 2 Reihen); rechts davon liegen Haken und Kreuz, die unverändert bleiben; Palette `M3PC.COL`. Welchen Kopf ein Manager hat, steht im Spielstand |
| BM97/98 | `MANAGER\M01.PCX` … | 13 Bilder zu 104 x 112 mit eigener 256-Farben-Palette (das 13. ist der Computer) |

Die Aufteilung der Bögen ist an den Originaldateien nachgemessen (Trennlinien und Größen). Test `portraits`: an den echten Dateien aller vier Spiele wird ein Bild ersetzt, geschrieben und neu gelesen; nur dieses Bild ändert sich,
und jeder Bildpunkt des Ergebnisses ist eine Farbe der Spielpalette. **Nicht geprüft:** dass das Spiel die geänderten Bilder zeigt; bei Football Limited ist die Annahme, dass Datei und Aufbau wie bei BMH sind.
