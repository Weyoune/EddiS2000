// SPDX-License-Identifier: GPL-3.0-only
#pragma once
// Win32 font editor: glyph grid, magnified glyph, text preview. Used as a tab of the BMH editor (F\BMH2.FNT, BMH3.FNT) and
// as a separate window of the Eishockey Manager editor (the three fonts inside EM.EXE).
#include <windows.h>

#include <filesystem>
#include <functional>
#include <string>

namespace eddi::ui {

struct FontsHost {
    HINSTANCE inst{};
    HWND main{};       // window that owns the controls
    HFONT font{};
    std::filesystem::path folder;
    bool em = false;   // true: fonts of EM.EXE, false: BMH font files
    std::function<void(const std::string&)> status;
    std::function<void()> changed;
};

bool fonts_init(const FontsHost& host);   // false and a message through host.status if the data cannot be read
void fonts_show(bool on);
void fonts_layout(int x, int y, int w, int h);
bool fonts_command(int id, int code);
bool fonts_dirty();
bool fonts_save(std::string& message);
void fonts_revert();
void fonts_shutdown();

// Eishockey Manager: opens the editor in its own window (modeless); the window saves or asks before it closes
void fonts_open_window(HWND parent, const std::filesystem::path& em_folder);

constexpr int kFontIdFirst = 3500, kFontIdLast = 3599;

} // namespace eddi::ui
