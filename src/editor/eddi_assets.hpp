// SPDX-License-Identifier: GPL-3.0-only
#pragma once
// Win32 pages of the BMH asset editors: Bilder (pictures), Palette (M3PC.COL) and Töne (sound banks).
// The main window (eddi_main.cpp) owns the tab control and calls into this module.
#include <windows.h>
#include <commctrl.h>

#include <filesystem>
#include <functional>
#include <string>

namespace eddi::ui {

struct AssetHost {
    HINSTANCE inst{};
    HWND main{};
    HFONT font{};
    std::filesystem::path folder;
    std::function<void(const std::string&)> status;  // status line text
    std::function<void()> changed;                    // dirty flag may have changed (window title)
};

enum class AssetPage { Images, Palette, Sounds };

void assets_init(const AssetHost& host);
void assets_show(int page /* AssetPage or -1 = hide all */);
void assets_layout(AssetPage page, int x, int y, int w, int h);
bool assets_command(int id, int code);                     // true if the message was for the assets
bool assets_notify(NMHDR* nm, LPARAM l, LRESULT& result);  // true if handled
bool assets_dirty();
bool assets_save(std::string& message);  // saves all changed asset files; false on failure
void assets_revert();

constexpr int kAssetIdFirst = 3000, kAssetIdLast = 3199;

} // namespace eddi::ui
