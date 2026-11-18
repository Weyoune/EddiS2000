// SPDX-License-Identifier: GPL-3.0-only
#pragma once
// Reading and writing pictures through the Windows Imaging Component (PNG, BMP, GIF, JPEG): BGRA, 4 bytes per pixel.
#include <windows.h>

#include <string>
#include <vector>

namespace eddi::ui {

bool wic_save_png(const std::wstring& path, const std::vector<uint8_t>& bgra, int w, int h);
bool wic_load_image(const std::wstring& path, std::vector<uint8_t>& bgra, int& w, int& h);  // up to 8192 x 8192

} // namespace eddi::ui
