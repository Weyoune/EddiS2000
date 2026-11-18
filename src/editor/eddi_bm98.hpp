// SPDX-License-Identifier: GPL-3.0-only
#pragma once
// Window of EddiS2000 for Bundesliga Manager 97 / 98 (Windows games): names and players of DATEN\M3D.MAN, the texts of
// TEXT\TEXTD.BLK and the pictures of GRAFIK\GFX.BIN. Returns the exit code of the message loop.
#include <windows.h>

#include <filesystem>

namespace eddi::ui {

int bm98_run(HINSTANCE inst, const std::filesystem::path& game_folder, bool is_bm97, int show_cmd);

} // namespace eddi::ui
