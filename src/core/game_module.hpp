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
    // Planned: BundesligaManagerProfessional (BMP), BM97 / BM98 (BM98 is a Win32 PE).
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
};

// Looks at `folder` (not recursive) and returns what it contains. `id == None` if unknown.
// Detection only checks that characteristic files exist; it never reads their content.
GameInfo detect_game(const std::filesystem::path& folder);

// Same as detect_game, but also tries the usual sub folders "EM", "BMH", "data" below `folder`.
GameInfo find_game(const std::filesystem::path& folder);

// Pages per game (kept apart so the tests and the front end agree).
std::vector<PageInfo> pages_for(GameId id);

} // namespace eddi
