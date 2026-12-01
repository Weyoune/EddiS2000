// SPDX-License-Identifier: GPL-3.0-only
#pragma once
// Crest wizard window of EddiS2000 for BM97/98: load a logo (PNG, SVG, JPEG ...), cut the background away, set the look of the rotating
// crest (thickness, perspective, size, edge colour, gloss), watch the preview and write all crest files of one club into the game folder.
#include <windows.h>

#include <filesystem>

namespace eddi::ui {

// Opens the wizard as a modal window (preselect_number: crest that is selected as target, -1 = the first); returns when it is closed. Returns true if anything was written into the game folder.
bool run_crest_wizard(HWND parent, const std::filesystem::path& game_folder, int preselect_number = -1);

} // namespace eddi::ui
