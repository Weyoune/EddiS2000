// SPDX-License-Identifier: GPL-3.0-only
#pragma once
// Win32 page "Texte": editor for the texts of the game (TEXTD.BLK, or TEXTE.BLK of the English edition).
#include <windows.h>
#include <commctrl.h>

#include <filesystem>
#include <functional>
#include <string>

namespace eddi::ui {

struct TextsHost {
    HINSTANCE inst{};
    HWND main{};
    HFONT font{};
    std::filesystem::path folder;
    std::function<void(const std::string&)> status;
    std::function<void()> changed;
    bool bm98 = false;  // BM97/BM98: texts in TEXTTEXTD.BLK, CP437 style code, no help table (its numbers belong to BMH)
};

void texts_init(const TextsHost& host);
void texts_show(bool on);
void texts_layout(int x, int y, int w, int h);
bool texts_command(int id, int code);
bool texts_notify(NMHDR* nm, LPARAM l, LRESULT& result);
bool texts_dirty();
bool texts_save(std::string& message);
void texts_revert();

constexpr int kTextIdFirst = 3600, kTextIdLast = 3699;

} // namespace eddi::ui
