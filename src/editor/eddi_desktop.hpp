// SPDX-License-Identifier: GPL-3.0-only
#pragma once
// Win32 page "Schreibtisch": editor for the BMH desktop layout (M3.MEN, STANDARD.MEN, other .MEN files and
// the manager slots of the open savegame) with guides, snapping, alignment and distribution.
#include <windows.h>
#include <commctrl.h>

#include <filesystem>
#include <functional>
#include <string>

#include "editor/bmh_save_doc.hpp"

namespace eddi::ui {

struct DesktopHost {
    HINSTANCE inst{};
    HWND main{};
    HFONT font{};
    std::filesystem::path folder;
    std::function<BmhSaveDoc*()> save;               // open savegame or nullptr
    std::function<void(const std::string&)> status;
    std::function<void()> changed;                   // dirty state may have changed
};

void desktop_init(const DesktopHost& host);
void desktop_show(bool on);
void desktop_layout(int x, int y, int w, int h);
void desktop_reload();                               // savegame opened/reverted: rebuild the source list
bool desktop_command(int id, int code);
bool desktop_notify(NMHDR* nm, LPARAM l, LRESULT& result);
bool desktop_dirty();
bool desktop_save(std::string& message);             // writes the open layout (file or into the savegame document)
void desktop_revert();

constexpr int kDeskIdFirst = 3300, kDeskIdLast = 3399;

} // namespace eddi::ui
