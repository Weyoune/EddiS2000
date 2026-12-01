// SPDX-License-Identifier: GPL-3.0-only
#pragma once
// Rendering of SVG files to a picture with the SVG support of Direct2D (Windows 10 version 1703 or newer), and loading of any logo file:
// PNG, BMP, GIF, JPEG through WIC, SVG through Direct2D. Direct2D draws a subset of SVG 1.1 (shapes, paths, gradients, clip paths,
// transforms, use); filters and scripts are not drawn.
#include <string>

#include "formats/bm98_crestgen.hpp"

namespace eddi::ui {

// Renders the SVG so that its longer side is `max_side` pixels, transparent background. Returns false (and a reason) on failure.
bool svg_render(const std::wstring& path, int max_side, bm98::Rgba& out, std::string* why = nullptr);
// Loads PNG/BMP/GIF/JPEG/SVG (by extension). A raster picture is limited to 8192 x 8192 by WIC.
bool load_logo_file(const std::wstring& path, bm98::Rgba& out, std::string* why = nullptr);

} // namespace eddi::ui
