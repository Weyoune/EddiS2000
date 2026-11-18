// SPDX-License-Identifier: GPL-3.0-only
#pragma once
// EddiS2000 core: which Software 2000 manager game lives in a folder, and what the editor can
// do with it. The editor front end asks `detect_game()` after the user picks a folder and then
// shows the pages the matching module offers. Modules never depend on a user interface.
#include <filesystem>
#include <string>
#include <vector>

namespace eddi {

enum class GameId {
    None,
    EishockeyManager,   // EM.EXE + KB\ + TORE\ (1993, 16-bit Borland, overlays)
    BundesligaManagerHattrick, // BMH.exe (Watcom LE) + M3D.MAN + TEXTD.BLK
    BundesligaManager98,       // BM98.EXE (Win32 PE) + DATEN\M3D.MAN ("BMTY" database) + TEXT\TEXTD.BLK + GRAFIK\GFX.BIN
    BundesligaManager97,       // BM97.EXE (DOS/4GW) + DATEN\M3D.MAN (same database format as BM98)
    BundesligaManagerProfessional, // BMP.EXE (DOS) + MANA.DAT + PIC + TORE (BMP v2.x, see the "bundesliga-manager-rs" port for the formats)
};

// An editor page a game module offers (a tab in the front end).
struct PageInfo {
    std::string id;     // stable key, e.g. "images", "teams"
    std::string title;  // German tab caption
};

struct GameInfo {
    GameId id = GameId::None;
    std::string name;                 // German display name
    std::filesystem::path folder;     // folder that holds the game's data
    std::vector<PageInfo> pages;      // pages for this game, in tab order
    bool english = false;             // English Football Limited (FLTD.EXE): BMH engine with M3E.MAN and TEXTE.BLK, league sizes 20 20 20 20 10
};

// Looks at `folder` (not recursive) and returns what it contains. `id == None` if unknown.
// Detection only checks that characteristic files exist; it never reads their content.
GameInfo detect_game(const std::filesystem::path& folder);

// Same as detect_game, but also tries the usual sub folders "EM", "BMH", "data" below `folder`.
GameInfo find_game(const std::filesystem::path& folder);

// Pages per game (kept apart so the tests and the front end agree).
std::vector<PageInfo> pages_for(GameId id, bool english = false);

} // namespace eddi
