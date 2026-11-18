// SPDX-License-Identifier: GPL-3.0-only
#include "core/game_module.hpp"

#include <system_error>

namespace eddi {
namespace fs = std::filesystem;

namespace {

bool has_file(const fs::path& dir, const char* name) {
    std::error_code ec;
    return fs::is_regular_file(dir / name, ec);
}

bool has_dir(const fs::path& dir, const char* name) {
    std::error_code ec;
    return fs::is_directory(dir / name, ec);
}

// File names on Windows are case-insensitive; the DIAMOND edition ships "BMH.exe", other
// copies "BMH.EXE". is_regular_file handles both on Windows, so one spelling is enough.
bool looks_like_em(const fs::path& d) { return has_file(d, "EM.EXE") && has_dir(d, "KB"); }
bool looks_like_bmh(const fs::path& d) { return has_file(d, "BMH.EXE") && has_file(d, "M3D.MAN"); }
bool looks_like_fltd(const fs::path& d) { return has_file(d, "FLTD.EXE") && has_file(d, "M3E.MAN"); }
bool looks_like_bm98(const fs::path& d) { return has_file(d, "BM98.EXE") && has_file(d, "DATEN/M3D.MAN"); }
bool looks_like_bm97(const fs::path& d) { return has_file(d, "BM97.EXE") && has_file(d, "DATEN/M3D.MAN"); }
bool looks_like_bmp(const fs::path& d) { return has_file(d, "BMP.EXE") && has_file(d, "MANA.DAT") && has_dir(d, "PIC"); }

} // namespace

std::vector<PageInfo> pages_for(GameId id, bool english) {
    switch (id) {
    case GameId::EishockeyManager:
        return {{"images", "Bilder"},     {"goal_tiles", "Torszenen"}, {"palettes", "Paletten"},
                {"teams", "Mannschaften"}, {"maps", "Hallenkarten"},    {"scenes", "Spielszenen"},
                {"sounds", "Töne"}};
    case GameId::BundesligaManagerHattrick:
        // Stage 2/3 of the plan: database first, savegames next.
        if (english)  // the savegame layout of the English V2.20 is not known: no savegame pages
            return {{"clubs", "Vereine"}, {"players", "Spieler"}, {"desktop", "Schreibtisch"}, {"names", "Stadien und Schiedsrichter"}, {"texts", "Texte"},
                    {"images", "Bilder"}, {"palette", "Palette"}, {"sounds", "Töne"}, {"fonts", "Schriften"}};
        return {{"clubs", "Vereine"}, {"players", "Spieler"}, {"savegame", "Savegame"}, {"table", "Tabelle"}, {"raw", "Rohdaten"}, {"desktop", "Schreibtisch"}, {"names", "Stadien und Schiedsrichter"}, {"texts", "Texte"},
                {"images", "Bilder"}, {"palette", "Palette"}, {"sounds", "Töne"}, {"fonts", "Schriften"}};
    case GameId::BundesligaManager98:
    case GameId::BundesligaManager97:
        return {{"names", "Namen"}, {"players", "Spieler"}, {"texts", "Texte"}, {"images", "Bilder"}};
    case GameId::BundesligaManagerProfessional:
        return {{"clubs", "Vereine"}, {"players", "Spieler"}, {"savegame", "Spielstand"}};
    case GameId::None: break;
    }
    return {};
}

GameInfo detect_game(const fs::path& folder) {
    GameInfo g;
    g.folder = folder;
    if (looks_like_em(folder)) {
        g.id = GameId::EishockeyManager;
        g.name = "Eishockey Manager";
    } else if (looks_like_fltd(folder)) {
        g.id = GameId::BundesligaManagerHattrick;
        g.english = true;
        g.name = "Football Limited (FLTD, englisch)";
    } else if (looks_like_bmh(folder)) {
        g.id = GameId::BundesligaManagerHattrick;
        g.name = "Bundesliga Manager Hattrick";
    } else if (looks_like_bm98(folder)) {
        g.id = GameId::BundesligaManager98;
        g.name = "Bundesliga Manager 98";
    } else if (looks_like_bm97(folder)) {
        g.id = GameId::BundesligaManager97;
        g.name = "Bundesliga Manager 97";
    } else if (looks_like_bmp(folder)) {
        g.id = GameId::BundesligaManagerProfessional;
        g.name = "Bundesliga Manager Professional";
    }
    g.pages = pages_for(g.id, g.english);
    return g;
}

GameInfo find_game(const fs::path& folder) {
    GameInfo g = detect_game(folder);
    if (g.id != GameId::None) return g;
    for (const char* sub : {"EM", "BMH", "FTL", "FLTD", "BM98", "BM97", "BMP", "data"}) {
        std::error_code ec;
        fs::path p = folder / sub;
        if (!fs::is_directory(p, ec)) continue;
        g = detect_game(p);
        if (g.id != GameId::None) return g;
    }
    return GameInfo{};
}

} // namespace eddi
