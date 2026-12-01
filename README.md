# EddiS2000

Ein Editor für die **Software-2000-Managerspiele**: **Bundesliga Manager Hattrick** (auch Diamond-Edition 3.7 und Football Limited),
**Bundesliga Manager 97/98**, **Bundesliga Manager Professional** und den **Eishockey Manager**. Windows, native Oberfläche (Win32),
eine einzelne `eddis2000.exe` ohne Installation und ohne zusätzliche Laufzeit.

Der Editor enthält **keine Spieldaten**. Man braucht eine eigene Kopie des Spiels.

> **Stand:** mit automatischen Tests und Screenshots geprüft, aber noch nicht in allen Spielen von Hand. Ob ein Spiel bearbeitete Dateien
> lädt, ist vor allem bei BM97/98 und BMP nicht überprüft. Vor dem ersten Überschreiben legt der Editor neben jede Datei eine `.bak`-Sicherung;
> trotzdem eigene Sicherungskopien behalten und Fehler melden.

## Benutzen

`eddis2000.exe` in den Spielordner kopieren und starten, oder `eddis2000.exe --data "<Spielordner>"`. Der Spielordner ist der Ordner mit
`BMH.exe` und `M3D.MAN` (BMH), `FLTD.EXE` und `M3E.MAN` (Football Limited), `BM98.EXE` (BM98) oder `BM97.EXE` (BM97), `BMP.EXE` und `MANA.DAT` (BMP)
bzw. `EM.EXE` und `KB` (Eishockey Manager). Weitere Optionen: `--page <Nr>` (Startseite), `--save <Datei>` (BMH-Savegame öffnen).

Alle Fenster haben denselben Rahmen (Menü, Werkzeugleiste, Seitenreiter, Statusleiste) und dieselben Tasten: Strg+S speichern, Strg+Z/Y rückgängig/wiederholen,
+/- Zoom, Strg+Tab nächste Seite, F1 Anleitung. Die ausführliche Anleitung steht in [docs/EDDIS2000.md](docs/EDDIS2000.md).

## Was er kann

**Bundesliga Manager Hattrick** (inklusive Diamond 3.7)
- **Schreibtisch-Editor**: Schubladen und Symbole per Maus verschieben, Hilfslinien mit Einrasten, Raster, Ausrichten, gleiche Abstände, Spiegeln, Ebenen,
  Rückgängig/Wiederholen; **Spielvorschau**, die den Schreibtisch wie das Spiel zeichnet; bearbeitet `M3.MEN`, eigene `.MEN` und den Schreibtisch eines Managers im Savegame
- Vereine (nach Liga gefiltert), Spieler (Werte, Verein wechseln, tauschen), **Wappen** (malen, PNG-Import, zuweisen; Diamond 3.7 mit den internationalen Wappen)
- Savegames `.FBM`: Manager, Spieler, Ligatabelle, Rohdaten-Ansicht; Stadien und Schiedsrichter
- Texte (`TEXTD.BLK`) mit Hilfe zu jedem Text; Bilder, Palette, Töne (WAV), Schriften
- Football Limited (englisch): wie oben, ohne Savegame-Seiten

**Manager-Porträts** lassen sich in allen Spielen mit dem **Porträt-Assistenten** durch eigene Fotos ersetzen (Ausschnitt, Spielfarben, Vorschau).

**Bundesliga Manager 97/98**: Namen (Vereine, Schiedsrichter, Stadien), Spieler, Texte, Bilder (`GFX.BIN`), Vereinswappen und weitere Bildblätter (`*.ALL`),
Spielstand `game.97` (mit **Vereinsrekorden** und Ewiger Tabelle), Töne, Manager-Fotos, Schriften, **Mauszeiger**, **Aufstellungsvorlagen** (Spielfeld mit der Maus), **Wappen-Assistent** (aus einem Logo das drehende 3D-Wappen bauen).

**Bundesliga Manager Professional**: Vereine und Spieler (`MANA.DAT`), Spielstand `.MAN` und Spielstand-Werte, Bilder und Wappen, **Torszenen** (abspielen und bearbeiten),
Töne (`DIGI.VOC`), Titelmusik (Noten, Instrumente), Schriften.

**Eishockey Manager**: Bilder, Torszenen, Paletten, Mannschaften, Hallenkarten, Spielszenen, Töne, Mod-Pakete.

Was nicht dabei ist (Format unbekannt), steht je Spiel in der Anleitung unter „Nicht enthalten“.

## Bauen

Voraussetzungen: CMake ab 3.24, Visual Studio 2022 oder neuer (C++20).

```bash
cmake -S . -B build
cmake --build build --config Release --target eddis2000
```

Die Exe liegt danach in `build/Release/eddis2000.exe` (statische Laufzeit).

### Tests

Die Tests brauchen die Originaldateien und werden nur angelegt, wenn der jeweilige Ordner beim Konfigurieren angegeben ist:

```bash
cmake -S . -B build -DBMH_DATA="<BMH-Ordner>" -DFLTD_DATA="<FLTD-Ordner>" -DBM98_DATA="<BM98-Ordner>" -DBMP_DATA="<BMP-Ordner>" -DEM_DATA="<EM-Ordner>"
cmake --build build --config Release
ctest --test-dir build -C Release
```

Jeder Test lädt die Originaldateien, schreibt sie unverändert zurück (byte-identisch), ändert etwas, speichert und lädt neu.

## Aufbau

- `src/core` – Spielerkennung, sicheres Schreiben (einmalige `.bak`, dann über eine Temp-Datei)
- `src/formats` – Dateiformate (ohne Oberfläche): `M3D.MAN`, `.FBM`, VGA, ALLF/IMAG, FNT, BMP-Spielstand/Torszenen/Bilder/CMF usw.
- `src/editor` – Dokumentklassen ohne Oberfläche (`*_doc`) und die Win32-Fenster; gemeinsamer Rahmen in `ui_shell.*`
- `tests`, `tools`, `docs` – Tests, Hilfsskripte, [Anleitung](docs/EDDIS2000.md) und Formatbeschreibungen ([FORMATS.md](docs/FORMATS.md))

## Dank und Quellen

Die Formate des BMP-Moduls folgen der Dokumentation des MIT-lizenzierten Ports
[bundesliga-manager-rs](https://github.com/milchgeldkassierer/bundesliga-manager-rs). Beschreibungen der BMH-Formate stammen aus den Analysen von OpenBMH,
die der BM97/98-Formate aus den Analysen von OpenBM98 und eigenen Auswertungen des Spielcodes.

## Lizenz

GPL-3.0, siehe [LICENSE](LICENSE).
