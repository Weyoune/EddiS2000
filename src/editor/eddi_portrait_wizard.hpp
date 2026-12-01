// SPDX-License-Identifier: GPL-3.0-only
#pragma once
// Portrait wizard of EddiS2000: load a photo (PNG, JPEG, SVG ...), cut out the face, adjust brightness / contrast / saturation, see the result in the
// colours of the game and write it into one of the manager portraits of the game (BMP, Eishockey Manager, BMH, BM97/98).
#include <windows.h>

#include <memory>

#include "editor/portrait_doc.hpp"

namespace eddi::ui {

// Opens the wizard as a modal window (preselect: slot that is selected first, -1 = the first). Returns true if anything was written into the game.
bool run_portrait_wizard(HWND parent, std::unique_ptr<PortraitTarget> target, int preselect = -1);

} // namespace eddi::ui
