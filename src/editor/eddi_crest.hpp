// SPDX-License-Identifier: GPL-3.0-only
#pragma once
// Win32 crest editor panels: show the crest of the selected club, paint it, import/export PNG, assign another crest
// number. A panel works on a "source" of club crest numbers: the database (page "Vereine") or the open savegame
// (page "Tabelle"). All panels share one set of atlas files W\<n>.VGA. Crests are shared between clubs sometimes;
// the first change then gives the club its own copy.
#include <windows.h>

#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace eddi::ui {

struct CrestHost {
    HINSTANCE inst{};
    HWND main{};
    HFONT font{};
    std::filesystem::path folder;
    std::function<void(const std::string&)> status;
    std::function<void()> changed;  // dirty state may have changed
};

struct CrestSource {
    std::function<bool()> available;                 // false: no data (e.g. no savegame open)
    std::function<int(int club)> badge;              // crest number of a club
    std::function<bool(int club, int cell)> set_badge;
    std::function<std::vector<int>()> all_cells;     // crest number of every club (to find shared and free ones)
    std::function<void()> list_changed;              // a crest number changed: redraw lists
};

void crest_init(const CrestHost& host);
int crest_add_panel(const CrestSource& source);      // creates the controls, returns the panel number (0, 1)
void crest_show(int panel, bool on);
void crest_layout(int panel, int x, int y);          // top-left corner of the panel (about 560 x 250 pixels)
void crest_select(int panel, int club);              // -1: none
void crest_refresh_all();                            // data changed from outside (revert, savegame opened)
bool crest_command(int id, int code);
bool crest_dirty();
bool crest_save(std::string& message);
void crest_revert();

constexpr int kCrestIdFirst = 3400, kCrestIdLast = 3499;

} // namespace eddi::ui
