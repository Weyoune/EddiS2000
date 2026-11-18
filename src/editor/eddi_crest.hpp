// SPDX-License-Identifier: GPL-3.0-only
#pragma once
// Win32 crest editor inside the page "Vereine": shows the crest of the selected club and lets you paint it, import and
// export it as PNG. Crests are shared between clubs sometimes; the first change then gives the club its own copy.
#include <windows.h>

#include <filesystem>
#include <functional>
#include <string>

#include "editor/bmh_db_doc.hpp"

namespace eddi::ui {

struct CrestHost {
    HINSTANCE inst{};
    HWND main{};
    HFONT font{};
    std::filesystem::path folder;
    std::function<BmhDbDoc*()> db;
    std::function<void(const std::string&)> status;
    std::function<void()> changed;
    std::function<void()> club_changed;  // the crest number of a club changed (refresh the list)
};

void crest_init(const CrestHost& host);
void crest_show(bool on);
void crest_layout(int x, int y);        // top-left corner of the panel (about 540 x 200 pixels)
void crest_select(int club);            // -1: none
bool crest_command(int id, int code);
bool crest_dirty();
bool crest_save(std::string& message);
void crest_revert();

constexpr int kCrestIdFirst = 3400, kCrestIdLast = 3499;

} // namespace eddi::ui
