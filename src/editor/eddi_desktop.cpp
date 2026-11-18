// SPDX-License-Identifier: GPL-3.0-only
#define NOMINMAX
#include "editor/eddi_desktop.hpp"

#include <commdlg.h>
#include <windowsx.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <set>
#include <vector>

#include "editor/bmh_desk_preview.hpp"
#include "editor/bmh_desktop_doc.hpp"
#include "formats/bmh_vga.hpp"

namespace fs = std::filesystem;

namespace eddi::ui {
namespace {

enum {
    ID_SRC = 3300, ID_SAVEAS, ID_UNDO, ID_REDO, ID_ZOOM, ID_SNAP, ID_GUIDES, ID_GRID, ID_CANVAS, ID_LIST,
    ID_X, ID_Y, ID_W, ID_H, ID_ONDESK, ID_APPLY, ID_FRONT, ID_BACK,
    ID_AL_L, ID_AL_CH, ID_AL_R, ID_AL_T, ID_AL_CV, ID_AL_B, ID_DIST_H, ID_DIST_V, ID_MIRROR, ID_INFO, ID_PREVIEW, ID_LOC,
};

std::wstring widen(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
    std::wstring w(size_t(n), 0);
    MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), n);
    return w;
}

constexpr int kSnapValues[] = {0, 1, 2, 4, 5, 8, 10};
constexpr int kThreshold = 3;  // desk pixels within which items snap to guides

struct Guide {
    bool vertical;  // true: a vertical line at x = pos
    int pos;
};

using Rgb = std::array<uint8_t, 3>;

struct State {
    DesktopHost host;
    std::unique_ptr<BmhDesktopDoc> doc;
    // drawing data
    bool have_bg = false, have_icons = false;
    bmh::Image bg, icons;
    std::array<Rgb, 256> bg_pal{}, icon_pal{};
    std::vector<uint32_t> bg_scaled;
    int scaled_zoom = 0;
    // controls
    HWND src{}, saveas{}, undo{}, redo{}, zoom_cb{}, snap_cb{}, guides_cb{}, grid_cb{}, canvas{}, list{};
    HWND ex{}, ey{}, ew{}, eh{}, ondesk{}, apply{}, front{}, back{}, al[6]{}, dist_h{}, dist_v{}, mirror{}, info{};
    HWND labels[4]{};
    HWND preview_cb{}, loc_cb{};
    std::unique_ptr<DeskPreview> preview;
    bool preview_on = false;
    // state
    int zoom = 2, snap = 5;
    bool guides_on = true, grid_on = true;
    std::vector<int> sel;
    int primary = 0;
    std::vector<std::string> sources;  // combo entries: file names or "@slot0".."@slot4"
    std::wstring buf;
    // drag
    enum Mode { None, Move, Band } mode = None;
    int mx0 = 0, my0 = 0;                // mouse at drag start (client px)
    DeskLayout base;                     // layout at drag start
    int bl = 0, bt = 0, br = 0, bb = 0;  // bounding box of the selection at drag start
    std::vector<Guide> guides;
    int band_x0 = 0, band_y0 = 0, band_x1 = 0, band_y1 = 0;  // rubber band in desk px
    std::vector<int> sel_before_band;
    bool initialised = false;
};
State S;

void say(const std::string& s) {
    if (S.host.status) S.host.status(s);
}
void changed() {
    if (S.host.changed) S.host.changed();
}

HWND make(const wchar_t* cls, const wchar_t* text, DWORD style, int id) {
    HWND h = CreateWindowExW(0, cls, text, WS_CHILD | style, 0, 0, 10, 10, S.host.main, HMENU(INT_PTR(id)), S.host.inst, nullptr);
    SendMessageW(h, WM_SETFONT, WPARAM(S.host.font), TRUE);
    return h;
}

int get_int(HWND e) {
    wchar_t b[32];
    GetWindowTextW(e, b, 32);
    return _wtoi(b);
}
void set_int(HWND e, int v) { SetWindowTextW(e, std::to_wstring(v).c_str()); }

bool selected(int i) { return std::find(S.sel.begin(), S.sel.end(), i) != S.sel.end(); }

// ---- Pictures --------------------------------------------------------------------------------------------

void load_pictures() {
    std::array<uint8_t, 768> std_raw{};
    bool have_std = false;
    try {
        bmh::Colors c = bmh::decode_colors(em::read_file(S.host.folder / "M3PC.COL"));
        std_raw = c.raw;
        have_std = true;
    } catch (const std::exception&) {
    }
    auto palette_of = [&](const std::array<uint8_t, 768>& raw) {
        std::array<Rgb, 256> p{};
        for (int i = 0; i < 256; ++i)
            p[size_t(i)] = {uint8_t(bmh::Colors::to8(raw[size_t(i) * 3])), uint8_t(bmh::Colors::to8(raw[size_t(i) * 3 + 1])), uint8_t(bmh::Colors::to8(raw[size_t(i) * 3 + 2]))};
        return p;
    };
    try {
        bmh::VgaFile f = bmh::decode_bmh_vga(em::read_file(S.host.folder / "KB" / "129.VGA"));
        S.bg = f.image;
        if (f.has_palette) S.bg_pal = palette_of(f.palette);
        else if (have_std) S.bg_pal = palette_of(std_raw);
        S.have_bg = f.has_palette || have_std;
    } catch (const std::exception&) {
    }
    try {
        bmh::VgaFile f = bmh::decode_bmh_vga(em::read_file(S.host.folder / "KB" / "3.VGA"));
        S.icons = f.image;
        S.icon_pal = palette_of(f.has_palette ? f.palette : std_raw);
        S.have_icons = f.has_palette || have_std;
    } catch (const std::exception&) {
    }
}

void rebuild_bg_scaled() {
    int z = S.zoom;
    S.bg_scaled.assign(size_t(kDeskWidth * z) * size_t(kDeskHeight * z), 0xFF303038);
    if (S.have_bg) {
        for (int y = 0; y < kDeskHeight * z; ++y)
            for (int x = 0; x < kDeskWidth * z; ++x) {
                int sx = x / z, sy = y / z;
                if (sx >= S.bg.width || sy >= S.bg.height) continue;
                const Rgb& c = S.bg_pal[S.bg.at(sx, sy)];
                S.bg_scaled[size_t(y) * size_t(kDeskWidth * z) + size_t(x)] = 0xFF000000u | uint32_t(c[0]) << 16 | uint32_t(c[1]) << 8 | c[2];
            }
    }
    S.scaled_zoom = z;
}

// ---- Geometry helpers -----------------------------------------------------------------------------------------

int floor_div(int a, int b) { return a >= 0 ? a / b : -((-a + b - 1) / b); }

std::vector<int> items_on_desk_front_to_back() {
    std::vector<int> o = S.doc->layout().order();
    std::reverse(o.begin(), o.end());
    return o;
}

int hit_test(int px, int py) {
    for (int i : items_on_desk_front_to_back()) {
        DeskItem d = S.doc->layout().item(i);
        if (px >= d.x && px < d.x + d.w && py >= d.y && py < d.y + d.h) return i;
    }
    return 0;
}

void selection_bounds(const DeskLayout& l, int& L, int& T, int& R, int& B) {
    L = T = 1 << 30;
    R = B = -(1 << 30);
    for (int i : S.sel) {
        DeskItem d = l.item(i);
        L = std::min(L, d.x), T = std::min(T, d.y), R = std::max(R, d.x + d.w), B = std::max(B, d.y + d.h);
    }
}

// ---- UI sync ------------------------------------------------------------------------------------------------------

void refresh_list_selection() {
    if (!S.list) return;
    ListView_SetItemState(S.list, -1, 0, LVIS_SELECTED);
    if (S.primary >= 1) {
        ListView_SetItemState(S.list, S.primary - 1, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
        ListView_EnsureVisible(S.list, S.primary - 1, FALSE);
    }
}

void fill_props() {
    bool ok = S.doc->is_open() && S.primary >= 1;
    for (HWND h : {S.ex, S.ey, S.ew, S.eh, S.ondesk, S.apply, S.front, S.back}) EnableWindow(h, ok);
    if (!ok) return;
    DeskItem d = S.doc->layout().item(S.primary);
    set_int(S.ex, d.x);
    set_int(S.ey, d.y);
    set_int(S.ew, d.w);
    set_int(S.eh, d.h);
    SendMessageW(S.ondesk, BM_SETCHECK, d.on_desk ? BST_CHECKED : BST_UNCHECKED, 0);
    bool folder_drawer = d.kind >= 50 && d.kind <= 52;  // the game derives their size from the icons inside
    EnableWindow(S.ew, !d.is_icon() && !folder_drawer);
    EnableWindow(S.eh, !d.is_icon() && !folder_drawer);
    EnableWindow(S.ondesk, !d.is_icon());
    EnableWindow(S.loc_cb, d.is_icon() && d.index <= 30);
    SendMessageW(S.loc_cb, CB_SETCURSEL, d.is_icon() ? (d.on_desk ? 0 : std::min(2, d.folder) + 1) : 0, 0);
    std::string info = DeskLayout::kind_name(d.kind) + (d.hidden ? "  (ausgeblendet-Bit gesetzt)" : "") + (!d.is_icon() && d.open ? "  (offen)" : "") +
                       (!d.on_desk && d.folder ? "  (in Ordner " + std::to_string(d.folder) + ")" : "");
    SetWindowTextW(S.info, widen(info).c_str());
}

void refresh_all() {
    if (!S.initialised) return;
    EnableWindow(S.undo, S.doc->can_undo());
    EnableWindow(S.redo, S.doc->can_redo());
    EnableWindow(S.saveas, S.doc->is_open());
    int n = S.doc->is_open() ? 53 : 0;
    ListView_SetItemCountEx(S.list, n, 0);
    InvalidateRect(S.list, nullptr, TRUE);
    InvalidateRect(S.canvas, nullptr, FALSE);
    fill_props();
}

void set_selection(std::vector<int> sel, int primary) {
    S.sel = std::move(sel);
    S.primary = primary;
    refresh_list_selection();
    fill_props();
    InvalidateRect(S.canvas, nullptr, FALSE);
}

// ---- Canvas -------------------------------------------------------------------------------------------------------

void blend_rect(std::vector<uint32_t>& px, int W, int x0, int y0, int x1, int y1, uint32_t color, int alpha) {
    for (int y = std::max(0, y0); y < y1; ++y)
        for (int x = std::max(0, x0); x < x1 && x < W; ++x) {
            uint32_t& p = px[size_t(y) * size_t(W) + size_t(x)];
            uint32_t r = ((p >> 16 & 255) * uint32_t(255 - alpha) + (color >> 16 & 255) * uint32_t(alpha)) / 255;
            uint32_t g = ((p >> 8 & 255) * uint32_t(255 - alpha) + (color >> 8 & 255) * uint32_t(alpha)) / 255;
            uint32_t b = ((p & 255) * uint32_t(255 - alpha) + (color & 255) * uint32_t(alpha)) / 255;
            p = 0xFF000000u | r << 16 | g << 8 | b;
        }
}

void paint_canvas(HWND h) {
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(h, &ps);
    int z = S.zoom, W = kDeskWidth * z, H = kDeskHeight * z;
    if (S.scaled_zoom != z) rebuild_bg_scaled();
    std::vector<uint32_t> px = S.bg_scaled;
    bool use_preview = S.preview_on && S.preview && S.preview->ok() && S.doc->is_open();
    if (use_preview) {
        BmhSaveDoc* sv = S.host.save ? S.host.save() : nullptr;
        int slot = S.doc->source().rfind("Savegame, Manager ", 0) == 0 ? S.doc->source().back() - '1' : 0;
        PreviewData pd = sv ? DeskPreview::from_save(*sv, slot) : PreviewData{};
        bmh::Image img = S.preview->render(S.doc->layout(), pd);
        const auto& pal = S.preview->palette();
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x) {
                int i = img.at(x / z, y / z);
                px[size_t(y) * size_t(W) + size_t(x)] = 0xFF000000u | uint32_t(bmh::Colors::to8(pal[size_t(i) * 3])) << 16 | uint32_t(bmh::Colors::to8(pal[size_t(i) * 3 + 1])) << 8 | uint32_t(bmh::Colors::to8(pal[size_t(i) * 3 + 2]));
            }
    }

    std::vector<std::pair<RECT, std::wstring>> labels;
    if (S.doc->is_open() && !use_preview) {
        const DeskLayout& l = S.doc->layout();
        for (int i : l.order()) {
            DeskItem d = l.item(i);
            if (d.is_icon() && S.have_icons) {
                int sx0 = (d.kind % 8) * 32, sy0 = (d.kind / 8) * 25;
                for (int y = 0; y < d.h && y < 25; ++y)
                    for (int x = 0; x < d.w && x < 32; ++x) {
                        if (sx0 + x >= S.icons.width || sy0 + y >= S.icons.height) continue;
                        uint8_t idx = S.icons.at(sx0 + x, sy0 + y);
                        if (idx == 0) continue;
                        const Rgb& c = S.icon_pal[idx];
                        uint32_t v = 0xFF000000u | uint32_t(c[0]) << 16 | uint32_t(c[1]) << 8 | c[2];
                        for (int yy = 0; yy < z; ++yy)
                            for (int xx = 0; xx < z; ++xx) {
                                int ox = (d.x + x) * z + xx, oy = (d.y + y) * z + yy;
                                if (ox < W && oy < H) px[size_t(oy) * size_t(W) + size_t(ox)] = v;
                            }
                    }
            } else {
                // drawers (and icons without a picture): translucent box with a frame and a label
                uint32_t color = d.kind >= 50 && d.kind <= 52 ? 0x00D8B040 : 0x004080D0;
                blend_rect(px, W, d.x * z, d.y * z, (d.x + d.w) * z, (d.y + d.h) * z, color, d.open ? 110 : 70);
                RECT r{d.x * z, d.y * z, (d.x + d.w) * z, (d.y + d.h) * z};
                labels.push_back({r, widen(DeskLayout::kind_name(d.kind))});
            }
        }
    }
    BITMAPINFO bi{};
    bi.bmiHeader = {sizeof(BITMAPINFOHEADER), W, -H, 1, 32, BI_RGB};
    StretchDIBits(dc, 0, 0, W, H, 0, 0, W, H, px.data(), &bi, DIB_RGB_COLORS, SRCCOPY);

    SetBkMode(dc, TRANSPARENT);
    HGDIOBJ old_font = SelectObject(dc, S.host.font);
    // grid
    if (S.grid_on && S.doc->is_open()) {
        // dots at the grid crossings (lines would hide the picture)
        int g = S.snap > 1 ? S.snap : 10;
        for (int gy = g; gy < kDeskHeight; gy += g)
            for (int gx = g; gx < kDeskWidth; gx += g) SetPixel(dc, gx * z, gy * z, RGB(235, 235, 235));
    }
    // centre lines of the screen
    if (S.guides_on && S.doc->is_open()) {
        HPEN pen = CreatePen(PS_DOT, 1, RGB(255, 255, 255));
        HGDIOBJ op = SelectObject(dc, pen);
        MoveToEx(dc, W / 2, 0, nullptr);
        LineTo(dc, W / 2, H);
        MoveToEx(dc, 0, H / 2, nullptr);
        LineTo(dc, W, H / 2);
        SelectObject(dc, op);
        DeleteObject(pen);
    }
    // labels of drawers
    SetTextColor(dc, RGB(255, 255, 255));
    for (auto& [r, t] : labels) {
        RECT rr = r;
        rr.left += 3, rr.top += 2;
        DrawTextW(dc, t.c_str(), -1, &rr, DT_LEFT | DT_TOP | DT_WORDBREAK | DT_NOPREFIX);
    }
    // selection
    if (S.doc->is_open()) {
        for (int i : S.sel) {
            DeskItem d = S.doc->layout().item(i);
            HPEN pen = CreatePen(PS_SOLID, i == S.primary ? 3 : 2, i == S.primary ? RGB(255, 230, 0) : RGB(0, 230, 255));
            HGDIOBJ op = SelectObject(dc, pen), ob = SelectObject(dc, GetStockObject(NULL_BRUSH));
            Rectangle(dc, d.x * z, d.y * z, (d.x + d.w) * z + 1, (d.y + d.h) * z + 1);
            SelectObject(dc, ob);
            SelectObject(dc, op);
            DeleteObject(pen);
        }
    }
    // active guides while dragging
    for (const Guide& g : S.guides) {
        HPEN pen = CreatePen(PS_SOLID, 1, RGB(255, 0, 255));
        HGDIOBJ op = SelectObject(dc, pen);
        if (g.vertical) {
            MoveToEx(dc, g.pos * z, 0, nullptr);
            LineTo(dc, g.pos * z, H);
        } else {
            MoveToEx(dc, 0, g.pos * z, nullptr);
            LineTo(dc, W, g.pos * z);
        }
        SelectObject(dc, op);
        DeleteObject(pen);
    }
    // rubber band
    if (S.mode == State::Band) {
        HPEN pen = CreatePen(PS_DASH, 1, RGB(255, 255, 255));
        HGDIOBJ op = SelectObject(dc, pen), ob = SelectObject(dc, GetStockObject(NULL_BRUSH));
        Rectangle(dc, std::min(S.band_x0, S.band_x1) * z, std::min(S.band_y0, S.band_y1) * z, std::max(S.band_x0, S.band_x1) * z, std::max(S.band_y0, S.band_y1) * z);
        SelectObject(dc, ob);
        SelectObject(dc, op);
        DeleteObject(pen);
    }
    SelectObject(dc, old_font);
    EndPaint(h, &ps);
}

// Snap the moved bounding box to other items, the screen edges/centre and the grid. Returns the corrected dx, dy
// and fills S.guides.
void snapped_delta(int& dx, int& dy, bool use_snap) {
    S.guides.clear();
    if (!use_snap) return;
    std::set<int> xs{0, kDeskWidth / 2, kDeskWidth}, ys{0, kDeskHeight / 2, kDeskHeight};
    if (S.guides_on) {
        for (int i : S.base.order()) {
            if (selected(i)) continue;
            DeskItem d = S.base.item(i);
            xs.insert(d.x), xs.insert(d.x + d.w), xs.insert(d.x + d.w / 2);
            ys.insert(d.y), ys.insert(d.y + d.h), ys.insert(d.y + d.h / 2);
        }
    }
    auto fit = [&](int lo, int hi, const std::set<int>& cand, int& delta, bool vertical) {
        int mid = (lo + hi) / 2, bestdiff = 1 << 30, bestpos = 0;
        for (int edge : {lo + delta, mid + delta, hi + delta})
            for (int c : cand) {
                int diff = c - edge;
                if (std::abs(diff) <= kThreshold && std::abs(diff) < std::abs(bestdiff)) {
                    bestdiff = diff;
                    bestpos = c;
                }
            }
        if (std::abs(bestdiff) > kThreshold) return false;
        delta += bestdiff;
        S.guides.push_back({vertical, bestpos});
        return true;
    };
    bool fx = S.guides_on && fit(S.bl, S.br, xs, dx, true);
    bool fy = S.guides_on && fit(S.bt, S.bb, ys, dy, false);
    if (S.snap > 1) {
        if (!fx) dx = int(std::lround(double(S.bl + dx) / S.snap)) * S.snap - S.bl;
        if (!fy) dy = int(std::lround(double(S.bt + dy) / S.snap)) * S.snap - S.bt;
    }
}

void canvas_mouse_to_desk(LPARAM l, int& x, int& y) {
    x = floor_div(GET_X_LPARAM(l), S.zoom);
    y = floor_div(GET_Y_LPARAM(l), S.zoom);
}

void update_band_selection() {
    int L = std::min(S.band_x0, S.band_x1), R = std::max(S.band_x0, S.band_x1), T = std::min(S.band_y0, S.band_y1), B = std::max(S.band_y0, S.band_y1);
    std::vector<int> sel = S.sel_before_band;
    for (int i : S.doc->layout().order()) {
        DeskItem d = S.doc->layout().item(i);
        bool hit = d.x < R && d.x + d.w > L && d.y < B && d.y + d.h > T;
        if (hit && std::find(sel.begin(), sel.end(), i) == sel.end()) sel.push_back(i);
    }
    S.sel = sel;
    S.primary = sel.empty() ? 0 : sel.back();
}

void move_selection_by(int dx, int dy) {
    if (S.sel.empty()) return;
    if (S.doc->move_group(S.sel, dx, dy)) {
        refresh_all();
        changed();
    }
}

LRESULT CALLBACK canvas_proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_PAINT: paint_canvas(h); return 0;
    case WM_ERASEBKGND: return 1;
    case WM_GETDLGCODE: return DLGC_WANTARROWS | DLGC_WANTCHARS;
    case WM_LBUTTONDOWN: {
        if (!S.doc->is_open()) return 0;
        SetFocus(h);
        int px, py;
        canvas_mouse_to_desk(l, px, py);
        bool shift = (w & MK_SHIFT) || (w & MK_CONTROL);
        int hit = hit_test(px, py);
        if (hit) {
            if (shift) {
                if (selected(hit)) S.sel.erase(std::find(S.sel.begin(), S.sel.end(), hit));
                else S.sel.push_back(hit);
                S.primary = selected(hit) ? hit : (S.sel.empty() ? 0 : S.sel.back());
                set_selection(S.sel, S.primary);
                return 0;
            }
            if (!selected(hit)) set_selection({hit}, hit);
            else {
                S.primary = hit;
                fill_props();
                refresh_list_selection();
            }
            // start moving the whole selection
            S.mode = State::Move;
            S.mx0 = GET_X_LPARAM(l);
            S.my0 = GET_Y_LPARAM(l);
            S.base = S.doc->layout();
            selection_bounds(S.base, S.bl, S.bt, S.br, S.bb);
            S.doc->begin_change();
            SetCapture(h);
        } else {
            S.mode = State::Band;
            S.sel_before_band = shift ? S.sel : std::vector<int>{};
            S.band_x0 = S.band_x1 = px;
            S.band_y0 = S.band_y1 = py;
            update_band_selection();
            SetCapture(h);
            InvalidateRect(h, nullptr, FALSE);
        }
        return 0;
    }
    case WM_MOUSEMOVE: {
        if (S.mode == State::Move) {
            int dx = floor_div(GET_X_LPARAM(l) - S.mx0, S.zoom), dy = floor_div(GET_Y_LPARAM(l) - S.my0, S.zoom);
            bool use_snap = (GetKeyState(VK_MENU) & 0x8000) == 0;
            snapped_delta(dx, dy, use_snap);
            S.doc->apply_move(S.sel, dx, dy, S.base);
            InvalidateRect(h, nullptr, FALSE);
            if (S.primary >= 1) {
                DeskItem d = S.doc->layout().item(S.primary);
                set_int(S.ex, d.x);
                set_int(S.ey, d.y);
            }
        } else if (S.mode == State::Band) {
            canvas_mouse_to_desk(l, S.band_x1, S.band_y1);
            update_band_selection();
            InvalidateRect(h, nullptr, FALSE);
        }
        return 0;
    }
    case WM_LBUTTONUP: {
        if (S.mode == State::None) return 0;
        State::Mode mode = S.mode;
        S.mode = State::None;
        S.guides.clear();
        ReleaseCapture();
        if (mode == State::Move) S.doc->end_change();
        refresh_all();
        refresh_list_selection();
        changed();
        return 0;
    }
    case WM_KEYDOWN: {
        bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0, shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
        int step = shift ? 5 : 1;
        switch (w) {
        case VK_LEFT: move_selection_by(-step, 0); return 0;
        case VK_RIGHT: move_selection_by(step, 0); return 0;
        case VK_UP: move_selection_by(0, -step); return 0;
        case VK_DOWN: move_selection_by(0, step); return 0;
        case 'Z':
            if (ctrl && S.doc->undo()) { refresh_all(); changed(); }
            return 0;
        case 'Y':
            if (ctrl && S.doc->redo()) { refresh_all(); changed(); }
            return 0;
        case 'A':
            if (ctrl) {
                set_selection(S.doc->layout().order(), S.doc->layout().order().empty() ? 0 : S.doc->layout().order().back());
            }
            return 0;
        case VK_ESCAPE: set_selection({}, 0); return 0;
        }
        return 0;
    }
    }
    return DefWindowProcW(h, m, w, l);
}

// ---- Sources ---------------------------------------------------------------------------------------------------------

void fill_sources() {
    SendMessageW(S.src, CB_RESETCONTENT, 0, 0);
    S.sources.clear();
    for (const std::string& f : S.doc->files()) {
        S.sources.push_back(f);
        SendMessageW(S.src, CB_ADDSTRING, 0, LPARAM(widen(f).c_str()));
    }
    BmhSaveDoc* save = S.host.save ? S.host.save() : nullptr;
    if (save) {
        for (int i = 0; i < save->manager_count(); ++i) {
            S.sources.push_back("@slot" + std::to_string(i));
            SendMessageW(S.src, CB_ADDSTRING, 0, LPARAM(widen("Savegame: Manager " + std::to_string(i + 1) + " (" + save->manager_name(i) + ")").c_str()));
        }
    }
    int cur = -1;
    for (size_t i = 0; i < S.sources.size(); ++i)
        if (S.doc->is_open() && (S.sources[i] == S.doc->source() || (S.sources[i].rfind("@slot", 0) == 0 && S.doc->source().rfind("Savegame, Manager ", 0) == 0 &&
                                                                    S.sources[i].back() == S.doc->source().back() - 1)))
            cur = int(i);
    SendMessageW(S.src, CB_SETCURSEL, cur, 0);
}

bool open_source(size_t i) {
    if (i >= S.sources.size()) return false;
    const std::string& s = S.sources[i];
    bool ok = s.rfind("@slot", 0) == 0 ? S.doc->open_slot(S.host.save ? S.host.save() : nullptr, s.back() - '0') : S.doc->open_file(s);
    say(S.doc->status());
    set_selection({}, 0);
    refresh_all();
    changed();
    return ok;
}

bool confirm_discard() {
    if (!S.doc->dirty()) return true;
    int r = MessageBoxW(S.host.main, L"Der Schreibtisch hat ungespeicherte Änderungen. Speichern?", L"EddiS2000", MB_YESNOCANCEL | MB_ICONQUESTION);
    if (r == IDCANCEL) return false;
    if (r == IDYES) {
        bool ok = S.doc->save();
        say(S.doc->status());
        changed();
        return ok;
    }
    S.doc->revert();
    return true;
}

void do_edit(bool changed_ok) {
    if (changed_ok) {
        refresh_all();
        changed();
    }
}

} // namespace

void desktop_init(const DesktopHost& host) {
    S.host = host;
    S.doc = std::make_unique<BmhDesktopDoc>(host.folder);
    load_pictures();
    S.preview = std::make_unique<DeskPreview>(host.folder);
    if (S.preview->ok()) {
        std::array<uint8_t, 13> fw{}, fh{};
        S.preview->folder_sizes(fw, fh);
        S.doc->set_folder_sizes(fw, fh);
    }

    WNDCLASSEXW wc{sizeof wc};
    wc.hInstance = host.inst;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.lpfnWndProc = canvas_proc;
    wc.lpszClassName = L"EddiDesk";
    RegisterClassExW(&wc);

    S.src = make(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, ID_SRC);
    S.saveas = make(L"BUTTON", L"Speichern unter…", BS_PUSHBUTTON | WS_TABSTOP, ID_SAVEAS);
    S.undo = make(L"BUTTON", L"Rückgängig", BS_PUSHBUTTON | WS_TABSTOP, ID_UNDO);
    S.redo = make(L"BUTTON", L"Wiederholen", BS_PUSHBUTTON | WS_TABSTOP, ID_REDO);
    S.zoom_cb = make(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_TABSTOP, ID_ZOOM);
    for (int z = 1; z <= 3; ++z) SendMessageW(S.zoom_cb, CB_ADDSTRING, 0, LPARAM((L"Zoom " + std::to_wstring(z) + L"x").c_str()));
    SendMessageW(S.zoom_cb, CB_SETCURSEL, S.zoom - 1, 0);
    S.snap_cb = make(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_TABSTOP, ID_SNAP);
    for (int v : kSnapValues) SendMessageW(S.snap_cb, CB_ADDSTRING, 0, LPARAM((v == 0 ? L"Raster: aus" : (L"Raster: " + std::to_wstring(v) + L" Pixel")).c_str()));
    SendMessageW(S.snap_cb, CB_SETCURSEL, 4, 0);  // 5 px is the grid of the original
    S.guides_cb = make(L"BUTTON", L"Hilfslinien", BS_AUTOCHECKBOX | WS_TABSTOP, ID_GUIDES);
    SendMessageW(S.guides_cb, BM_SETCHECK, BST_CHECKED, 0);
    S.grid_cb = make(L"BUTTON", L"Raster zeigen", BS_AUTOCHECKBOX | WS_TABSTOP, ID_GRID);
    SendMessageW(S.grid_cb, BM_SETCHECK, BST_CHECKED, 0);
    S.canvas = make(L"EddiDesk", L"", WS_BORDER | WS_TABSTOP, ID_CANVAS);
    S.list = make(WC_LISTVIEWW, L"", LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS | LVS_OWNERDATA | WS_BORDER | WS_TABSTOP, ID_LIST);
    ListView_SetExtendedListViewStyle(S.list, LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES | LVS_EX_DOUBLEBUFFER);
    int ci = 0;
    for (auto [t, w] : std::initializer_list<std::pair<const wchar_t*, int>>{{L"Nr", 36}, {L"Element", 150}, {L"X", 40}, {L"Y", 40}, {L"Br.", 40}, {L"Hö.", 40}, {L"Ebene", 52}}) {
        LVCOLUMNW c{};
        c.mask = LVCF_TEXT | LVCF_WIDTH;
        c.pszText = const_cast<wchar_t*>(t);
        c.cx = w;
        ListView_InsertColumn(S.list, ci++, &c);
    }
    const wchar_t* lab[] = {L"X", L"Y", L"Breite", L"Höhe"};
    HWND* ed[] = {&S.ex, &S.ey, &S.ew, &S.eh};
    for (int i = 0; i < 4; ++i) {
        S.labels[i] = make(L"STATIC", lab[i], SS_LEFT, 0);
        *ed[i] = make(L"EDIT", L"", WS_BORDER | ES_NUMBER | WS_TABSTOP, ID_X + i);
    }
    S.ondesk = make(L"BUTTON", L"Angezeigt", BS_AUTOCHECKBOX | WS_TABSTOP, ID_ONDESK);
    S.loc_cb = make(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_TABSTOP, ID_LOC);
    for (auto t : {L"Schreibtisch", L"Ordner 1", L"Ordner 2", L"Ordner 3"}) SendMessageW(S.loc_cb, CB_ADDSTRING, 0, LPARAM(t));
    S.preview_cb = make(L"BUTTON", L"Spielvorschau (Inhalte der Schubladen)", BS_AUTOCHECKBOX | WS_TABSTOP, ID_PREVIEW);
    S.apply = make(L"BUTTON", L"Übernehmen", BS_PUSHBUTTON | WS_TABSTOP, ID_APPLY);
    S.front = make(L"BUTTON", L"Nach vorn", BS_PUSHBUTTON | WS_TABSTOP, ID_FRONT);
    S.back = make(L"BUTTON", L"Nach hinten", BS_PUSHBUTTON | WS_TABSTOP, ID_BACK);
    const wchar_t* al[] = {L"Links bündig", L"Mitte (waagerecht)", L"Rechts bündig", L"Oben bündig", L"Mitte (senkrecht)", L"Unten bündig"};
    for (int i = 0; i < 6; ++i) S.al[i] = make(L"BUTTON", al[i], BS_PUSHBUTTON | WS_TABSTOP, ID_AL_L + i);
    S.dist_h = make(L"BUTTON", L"Gleiche Abstände waagerecht", BS_PUSHBUTTON | WS_TABSTOP, ID_DIST_H);
    S.dist_v = make(L"BUTTON", L"Gleiche Abstände senkrecht", BS_PUSHBUTTON | WS_TABSTOP, ID_DIST_V);
    S.mirror = make(L"BUTTON", L"Links/rechts spiegeln", BS_PUSHBUTTON | WS_TABSTOP, ID_MIRROR);
    S.info = make(L"STATIC", L"", SS_LEFT | SS_ENDELLIPSIS, ID_INFO);
    S.initialised = true;
    fill_sources();
    // open the first file by default (M3.MEN is the one the game loads)
    for (size_t i = 0; i < S.sources.size(); ++i)
        if (S.sources[i] == "M3.MEN") {
            SendMessageW(S.src, CB_SETCURSEL, int(i), 0);
            open_source(i);
        }
    refresh_all();
}

void desktop_show(bool on) {
    for (HWND h : {S.src, S.saveas, S.undo, S.redo, S.zoom_cb, S.snap_cb, S.guides_cb, S.grid_cb, S.preview_cb, S.loc_cb, S.canvas, S.list, S.ex, S.ey, S.ew, S.eh, S.ondesk, S.apply, S.front,
                   S.back, S.dist_h, S.dist_v, S.mirror, S.info})
        ShowWindow(h, on ? SW_SHOW : SW_HIDE);
    for (HWND h : S.al) ShowWindow(h, on ? SW_SHOW : SW_HIDE);
    for (HWND h : S.labels) ShowWindow(h, on ? SW_SHOW : SW_HIDE);
}

void desktop_layout(int x, int y, int w, int h) {
    (void)h;
    MoveWindow(S.src, x, y, 300, 300, TRUE);
    MoveWindow(S.saveas, x + 308, y - 1, 140, 26, TRUE);
    MoveWindow(S.undo, x + 456, y - 1, 100, 26, TRUE);
    MoveWindow(S.redo, x + 560, y - 1, 100, 26, TRUE);
    MoveWindow(S.zoom_cb, x + 670, y, 90, 200, TRUE);
    MoveWindow(S.snap_cb, x, y + 32, 150, 300, TRUE);
    MoveWindow(S.guides_cb, x + 160, y + 33, 110, 22, TRUE);
    MoveWindow(S.grid_cb, x + 275, y + 33, 130, 22, TRUE);
    MoveWindow(S.preview_cb, x + 415, y + 33, 300, 22, TRUE);
    int cw = kDeskWidth * S.zoom + 2, ch = kDeskHeight * S.zoom + 2, cy = y + 64;
    MoveWindow(S.canvas, x, cy, cw, ch, TRUE);
    int px = x + cw + 14, pw = std::max(260, w - cw - 14);
    MoveWindow(S.list, px, cy, pw, 250, TRUE);
    int py = cy + 258;
    int fw = std::max(40, (pw - 4 * 52) / 4);
    for (int i = 0; i < 4; ++i) {
        MoveWindow(S.labels[i], px + i * (pw / 4), py + 3, 50, 18, TRUE);
        HWND e = i == 0 ? S.ex : i == 1 ? S.ey : i == 2 ? S.ew : S.eh;
        MoveWindow(e, px + i * (pw / 4) + 52, py, std::min(fw, 48), 22, TRUE);
    }
    MoveWindow(S.ondesk, px, py + 28, 90, 22, TRUE);
    MoveWindow(S.loc_cb, px + 96, py + 27, 130, 200, TRUE);
    MoveWindow(S.apply, px + 236, py + 26, 100, 26, TRUE);
    MoveWindow(S.front, px, py + 58, 92, 26, TRUE);
    MoveWindow(S.back, px + 98, py + 58, 92, 26, TRUE);
    MoveWindow(S.info, px + 200, py + 62, std::max(60, pw - 200), 20, TRUE);
    int ay = py + 96, bw = std::max(100, (pw - 10) / 3);
    for (int i = 0; i < 6; ++i) MoveWindow(S.al[i], px + (i % 3) * (bw + 5), ay + (i / 3) * 30, bw, 26, TRUE);
    MoveWindow(S.dist_h, px, ay + 64, bw * 3 / 2 + 2, 26, TRUE);
    MoveWindow(S.dist_v, px + bw * 3 / 2 + 8, ay + 64, bw * 3 / 2 - 2, 26, TRUE);
    MoveWindow(S.mirror, px, ay + 96, bw * 3 / 2 + 2, 26, TRUE);
}

void desktop_reload() {
    if (!S.initialised) return;
    bool was_slot = S.doc->is_open() && S.doc->source().rfind("Savegame, Manager ", 0) == 0;
    int slot = was_slot ? S.doc->source().back() - '1' : -1;
    fill_sources();
    if (was_slot) {
        BmhSaveDoc* save = S.host.save ? S.host.save() : nullptr;
        if (save && slot >= 0 && slot < save->manager_count()) S.doc->open_slot(save, slot);
    }
    fill_sources();
    set_selection({}, 0);
    refresh_all();
}

bool desktop_command(int id, int code) {
    if (id < kDeskIdFirst || id > kDeskIdLast) return false;
    if (id == ID_SRC && code == CBN_SELCHANGE) {
        int sel = int(SendMessageW(S.src, CB_GETCURSEL, 0, 0));
        if (!confirm_discard()) {
            fill_sources();
            return true;
        }
        if (sel >= 0) open_source(size_t(sel));
    } else if (id == ID_SAVEAS) {
        wchar_t file[MAX_PATH] = L"";
        OPENFILENAMEW o{sizeof o};
        o.hwndOwner = S.host.main;
        o.lpstrFilter = L"Schreibtisch (*.MEN)\0*.MEN\0";
        o.lpstrFile = file;
        o.nMaxFile = MAX_PATH;
        std::wstring dir = S.host.folder.wstring();
        o.lpstrInitialDir = dir.c_str();
        o.lpstrDefExt = L"MEN";
        o.Flags = OFN_OVERWRITEPROMPT | OFN_NOCHANGEDIR;
        if (GetSaveFileNameW(&o)) {
            fs::path p = file;
            if (p.parent_path() != S.host.folder) {
                say("Die Datei muss im Spielordner liegen, damit das Spiel sie findet");
            } else {
                S.doc->save_as(p.filename().string());
                say(S.doc->status());
                fill_sources();
                changed();
            }
        }
    } else if (id == ID_UNDO) {
        do_edit(S.doc->undo());
    } else if (id == ID_REDO) {
        do_edit(S.doc->redo());
    } else if (id == ID_ZOOM && code == CBN_SELCHANGE) {
        S.zoom = int(SendMessageW(S.zoom_cb, CB_GETCURSEL, 0, 0)) + 1;
        HWND parent = S.host.main;
        SendMessageW(parent, WM_SIZE, 0, 0);  // re-layout with the new canvas size
        refresh_all();
    } else if (id == ID_SNAP && code == CBN_SELCHANGE) {
        S.snap = kSnapValues[size_t(std::max<LRESULT>(0, SendMessageW(S.snap_cb, CB_GETCURSEL, 0, 0)))];
        InvalidateRect(S.canvas, nullptr, FALSE);
    } else if (id == ID_GUIDES) {
        S.guides_on = SendMessageW(S.guides_cb, BM_GETCHECK, 0, 0) == BST_CHECKED;
        InvalidateRect(S.canvas, nullptr, FALSE);
    } else if (id == ID_PREVIEW) {
        S.preview_on = SendMessageW(S.preview_cb, BM_GETCHECK, 0, 0) == BST_CHECKED;
        if (S.preview_on && !(S.preview && S.preview->ok())) {
            S.preview_on = false;
            SendMessageW(S.preview_cb, BM_SETCHECK, BST_UNCHECKED, 0);
            say("Spielvorschau nicht möglich: " + (S.preview ? S.preview->error() : std::string("keine Spieldaten")));
        }
        InvalidateRect(S.canvas, nullptr, FALSE);
    } else if (id == ID_LOC && code == CBN_SELCHANGE && S.primary >= 1) {
        do_edit(S.doc->set_location(S.primary, int(SendMessageW(S.loc_cb, CB_GETCURSEL, 0, 0)) - 1));
        fill_props();
    } else if (id == ID_GRID) {
        S.grid_on = SendMessageW(S.grid_cb, BM_GETCHECK, 0, 0) == BST_CHECKED;
        InvalidateRect(S.canvas, nullptr, FALSE);
    } else if (id == ID_APPLY && S.primary >= 1) {
        bool a = S.doc->set_pos(S.primary, get_int(S.ex), get_int(S.ey));
        bool b = S.doc->layout().item(S.primary).is_icon() ? false : S.doc->set_size(S.primary, get_int(S.ew), get_int(S.eh));
        do_edit(a || b);
        fill_props();
    } else if (id == ID_ONDESK && S.primary >= 1) {
        bool on = SendMessageW(S.ondesk, BM_GETCHECK, 0, 0) == BST_CHECKED;
        bool ok = S.doc->set_on_desk(S.primary, on);
        if (!ok) say(on ? "Dieses Element hat keine Größe und kann nicht auf den Schreibtisch" : "Das Element liegt nicht auf dem Schreibtisch");
        do_edit(ok);
        fill_props();
    } else if (id == ID_FRONT && S.primary >= 1) {
        do_edit(S.doc->bring_to_front(S.primary));
    } else if (id == ID_BACK && S.primary >= 1) {
        do_edit(S.doc->send_to_back(S.primary));
    } else if (id >= ID_AL_L && id <= ID_AL_B) {
        static const Align modes[] = {Align::Left, Align::CenterH, Align::Right, Align::Top, Align::CenterV, Align::Bottom};
        if (S.sel.size() < 2) say("Zum Ausrichten mindestens zwei Elemente auswählen (Umschalt-Klick oder Rahmen aufziehen)");
        else do_edit(S.doc->align(S.sel, modes[id - ID_AL_L]));
    } else if (id == ID_DIST_H || id == ID_DIST_V) {
        if (S.sel.size() < 3) say("Zum Verteilen mindestens drei Elemente auswählen");
        else do_edit(S.doc->distribute(S.sel, id == ID_DIST_H ? Distribute::Horizontal : Distribute::Vertical));
    } else if (id == ID_MIRROR) {
        std::vector<int> items = S.sel.empty() ? S.doc->layout().order() : S.sel;
        do_edit(S.doc->mirror(items));
    }
    return true;
}

bool desktop_notify(NMHDR* nm, LPARAM l, LRESULT& result) {
    result = 0;
    if (nm->hwndFrom != S.list) return false;
    if (nm->code == LVN_GETDISPINFOW) {
        auto* di = reinterpret_cast<NMLVDISPINFOW*>(l);
        if ((di->item.mask & LVIF_TEXT) && S.doc->is_open()) {
            int idx = di->item.iItem + 1;
            DeskItem d = S.doc->layout().item(idx);
            std::wstring s;
            switch (di->item.iSubItem) {
            case 0: s = std::to_wstring(idx); break;
            case 1: s = widen(DeskLayout::kind_name(d.kind)) + (d.on_desk ? L"" : L"  (nicht auf dem Schreibtisch)"); break;
            case 2: s = std::to_wstring(d.x); break;
            case 3: s = std::to_wstring(d.y); break;
            case 4: s = std::to_wstring(d.w); break;
            case 5: s = std::to_wstring(d.h); break;
            case 6: {
                auto o = S.doc->layout().order();
                auto it = std::find(o.begin(), o.end(), idx);
                s = it == o.end() ? L"-" : std::to_wstring(it - o.begin() + 1);
                break;
            }
            }
            S.buf = s;
            di->item.pszText = S.buf.data();
        }
        return true;
    }
    if (nm->code == LVN_ITEMCHANGED) {
        auto* lv = reinterpret_cast<NMLISTVIEW*>(l);
        if ((lv->uChanged & LVIF_STATE) && (lv->uNewState & LVIS_SELECTED) && S.doc->is_open()) {
            int idx = lv->iItem + 1;
            if (S.sel.size() != 1 || S.sel[0] != idx) {
                S.sel = {idx};
                S.primary = idx;
                fill_props();
                InvalidateRect(S.canvas, nullptr, FALSE);
            }
        }
        return true;
    }
    return false;
}

bool desktop_dirty() { return S.initialised && S.doc->dirty(); }

bool desktop_save(std::string& message) {
    if (!S.initialised || !S.doc->dirty()) return true;
    bool ok = S.doc->save();
    message += S.doc->status() + "  ";
    refresh_all();
    return ok;
}

void desktop_revert() {
    if (!S.initialised) return;
    S.doc->revert();
    set_selection({}, 0);
    refresh_all();
}

} // namespace eddi::ui
