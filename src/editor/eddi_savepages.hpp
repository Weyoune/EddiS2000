// SPDX-License-Identifier: GPL-3.0-only
#pragma once
// Win32 pages for the BMH savegame beyond managers and players: "Tabelle" (league figures per club)
// and "Rohdaten" (hex view and editor for every block of the savegame). The main window owns the tab
// control and forwards messages; the open savegame is reached through `doc`.
#include <windows.h>
#include <commctrl.h>

#include <functional>
#include <string>

#include "editor/bmh_save_doc.hpp"

namespace eddi::ui {

struct SavePagesHost {
    HINSTANCE inst{};
    HWND main{};
    HFONT font{};
    std::function<BmhSaveDoc*()> doc;                 // nullptr while no savegame is open
    std::function<void(const std::string&)> status;
    std::function<void(int team)> table_selected;       // a row of the table was selected (-1: none)
    std::function<void()> changed;
};

void savepages_init(const SavePagesHost& host);
void savepages_show(const std::string& page_id);    // shows the controls of "table" or "raw", hides the others
void savepages_layout(const std::string& page_id, int x, int y, int w, int h);
void savepages_reload();                             // savegame opened, reverted or replaced
bool savepages_command(int id, int code);
bool savepages_notify(NMHDR* nm, LPARAM l, LRESULT& result);

constexpr int kSaveIdFirst = 3200, kSaveIdLast = 3299;

} // namespace eddi::ui
