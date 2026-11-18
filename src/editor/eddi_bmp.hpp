// SPDX-License-Identifier: GPL-3.0-only
#pragma once
// Window of EddiS2000 for Bundesliga Manager Professional: clubs and players of MANA.DAT, save games (*.MAN). Returns the exit code of the message loop.
#include <windows.h>

#include <filesystem>

namespace eddi::ui {

int bmp_run(HINSTANCE inst, const std::filesystem::path& game_folder, int show_cmd);

} // namespace eddi::ui
