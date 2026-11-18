// SPDX-License-Identifier: GPL-3.0-only
#include "editor/bmh_desk_preview.hpp"

#include <algorithm>

#include "editor/bmh_save_doc.hpp"

namespace fs = std::filesystem;

namespace eddi {
namespace {

using bmh::Image;

void rect(Image& out, int x, int y, int w, int h, uint8_t color) {
    for (int yy = std::max(0, y); yy < std::min(out.height, y + h); ++yy)
        for (int xx = std::max(0, x); xx < std::min(out.width, x + w); ++xx) out.at(xx, yy) = color;
}

// copies a rectangle of an atlas; index 0 can be transparent
void copy(Image& out, const Image& src, int sx, int sy, int x, int y, int w, int h, bool transparent = false) {
    if (sx < 0 || sy < 0 || sx + w > src.width || sy + h > src.height) return;  // outside the atlas: draw nothing
    for (int yy = 0; yy < h; ++yy)
        for (int xx = 0; xx < w; ++xx) {
            uint8_t c = src.pixels[size_t(sy + yy) * size_t(src.width) + size_t(sx + xx)];
            if (x + xx >= 0 && y + yy >= 0 && x + xx < out.width && y + yy < out.height && (!transparent || c)) out.at(x + xx, y + yy) = c;
        }
}

void border(Image& out, int x, int y) {
    rect(out, x - 1, y - 1, 40, 1, 0x46);
    rect(out, x - 1, y - 1, 1, 40, 0x46);
    rect(out, x - 1, y + 38, 40, 1, 0x40);
    rect(out, x + 38, y - 1, 1, 40, 0x40);
}

void line(Image& out, int x1, int y1, int x2, int y2, uint8_t color) {
    int dx = std::abs(x2 - x1), sx = x1 < x2 ? 1 : -1, dy = -std::abs(y2 - y1), sy = y1 < y2 ? 1 : -1, err = dx + dy;
    for (;;) {
        if (x1 >= 0 && y1 >= 0 && x1 < out.width && y1 < out.height) out.at(x1, y1) = color;
        if (x1 == x2 && y1 == y2) break;
        int e2 = 2 * err;
        if (e2 >= dy) err += dy, x1 += sx;
        if (e2 <= dx) err += dx, y1 += sy;
    }
}

// Money as the game shows it: thousands separators, '%' glyphs pad the field (FUN_000472bc)
std::string money(int64_t value) {
    bool negative = value < 0;
    std::string digits = std::to_string(negative ? -value : value);
    for (int at = int(digits.size()) - 3; at > 0; at -= 3) digits.insert(size_t(at), ".");
    int separators = int(std::count(digits.begin(), digits.end(), '.'));
    int padding = std::max(0, 8 + separators - int(negative) - int(digits.size()));
    digits.insert(0, size_t(padding), '%');
    digits.insert(0, size_t(std::max(0, 2 - separators)), ' ');
    if (negative) digits.insert(0, "-");
    return digits;
}

} // namespace

DeskPreview::DeskPreview(const fs::path& folder) : folder_(folder) {
    try {
        exe_ = bmh::load_le(folder / "BMH.exe");
        background_ = bmh::decode_bmh_vga(em::read_file(folder / "KB" / "129.VGA")).image;
        icons_ = bmh::decode_bmh_vga(em::read_file(folder / "KB" / "3.VGA")).image;
        widgets_ = bmh::decode_bmh_vga(em::read_file(folder / "KB" / "0.VGA")).image;
        portraits_ = bmh::decode_bmh_vga(em::read_file(folder / "KB" / "26.VGA")).image;
        small_ = bmh::load_font(folder / "F" / "BMH3.FNT");
        palette_ = bmh::decode_colors(em::read_file(folder / "M3PC.COL")).raw;
        if (background_.width != 320 || background_.height != 240) throw em::FormatError("KB/129.VGA hat nicht 320 x 240");
        ok_ = true;
    } catch (const std::exception& e) {
        error_ = e.what();
    }
}

void DeskPreview::text(Image& out, int x, int baseline, const std::string& s, uint8_t color, int right) const {
    std::string iso;
    try {
        iso = em::utf8_to_iso646de(s);
    } catch (const std::exception&) {
        iso = s;
    }
    int width = small_.text_width(iso);
    if (right >= 0) x += (right - x) / 2 - width / 2;
    if (x < 0 || x + width > out.width || baseline < 5 || baseline >= out.height) return;
    Image mask(std::max(1, width), 6);
    small_.draw(mask, 0, 0, iso, 1);
    int gradient = 0;
    while (gradient < 32 && exe_.u8(0xa3b93 + uint32_t(gradient)) != color) ++gradient;
    for (int yy = 0; yy < 6; ++yy)
        for (int xx = 0; xx < width; ++xx)
            if (mask.at(xx, yy)) out.at(x + xx, baseline - 5 + yy) = exe_.u8(0xa388a + uint32_t(gradient * 6 + yy));
}

void DeskPreview::frame(Image& out, int x, int y, int w, int h) const {
    if (w < 8 || h < 8) return;
    for (int yy = 4; yy < h - 3; ++yy)
        for (int xx = 4; xx < w - 3; ++xx)
            if (x + xx >= 0 && y + yy >= 0 && x + xx < out.width && y + yy < out.height)
                out.at(x + xx, y + yy) = exe_.u8(0xa3357 + uint32_t(((yy - 4) % 16) * 16 + (xx - 4) % 16));
    copy(out, widgets_, 0, 0, x, y, 4, 4);
    copy(out, widgets_, 4, 0, x + w - 4, y, 4, 4);
    copy(out, widgets_, 0, 4, x, y + h - 4, 4, 4);
    copy(out, widgets_, 4, 4, x + w - 4, y + h - 4, 4, 4);
    for (int k = 4; k < w - 4; k += 74) {
        int n = std::min(74, w - 4 - k);
        copy(out, widgets_, 0, 104, x + k, y, n, 4);
        copy(out, widgets_, 0, 108, x + k, y + h - 4, n, 4);
    }
    for (int k = 4; k < h - 4; k += 96) {
        int n = std::min(96, h - 4 - k);
        copy(out, widgets_, 0, 8, x, y + k, 4, n);
        copy(out, widgets_, 4, 8, x + w - 4, y + k, 4, n);
    }
}

void DeskPreview::digits(Image& out, int value, int sx, int sy, int w, int h, int x, int y, int base, int gap) const {
    int count = 1;
    for (int n = value; n >= base; n /= base) ++count;
    int cursor = x - w + (w + gap) * count - ((w + gap) * count) / 2;
    do {
        for (int yy = 0; yy < h; ++yy)
            for (int xx = 0; xx < w; ++xx) {
                int px = sx + (value % base) * w + xx, py = sy + yy;
                if (px >= icons_.width || py >= icons_.height) continue;
                uint8_t c = icons_.pixels[size_t(py) * size_t(icons_.width) + size_t(px)];
                if (c != 0 && cursor + xx >= 0 && cursor + xx < out.width && y + yy >= 0 && y + yy < out.height) out.at(cursor + xx, y + yy) = c;
            }
        value /= base;
        cursor -= w + gap;
    } while (value);
}

void DeskPreview::badge(Image& out, int x, int y, int selector, bool own) const {
    line(out, x - 1, y - 1, x + 38, y - 1, 0x46);
    line(out, x - 1, y - 1, x - 1, y + 38, 0x46);
    line(out, x - 1, y + 38, x + 38, y + 38, 0x40);
    line(out, x + 38, y - 1, x + 38, y + 38, 0x40);
    if (own) {
        try {
            Image atlas = bmh::decode_bmh_vga(em::read_file(folder_ / "W" / (std::to_string((selector & 0x1ff) >> 3) + ".VGA"))).image;
            if (atlas.width >= 304 && atlas.height >= 38) {
                copy(out, atlas, ((selector & 0x1ff) & 7) * 38, 0, x, y, 38, 38);
                return;
            }
        } catch (const std::exception&) {
        }
    }
    copy(out, widgets_, 8, 0, x, y, 38, 38);  // the fallback tile of the game
}

void DeskPreview::draw_item(Image& out, const DeskLayout& layout, const DeskItem& item, const PreviewData& d) const {
    int x = item.x, y = item.y;
    if (item.kind < 50) {
        copy(out, icons_, (item.kind % 8) * 32, (item.kind / 8) * 25, x, y, 32, 25);
        return;
    }
    if (item.open) {
        frame(out, x, y, item.w, item.h);
        copy(out, icons_, 192, 95, x, y, 4, 4);  // the drawer handle replaces the corner
        x += 4;
        y += 4;
    }
    switch (item.kind - 50) {
    case 0: case 1: case 2: {  // folders: the icons that were put into them
        int folder = item.kind - 50, left = x + 5, top = y + 4, cx = left, cy = top, right = item.x + item.w - 4, bottom = item.y + item.h - 4;
        for (int i = 1; i <= 30; ++i) {
            DeskItem ic = layout.item(i);
            if (ic.on_desk || ic.hidden || ic.folder != folder) continue;
            int tile = i - 1;
            if (cx + 32 > right) cx = left, cy += 27;
            if (cy + 25 > bottom) break;
            copy(out, icons_, (tile % 8) * 32, (tile / 8) * 25, cx, cy, 32, 25);
            cx += 34;
        }
        break;
    }
    case 3: case 4:  // league curves: the axes only (the curve needs the table history)
        line(out, x + 5, y + 1, x + 5, y + 43, 0x6a);
        line(out, x + 5, y + 43, x + 85, y + 43, 0x6a);
        text(out, x + 5, y + 49, "Tabellenkurve", 0x6a, x + 85);
        break;
    case 5:
        copy(out, icons_, 0, 129, x + 1, y + 1, 89, 26);
        rect(out, x + 35, y + 26, (d.ticket_price - 8) * 3 + 1, 1, 0x7a);
        text(out, x + 25, y + 6, money(d.balance), exe_.u8(0xa5139 + uint32_t(d.balance >= 0)), x + 96);
        text(out, x + 25, y + 14, money(d.savings), exe_.u8(0xa513a), x + 96);
        break;
    case 6:
        for (int i = 0; i < 10; ++i) copy(out, icons_, 0, 118, x + (i % 5) * 7, y + (i / 5) * 7, 7, 7);  // all green
        break;
    case 7:
        copy(out, icons_, 8, 111, x + 1, y + 1, 88, 17);
        rect(out, x + 10, y + 8, (d.fans * 69) / 100 + 1, 2, 0x7a);
        break;
    case 8:
        copy(out, icons_, 210, 111, x + 1, y + 1, 51, 52);
        digits(out, d.day, 90, 146, 12, 12, x + 22, y + 22, 10, 1);
        digits(out, d.weekday, 90, 158, 17, 5, x + 24, y + 15, 7, 1);
        digits(out, d.month - 1, 0, 163, 20, 5, x + 22, y + 36, 12, 1);
        digits(out, d.year, 90, 141, 4, 5, x + 22, y + 43, 10, 1);
        break;
    case 9:
        text(out, x + 1, y + 6, "Letzte Spiele", 0x6a, x + item.w - 1);
        break;
    case 10:
        text(out, x + 1, y + 6, "Direkter Vergleich", 0x6a, x + 115);
        text(out, x + 1, y + 13, d.opponent_name, 0x6a, x + 115);
        break;
    case 11: case 12:
        text(out, x, y + 6, std::to_string(d.position) + ". Platz, Stärke " + std::to_string(d.strength), 0x5f, x + 94);
        break;
    case 14:
        for (int i = 0; i < 5; ++i) copy(out, icons_, 97, 111, x + 3 + i * 33, y + 2, 32, 30);
        break;
    case 15:
        text(out, x, y + 6, "Nächster Wettbewerb", 0x6a, x + 141);
        text(out, x, y + 21, d.club_name, 0x5f, x + 141);
        text(out, x, y + 27, "-", 0x5f, x + 141);
        text(out, x, y + 33, d.opponent_name, 0x5f, x + 141);
        break;
    case 16:
        badge(out, x + 1, y + 1, d.badge, true);
        break;
    case 17:
        badge(out, x + 1, y + 1, 0, false);
        break;
    case 18:
        border(out, x + 1, y + 1);
        copy(out, portraits_, (d.portrait % 6) * 38, (d.portrait / 6) * 38, x + 1, y + 1, 38, 38);
        break;
    case 19:
        text(out, x, y + 6, d.manager_name, 0x5f);
        break;
    case 20:
        text(out, x, y + 6, d.club_name, 0x5f, x + 94);
        break;
    case 21:
        text(out, x, y + 6, d.opponent_name, 0x5f, x + 94);
        break;
    default: break;  // kinds 13 and 22: empty in the game as well
    }
}

Image DeskPreview::render(const DeskLayout& layout, const PreviewData& data) const {
    Image out = background_;
    rect(out, 0, 228, 320, 11, 0x44);
    std::vector<int> order = layout.order();
    // shadows of icons and open drawers come first
    for (int i : order) {
        DeskItem d = layout.item(i);
        if (d.kind < 50 || d.open) {
            rect(out, d.x + 2, d.y + d.h, d.w, 2, 0x40);
            rect(out, d.x + d.w, d.y + 2, 2, d.h, 0x40);
        }
    }
    for (int i : order) draw_item(out, layout, layout.item(i), data);
    return out;
}

PreviewData DeskPreview::from_save(const BmhSaveDoc& save, int slot) {
    PreviewData d;
    if (slot < 0 || slot >= save.manager_count()) return d;
    d.from_save = true;
    d.manager_name = save.manager_name(slot);
    int club = save.manager_club(slot);
    if (club >= 0) {
        d.club_name = save.club_name(size_t(club));
        d.badge = save.club_badge(club);
    }
    d.balance = save.balance(slot);
    d.savings = save.fixed_deposit(slot);
    d.fans = std::min(100, save.manager_byte(slot, 0x211));
    d.portrait = std::min(11, save.manager_byte(slot, 0x221));
    d.ticket_price = std::max(8, save.manager_byte(slot, 0x26e));
    return d;
}

} // namespace eddi

namespace eddi {

void DeskPreview::folder_sizes(std::array<uint8_t, 13>& widths, std::array<uint8_t, 13>& heights) const {
    for (uint32_t i = 0; i < 13; ++i) {
        widths[i] = exe_.u8(0xa1896 + i);
        heights[i] = exe_.u8(0xa18a3 + i);
    }
}

} // namespace eddi
