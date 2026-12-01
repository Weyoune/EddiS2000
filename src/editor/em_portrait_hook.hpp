// SPDX-License-Identifier: GPL-3.0-only
#pragma once
// The Eishockey Manager window (win_main.cpp, a library shared with the stand-alone em_editor) offers the portrait wizard of EddiS2000 through this
// hook: EddiS2000 sets it before the window is started, the stand-alone editor leaves it empty (no menu item then).
// The hook shows the wizard for the game folder and returns true if it wrote something (the window then reloads its pictures).
#include <windows.h>

namespace em_ed {
extern bool (*portrait_hook)(HWND parent, const wchar_t* game_folder);
}
