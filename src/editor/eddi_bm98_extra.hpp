// SPDX-License-Identifier: GPL-3.0-only
#pragma once
// Extra pages of the BM97/98 window: club records of a savegame ("Rekorde"), the mouse pointers ("Mauszeiger") and the line-up templates
// ("Aufstellung", DATEN\M3.DAT). The pages are numbered kExtraFirstPage .. kExtraLastPage in the tab control.
#include <windows.h>
#include <commctrl.h>

#include <filesystem>
#include <functional>
#include <string>

#include "editor/bm98_save_doc.hpp"

namespace eddi::ui {

constexpr int kExtraFirstPage = 9, kExtraLastPage = 11;

struct ExtraHost {
    HINSTANCE inst{};
    HWND main{};
    HFONT font{};
    std::filesystem::path folder;
    std::function<void(const std::string&)> status;
    std::function<void()> changed;                       // something was edited: refresh title and toolbar
    std::function<Bm98SaveDoc*()> save_doc;              // the open savegame (nullptr if none)
};

void extra_init(const ExtraHost& host);
void extra_show(int page);                                      // shows the controls of that page, hides the others
void extra_layout(int page, int x, int y, int w, int h);
void extra_page_changed(int page);                              // refresh the content when the page is opened
bool extra_command(int id, int code);
bool extra_notify(NMHDR* nm, LPARAM l, LRESULT& result);
bool extra_dirty();                                             // pointers or templates changed (savegame records belong to the savegame)
bool extra_save(std::string& message);

constexpr int kExtraIdFirst = 4300, kExtraIdLast = 4399;

} // namespace eddi::ui
