// SPDX-License-Identifier: GPL-3.0-only
#pragma once
// "Spielvorschau" of the BMH desktop: renders a layout (DeskLayout) the way the game draws it, with the
// contents of the drawers (account, calendar, fans, portrait, names, crests, ...). The graphics come from the
// game folder (KB/129, KB/3, KB/0, KB/26, W/*.VGA, F/BMH3.FNT, BMH.exe tables); the values come from a savegame
// or from sample data. Port of OpenBMH src/ui/desktop.cpp and desk_drawers.cpp (the drawers that need the
// game's own calculations, such as league curves, show their frame and a caption only).
#include <array>
#include <cstdint>
#include <filesystem>
#include <string>

#include "editor/bmh_desktop_doc.hpp"
#include "formats/bmh_font.hpp"
#include "formats/bmh_le.hpp"
#include "formats/bmh_vga.hpp"

namespace eddi {

class BmhSaveDoc;

struct PreviewData {
    std::string manager_name = "Manager";
    std::string club_name = "Mein Verein";
    std::string opponent_name = "Gegner";
    int64_t balance = 1234567, savings = 250000;
    int fans = 60;          // 0..100 (bar of 69 pixels)
    int ticket_price = 12;  // price slider, 8..
    int portrait = 0;       // 0..11
    int badge = 0;          // crest selector of the own club (& 0x1ff)
    int day = 15, weekday = 5, month = 8, year = 2026;  // weekday 0 = Monday
    int position = 3, strength = 75;
    bool from_save = false;
};

class DeskPreview {
public:
    explicit DeskPreview(const std::filesystem::path& game_folder);
    bool ok() const { return ok_; }
    const std::string& error() const { return error_; }

    // 320 x 240 indexed picture; colours: palette() (raw 6-bit values, 768 bytes)
    bmh::Image render(const DeskLayout& layout, const PreviewData& data) const;
    const std::array<uint8_t, 768>& palette() const { return palette_; }

    // Values of the manager in slot `slot` of a savegame (name, club, money, fans, portrait, crest); the rest stays sample data
    static PreviewData from_save(const BmhSaveDoc& save, int slot);

private:
    std::filesystem::path folder_;
    bool ok_ = false;
    std::string error_;
    bmh::LeImage exe_;
    bmh::Image background_, icons_, widgets_, portraits_;
    bmh::Font small_;
    std::array<uint8_t, 768> palette_{};

    void text(bmh::Image& out, int x, int baseline, const std::string& s, uint8_t color, int right = -1) const;
    void frame(bmh::Image& out, int x, int y, int w, int h) const;
    void digits(bmh::Image& out, int value, int sx, int sy, int w, int h, int x, int y, int base, int gap) const;
    void draw_item(bmh::Image& out, const DeskLayout& layout, const DeskItem& item, const PreviewData& d) const;
    void badge(bmh::Image& out, int x, int y, int selector, bool own) const;
public:
    // Size table of the folder drawers: [child count 0..12] (exe tables 0xa1896 and 0xa18a3)
    void folder_sizes(std::array<uint8_t, 13>& widths, std::array<uint8_t, 13>& heights) const;
};

} // namespace eddi
