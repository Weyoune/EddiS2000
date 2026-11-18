// SPDX-License-Identifier: GPL-3.0-only
#define NOMINMAX
#include "editor/eddi_bm98.hpp"

#include <commctrl.h>
#include <commdlg.h>
#include <uxtheme.h>
#include <windowsx.h>

#include <algorithm>
#include <memory>
#include <string>
#include <vector>

#include "editor/bm98_db_doc.hpp"
#include "editor/bm98_gfx_doc.hpp"
#include "editor/eddi_texts.hpp"
#include "editor/wic_util.hpp"

#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "uxtheme.lib")
#pragma comment(lib, "comdlg32.lib")
#pragma comment(lib, "ole32.lib")

namespace fs = std::filesystem;

namespace eddi::ui {
namespace {

enum {
    IDC_TAB = 4000, IDC_STATUS,
    N_TABLE = 4010, N_LIST, N_EDIT, N_APPLY, N_LABEL,
    P_FILTER = 4020, P_LIST, P_NAME, P_POS, P_APPLY, P_LABEL1, P_LABEL2,
    G_LIST = 4030, G_CANVAS, G_ZOOM, G_PEN, G_FILL, G_PICK, G_COLOR, G_UNDO, G_REDO, G_EXPORT, G_IMPORT, G_RESET, G_INFO, G_SWATCH,
    IDM_SAVE = 4100, IDM_EXIT,
};

std::wstring widen(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
    std::wstring w(size_t(n), 0);
    MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), n);
    return w;
}
std::string narrow(const std::wstring& w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(size_t(n), 0);
    WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}
std::wstring get_text(HWND e) {
    int n = GetWindowTextLengthW(e);
    std::wstring s(size_t(n) + 1, 0);
    GetWindowTextW(e, s.data(), n + 1);
    s.resize(size_t(n));
    return s;
}

const wchar_t* kPos[] = {L"Torwart", L"Abwehr", L"Mittelfeld", L"Sturm"};

struct State {
    HINSTANCE inst{};
    HWND main{}, tab{}, status{};
    HFONT font{};
    std::filesystem::path folder;
    bool bm97 = false;
    std::unique_ptr<Bm98DbDoc> db;
    std::unique_ptr<Bm98GfxDoc> gfx;
    bool db_ok = false, gfx_ok = false;
    // names page
    HWND n_table{}, n_list{}, n_edit{}, n_apply{}, n_label{};
    long n_sel = -1;
    // players page
    HWND p_filter{}, p_list{}, p_name{}, p_pos{}, p_apply{}, p_labels[2]{};
    std::vector<size_t> p_shown;
    long p_sel = -1;
    // pictures page
    HWND g_list{}, g_canvas{}, g_zoom{}, g_pen{}, g_fill{}, g_pick{}, g_color{}, g_undo{}, g_redo{}, g_export{}, g_import{}, g_reset{}, g_info{}, g_swatch{};
    long g_sel = -1;
    int zoom = 1, ox = 0, oy = 0, tool = 0;
    uint32_t color = 0xFF0000;
    bool drawing = false;
    int last_x = 0, last_y = 0;
    std::wstring buf;
};
State S;

void set_status(const std::string& s) { SetWindowTextW(S.status, widen(s).c_str()); }

bool any_dirty() { return (S.db_ok && S.db->dirty()) || (S.gfx_ok && S.gfx->dirty()) || texts_dirty(); }

void update_title() {
    std::wstring t = std::wstring(L"EddiS2000 - ") + (S.bm97 ? L"Bundesliga Manager 97" : L"Bundesliga Manager 98");
    if (any_dirty()) t += L" *";
    SetWindowTextW(S.main, t.c_str());
}

HWND make(const wchar_t* cls, const wchar_t* text, DWORD style, int id) {
    HWND h = CreateWindowExW(0, cls, text, WS_CHILD | style, 0, 0, 10, 10, S.main, HMENU(INT_PTR(id)), S.inst, nullptr);
    SendMessageW(h, WM_SETFONT, WPARAM(S.font), TRUE);
    return h;
}

HWND make_list(int id, std::initializer_list<std::pair<const wchar_t*, int>> cols) {
    HWND lv = make(WC_LISTVIEWW, L"", LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS | LVS_OWNERDATA | WS_BORDER | WS_TABSTOP, id);
    ListView_SetExtendedListViewStyle(lv, LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES | LVS_EX_DOUBLEBUFFER);
    SetWindowTheme(lv, L"Explorer", nullptr);
    int i = 0;
    for (auto& [t, w] : cols) {
        LVCOLUMNW c{};
        c.mask = LVCF_TEXT | LVCF_WIDTH;
        c.pszText = const_cast<wchar_t*>(t);
        c.cx = w;
        ListView_InsertColumn(lv, i++, &c);
    }
    return lv;
}

// ---- names page ----------------------------------------------------------------------------------------------

size_t names_pool() {
    static const size_t pools[] = {0, 2, 3, 4};
    int s = int(SendMessageW(S.n_table, CB_GETCURSEL, 0, 0));
    return pools[size_t(std::clamp(s, 0, 3))];
}

void rebuild_names() {
    S.n_sel = -1;
    ListView_SetItemCountEx(S.n_list, S.db_ok ? int(Bm98DbDoc::name_count(names_pool())) : 0, 0);
    InvalidateRect(S.n_list, nullptr, TRUE);
    SetWindowTextW(S.n_edit, L"");
    EnableWindow(S.n_edit, false);
    EnableWindow(S.n_apply, false);
}

void apply_name() {
    if (S.n_sel < 0 || !S.db_ok) return;
    bool ok = S.db->set_name(names_pool(), size_t(S.n_sel), narrow(get_text(S.n_edit)));
    set_status(ok ? "Name übernommen" : S.db->status());
    ListView_RedrawItems(S.n_list, int(S.n_sel), int(S.n_sel));
    update_title();
}

// ---- players page --------------------------------------------------------------------------------------------

void rebuild_players() {
    S.p_shown.clear();
    S.p_sel = -1;
    if (S.db_ok) {
        int f = int(SendMessageW(S.p_filter, CB_GETCURSEL, 0, 0));  // 0 all, 1 without club, 2.. club f-2
        for (size_t i = 0; i < bm98::kPlayers; ++i) {
            int c = S.db->club_of(i);
            if (f <= 0 || (f == 1 && c < 0) || (f >= 2 && c == f - 2)) S.p_shown.push_back(i);
        }
    }
    ListView_SetItemCountEx(S.p_list, int(S.p_shown.size()), 0);
    InvalidateRect(S.p_list, nullptr, TRUE);
    for (HWND h : {S.p_name, S.p_pos, S.p_apply}) EnableWindow(h, false);
}

void fill_player_edit() {
    bool ok = S.db_ok && S.p_sel >= 0 && size_t(S.p_sel) < S.p_shown.size();
    for (HWND h : {S.p_name, S.p_pos, S.p_apply}) EnableWindow(h, ok);
    if (!ok) return;
    size_t id = S.p_shown[size_t(S.p_sel)];
    SetWindowTextW(S.p_name, widen(S.db->name(1, id)).c_str());
    SendMessageW(S.p_pos, CB_SETCURSEL, WPARAM(S.db->position(id)), 0);
}

void apply_player() {
    if (S.p_sel < 0 || !S.db_ok) return;
    size_t id = S.p_shown[size_t(S.p_sel)];
    bool ok = S.db->set_name(1, id, narrow(get_text(S.p_name))) && S.db->set_position(id, int(SendMessageW(S.p_pos, CB_GETCURSEL, 0, 0)));
    set_status(ok ? "Spieler übernommen" : S.db->status());
    ListView_RedrawItems(S.p_list, int(S.p_sel), int(S.p_sel));
    update_title();
}

// ---- pictures page -------------------------------------------------------------------------------------------

void update_scroll() {
    if (!S.g_canvas) return;
    RECT rc;
    GetClientRect(S.g_canvas, &rc);
    int cw = 0, ch = 0;
    if (S.gfx_ok && S.g_sel >= 0) cw = S.gfx->width(size_t(S.g_sel)) * S.zoom, ch = S.gfx->height(size_t(S.g_sel)) * S.zoom;
    SCROLLINFO si{sizeof si, SIF_RANGE | SIF_PAGE | SIF_POS};
    S.ox = std::clamp(S.ox, 0, std::max(0, cw - int(rc.right)));
    S.oy = std::clamp(S.oy, 0, std::max(0, ch - int(rc.bottom)));
    si.nMin = 0;
    si.nMax = std::max(0, cw - 1);
    si.nPage = UINT(rc.right);
    si.nPos = S.ox;
    SetScrollInfo(S.g_canvas, SB_HORZ, &si, TRUE);
    si.nMax = std::max(0, ch - 1);
    si.nPage = UINT(rc.bottom);
    si.nPos = S.oy;
    SetScrollInfo(S.g_canvas, SB_VERT, &si, TRUE);
}

void refresh_gfx() {
    update_scroll();
    InvalidateRect(S.g_canvas, nullptr, FALSE);
    EnableWindow(S.g_undo, S.gfx_ok && S.gfx->can_undo());
    EnableWindow(S.g_redo, S.gfx_ok && S.gfx->can_redo());
    bool sel = S.gfx_ok && S.g_sel >= 0;
    for (HWND h : {S.g_export, S.g_import, S.g_reset}) EnableWindow(h, sel);
    InvalidateRect(S.g_swatch, nullptr, TRUE);
    std::wstring t = !S.gfx_ok ? L"GRAFIK\\GFX.BIN nicht verfügbar" : sel ? widen("Bild " + std::to_string(S.g_sel) + ": " + std::to_string(S.gfx->width(size_t(S.g_sel))) + " x " + std::to_string(S.gfx->height(size_t(S.g_sel))) + " Pixel, RGB565 (ohne Palette)" + (S.gfx->changed(size_t(S.g_sel)) ? ", geändert" : "")) : L"Links ein Bild wählen";
    SetWindowTextW(S.g_info, t.c_str());
}

void paint_canvas(HWND h) {
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(h, &ps);
    RECT rc;
    GetClientRect(h, &rc);
    int W = std::max<int>(1, rc.right), H = std::max<int>(1, rc.bottom);
    std::vector<uint32_t> px(size_t(W) * size_t(H), 0x00404048);
    if (S.gfx_ok && S.g_sel >= 0) {
        size_t i = size_t(S.g_sel);
        int iw = S.gfx->width(i), ih = S.gfx->height(i);
        for (int y = 0; y < H; ++y) {
            int iy = (y + S.oy) / S.zoom;
            if (iy >= ih) break;
            for (int x = 0; x < W; ++x) {
                int ix = (x + S.ox) / S.zoom;
                if (ix >= iw) break;
                px[size_t(y) * size_t(W) + size_t(x)] = S.gfx->pixel(i, ix, iy);
            }
        }
    }
    BITMAPINFO bi{};
    bi.bmiHeader = {sizeof(BITMAPINFOHEADER), W, -H, 1, 32, BI_RGB};
    StretchDIBits(dc, 0, 0, W, H, 0, 0, W, H, px.data(), &bi, DIB_RGB_COLORS, SRCCOPY);
    EndPaint(h, &ps);
}

void draw_line(size_t i, int x0, int y0, int x1, int y1) {
    int dx = std::abs(x1 - x0), dy = -std::abs(y1 - y0), sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1, err = dx + dy;
    for (;;) {
        S.gfx->put(i, x0, y0, S.color);
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

LRESULT CALLBACK canvas_proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_PAINT: paint_canvas(h); return 0;
    case WM_ERASEBKGND: return 1;
    case WM_SIZE: update_scroll(); return 0;
    case WM_HSCROLL:
    case WM_VSCROLL: {
        SCROLLINFO si{sizeof si, SIF_ALL};
        int bar = m == WM_HSCROLL ? SB_HORZ : SB_VERT;
        GetScrollInfo(h, bar, &si);
        int pos = si.nPos;
        switch (LOWORD(w)) {
        case SB_LINELEFT: pos -= 32; break;
        case SB_LINERIGHT: pos += 32; break;
        case SB_PAGELEFT: pos -= int(si.nPage); break;
        case SB_PAGERIGHT: pos += int(si.nPage); break;
        case SB_THUMBTRACK: pos = si.nTrackPos; break;
        }
        (bar == SB_HORZ ? S.ox : S.oy) = std::max(0, pos);
        update_scroll();
        InvalidateRect(h, nullptr, FALSE);
        return 0;
    }
    case WM_MOUSEWHEEL:
        S.oy -= GET_WHEEL_DELTA_WPARAM(w) / 2;
        update_scroll();
        InvalidateRect(h, nullptr, FALSE);
        return 0;
    case WM_LBUTTONDOWN:
    case WM_RBUTTONDOWN: {
        if (!S.gfx_ok || S.g_sel < 0) return 0;
        SetFocus(h);
        size_t i = size_t(S.g_sel);
        int x = (GET_X_LPARAM(l) + S.ox) / S.zoom, y = (GET_Y_LPARAM(l) + S.oy) / S.zoom;
        if (x < 0 || y < 0 || x >= S.gfx->width(i) || y >= S.gfx->height(i)) return 0;
        if (m == WM_RBUTTONDOWN || S.tool == 2) {  // pick the colour
            S.color = S.gfx->pixel(i, x, y);
            InvalidateRect(S.g_swatch, nullptr, TRUE);
            return 0;
        }
        S.gfx->begin_stroke(i);
        if (S.tool == 1) {
            S.gfx->flood(i, x, y, S.color);
        } else {
            S.drawing = true;
            S.last_x = x;
            S.last_y = y;
            SetCapture(h);
            S.gfx->put(i, x, y, S.color);
        }
        refresh_gfx();
        update_title();
        return 0;
    }
    case WM_MOUSEMOVE:
        if (S.drawing && (w & MK_LBUTTON)) {
            int x = (GET_X_LPARAM(l) + S.ox) / S.zoom, y = (GET_Y_LPARAM(l) + S.oy) / S.zoom;
            x = std::clamp(x, 0, S.gfx->width(size_t(S.g_sel)) - 1);
            y = std::clamp(y, 0, S.gfx->height(size_t(S.g_sel)) - 1);
            if (x != S.last_x || y != S.last_y) {
                draw_line(size_t(S.g_sel), S.last_x, S.last_y, x, y);
                S.last_x = x;
                S.last_y = y;
                InvalidateRect(h, nullptr, FALSE);
            }
        }
        return 0;
    case WM_LBUTTONUP:
        if (S.drawing) {
            S.drawing = false;
            ReleaseCapture();
            refresh_gfx();
            update_title();
        }
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

LRESULT CALLBACK swatch_proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_PAINT) {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        RECT rc;
        GetClientRect(h, &rc);
        HBRUSH b = CreateSolidBrush(RGB((S.color >> 16) & 255, (S.color >> 8) & 255, S.color & 255));
        FillRect(dc, &rc, b);
        DeleteObject(b);
        EndPaint(h, &ps);
        return 0;
    }
    if (m == WM_ERASEBKGND) return 1;
    return DefWindowProcW(h, m, w, l);
}

std::wstring file_dialog(bool save, const wchar_t* filter, const wchar_t* defext, const std::wstring& name) {
    wchar_t file[MAX_PATH];
    wcsncpy_s(file, name.c_str(), _TRUNCATE);
    OPENFILENAMEW o{sizeof o};
    o.hwndOwner = S.main;
    o.lpstrFilter = filter;
    o.lpstrFile = file;
    o.nMaxFile = MAX_PATH;
    o.lpstrDefExt = defext;
    o.Flags = OFN_NOCHANGEDIR | (save ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST);
    return (save ? GetSaveFileNameW(&o) : GetOpenFileNameW(&o)) ? std::wstring(file) : std::wstring();
}

// ---- layout and commands -------------------------------------------------------------------------------------

void show_page(int page) {
    auto vis = [](std::initializer_list<HWND> v, bool on) {
        for (HWND h : v) ShowWindow(h, on ? SW_SHOW : SW_HIDE);
    };
    vis({S.n_table, S.n_list, S.n_edit, S.n_apply, S.n_label}, page == 0);
    vis({S.p_filter, S.p_list, S.p_name, S.p_pos, S.p_apply, S.p_labels[0], S.p_labels[1]}, page == 1);
    texts_show(page == 2);
    vis({S.g_list, S.g_canvas, S.g_zoom, S.g_pen, S.g_fill, S.g_pick, S.g_color, S.g_undo, S.g_redo, S.g_export, S.g_import, S.g_reset, S.g_info, S.g_swatch}, page == 3);
}

void layout() {
    RECT rc;
    GetClientRect(S.main, &rc);
    int W = rc.right, H = rc.bottom, sh = 22, top = 30;
    MoveWindow(S.status, 0, H - sh, W, sh, TRUE);
    MoveWindow(S.tab, 0, 0, W, 26, TRUE);
    int page = TabCtrl_GetCurSel(S.tab);
    show_page(page);
    int ah = H - sh - top - 4;
    if (page == 0) {
        MoveWindow(S.n_table, 4, top, 260, 200, TRUE);
        MoveWindow(S.n_list, 4, top + 30, W - 8, std::max(100, ah - 30 - 40), TRUE);
        int y = top + ah - 34;
        MoveWindow(S.n_label, 8, y + 3, 50, 18, TRUE);
        MoveWindow(S.n_edit, 60, y, 320, 22, TRUE);
        MoveWindow(S.n_apply, 392, y - 2, 110, 26, TRUE);
    } else if (page == 1) {
        MoveWindow(S.p_filter, 4, top, 300, 300, TRUE);
        MoveWindow(S.p_list, 4, top + 30, W - 8, std::max(100, ah - 30 - 40), TRUE);
        int y = top + ah - 34;
        MoveWindow(S.p_labels[0], 8, y + 3, 50, 18, TRUE);
        MoveWindow(S.p_name, 60, y, 240, 22, TRUE);
        MoveWindow(S.p_labels[1], 316, y + 3, 60, 18, TRUE);
        MoveWindow(S.p_pos, 380, y, 130, 200, TRUE);
        MoveWindow(S.p_apply, 524, y - 2, 110, 26, TRUE);
    } else if (page == 2) {
        texts_layout(4, top, W - 8, ah);
    } else {
        MoveWindow(S.g_list, 4, top, 210, ah, TRUE);
        int cx = 222, rw = W - cx - 4;
        MoveWindow(S.g_pen, cx, top, 70, 26, TRUE);
        MoveWindow(S.g_fill, cx + 74, top, 70, 26, TRUE);
        MoveWindow(S.g_pick, cx + 148, top, 80, 26, TRUE);
        MoveWindow(S.g_color, cx + 240, top, 120, 26, TRUE);
        MoveWindow(S.g_swatch, cx + 364, top + 1, 40, 24, TRUE);
        MoveWindow(S.g_undo, cx + 420, top, 100, 26, TRUE);
        MoveWindow(S.g_redo, cx + 524, top, 100, 26, TRUE);
        MoveWindow(S.g_zoom, cx, top + 32, 90, 200, TRUE);
        MoveWindow(S.g_export, cx + 98, top + 31, 170, 26, TRUE);
        MoveWindow(S.g_import, cx + 274, top + 31, 170, 26, TRUE);
        MoveWindow(S.g_reset, cx + 450, top + 31, 110, 26, TRUE);
        MoveWindow(S.g_info, cx, top + 62, rw, 20, TRUE);
        MoveWindow(S.g_canvas, cx, top + 86, rw, std::max(100, ah - 86), TRUE);
        update_scroll();
    }
}

bool save_all() {
    std::string msg;
    bool ok = true;
    if (S.db_ok && S.db->dirty()) {
        ok = S.db->save() && ok;
        msg += S.db->status() + "  ";
    }
    if (texts_dirty()) ok = texts_save(msg) && ok;
    if (S.gfx_ok && S.gfx->dirty()) {
        set_status("GFX.BIN wird gespeichert ...");
        ok = S.gfx->save() && ok;
        msg += S.gfx->status();
    }
    set_status(msg.empty() ? "Nichts zu speichern" : msg);
    update_title();
    if (!ok) MessageBoxW(S.main, widen(msg).c_str(), L"EddiS2000", MB_OK | MB_ICONERROR);
    return ok;
}

bool confirm_close() {
    if (!any_dirty()) return true;
    int r = MessageBoxW(S.main, L"Es gibt ungespeicherte Änderungen. Speichern?", L"EddiS2000", MB_YESNOCANCEL | MB_ICONQUESTION);
    if (r == IDCANCEL) return false;
    if (r == IDYES) return save_all();
    return true;
}

LRESULT wndproc_impl(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_SIZE: if (S.tab) layout(); return 0;
    case WM_COMMAND: {
        int id = LOWORD(w), code = HIWORD(w);
        if (texts_command(id, code)) return 0;
        if (id == IDM_SAVE) save_all();
        else if (id == IDM_EXIT) SendMessageW(h, WM_CLOSE, 0, 0);
        else if (id == N_TABLE && code == CBN_SELCHANGE) rebuild_names();
        else if (id == N_APPLY) apply_name();
        else if (id == P_FILTER && code == CBN_SELCHANGE) rebuild_players();
        else if (id == P_APPLY) apply_player();
        else if (id == G_ZOOM && code == CBN_SELCHANGE) {
            S.zoom = int(SendMessageW(S.g_zoom, CB_GETCURSEL, 0, 0)) + 1;
            refresh_gfx();
        } else if (id >= G_PEN && id <= G_PICK) {
            S.tool = id - G_PEN;
        } else if (id == G_COLOR) {
            static COLORREF custom[16];
            CHOOSECOLORW cc{sizeof cc};
            cc.hwndOwner = h;
            cc.rgbResult = RGB((S.color >> 16) & 255, (S.color >> 8) & 255, S.color & 255);
            cc.lpCustColors = custom;
            cc.Flags = CC_FULLOPEN | CC_RGBINIT;
            if (ChooseColorW(&cc)) {
                S.color = uint32_t(GetRValue(cc.rgbResult)) << 16 | uint32_t(GetGValue(cc.rgbResult)) << 8 | GetBValue(cc.rgbResult);
                InvalidateRect(S.g_swatch, nullptr, TRUE);
            }
        } else if (id == G_UNDO || id == G_REDO) {
            if (id == G_UNDO) S.gfx->undo();
            else S.gfx->redo();
            refresh_gfx();
            update_title();
        } else if (id == G_RESET && S.g_sel >= 0) {
            S.gfx->reset(size_t(S.g_sel));
            refresh_gfx();
            update_title();
        } else if (id == G_EXPORT && S.g_sel >= 0) {
            std::wstring p = file_dialog(true, L"PNG-Bild (*.png)\0*.png\0", L"png", L"bild_" + std::to_wstring(S.g_sel) + L".png");
            if (!p.empty()) set_status(wic_save_png(p, S.gfx->export_bgra(size_t(S.g_sel)), S.gfx->width(size_t(S.g_sel)), S.gfx->height(size_t(S.g_sel))) ? "Bild gespeichert" : "Das Bild konnte nicht gespeichert werden");
        } else if (id == G_IMPORT && S.g_sel >= 0) {
            std::wstring p = file_dialog(false, L"Bilder (*.png;*.bmp;*.gif;*.jpg)\0*.png;*.bmp;*.gif;*.jpg;*.jpeg\0", L"png", L"");
            if (!p.empty()) {
                std::vector<uint8_t> px;
                int iw = 0, ih = 0;
                if (!wic_load_image(p, px, iw, ih)) set_status("Die Bilddatei konnte nicht gelesen werden");
                else {
                    bool ok = S.gfx->import_bgra(size_t(S.g_sel), px.data(), iw, ih);
                    set_status(ok ? "Bild ersetzt (auf die Größe des Originals angepasst)" : S.gfx->status());
                    refresh_gfx();
                    update_title();
                }
            }
        }
        return 0;
    }
    case WM_NOTIFY: {
        auto* nm = reinterpret_cast<NMHDR*>(l);
        { LRESULT res = 0; if (texts_notify(nm, l, res)) return res; }
        if (nm->idFrom == IDC_TAB && nm->code == TCN_SELCHANGE) {
            layout();
            int page = TabCtrl_GetCurSel(S.tab);
            if (page == 0) rebuild_names();
            if (page == 1) rebuild_players();
            return 0;
        }
        if (nm->code == LVN_GETDISPINFOW) {
            auto* di = reinterpret_cast<NMLVDISPINFOW*>(l);
            if (di->item.mask & LVIF_TEXT) {
                size_t r = size_t(di->item.iItem);
                int c = di->item.iSubItem;
                std::wstring t;
                if (nm->hwndFrom == S.n_list && S.db_ok) {
                    if (c == 0) t = std::to_wstring(r);
                    else t = widen(S.db->name(names_pool(), r));
                } else if (nm->hwndFrom == S.p_list && S.db_ok && r < S.p_shown.size()) {
                    size_t id = S.p_shown[r];
                    if (c == 0) t = std::to_wstring(id);
                    else if (c == 1) t = widen(S.db->name(1, id));
                    else if (c == 2) t = kPos[S.db->position(id)];
                    else {
                        int club = S.db->club_of(id);
                        t = club < 0 ? L"-" : widen(S.db->name(0, size_t(club)));
                    }
                } else if (nm->hwndFrom == S.g_list && S.gfx_ok && r < S.gfx->count()) {
                    if (c == 0) t = std::to_wstring(r) + (S.gfx->changed(r) ? L" *" : L"");
                    else t = std::to_wstring(S.gfx->width(r)) + L" x " + std::to_wstring(S.gfx->height(r));
                }
                S.buf = t;
                di->item.pszText = S.buf.data();
            }
            return 0;
        }
        if (nm->code == LVN_ITEMCHANGED) {
            auto* lv = reinterpret_cast<NMLISTVIEW*>(l);
            if ((lv->uChanged & LVIF_STATE) && (lv->uNewState & LVIS_SELECTED)) {
                if (nm->hwndFrom == S.n_list && S.db_ok) {
                    S.n_sel = lv->iItem;
                    SetWindowTextW(S.n_edit, widen(S.db->name(names_pool(), size_t(S.n_sel))).c_str());
                    EnableWindow(S.n_edit, true);
                    EnableWindow(S.n_apply, true);
                } else if (nm->hwndFrom == S.p_list) {
                    S.p_sel = lv->iItem;
                    fill_player_edit();
                } else if (nm->hwndFrom == S.g_list) {
                    S.g_sel = lv->iItem;
                    S.ox = S.oy = 0;
                    refresh_gfx();
                }
            }
        }
        return 0;
    }
    case WM_CLOSE:
        if (!confirm_close()) return 0;
        DestroyWindow(h);
        return 0;
    case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

LRESULT CALLBACK wndproc(HWND h, UINT m, WPARAM w, LPARAM l) {
    try {
        return wndproc_impl(h, m, w, l);
    } catch (const std::exception& e) {
        if (S.status) set_status(std::string("Fehler: ") + e.what());
        return 0;
    }
}

} // namespace

int bm98_run(HINSTANCE inst, const fs::path& folder, bool is_bm97, int show_cmd) {
    S.inst = inst;
    S.folder = folder;
    S.bm97 = is_bm97;
    CoInitialize(nullptr);
    INITCOMMONCONTROLSEX icc{sizeof icc, ICC_TAB_CLASSES | ICC_LISTVIEW_CLASSES | ICC_BAR_CLASSES};
    InitCommonControlsEx(&icc);

    S.db = std::make_unique<Bm98DbDoc>(folder);
    S.db_ok = S.db->load();
    S.gfx = std::make_unique<Bm98GfxDoc>(folder);
    {
        std::error_code ec;
        S.gfx_ok = fs::is_regular_file(folder / "GRAFIK" / "GFX.BIN", ec) && S.gfx->load();
    }

    WNDCLASSEXW wc{sizeof wc};
    wc.hInstance = inst;
    wc.lpfnWndProc = wndproc;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    wc.lpszClassName = L"EddiBm98Main";
    RegisterClassExW(&wc);
    wc.lpfnWndProc = canvas_proc;
    wc.hCursor = LoadCursor(nullptr, IDC_CROSS);
    wc.lpszClassName = L"EddiBm98Canvas";
    RegisterClassExW(&wc);
    wc.lpfnWndProc = swatch_proc;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.lpszClassName = L"EddiBm98Swatch";
    RegisterClassExW(&wc);

    HMENU bar = CreateMenu(), file = CreatePopupMenu();
    AppendMenuW(file, MF_STRING, IDM_SAVE, L"&Speichern\tCtrl+S");
    AppendMenuW(file, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(file, MF_STRING, IDM_EXIT, L"&Beenden");
    AppendMenuW(bar, MF_POPUP, UINT_PTR(file), L"&Datei");

    S.main = CreateWindowExW(0, L"EddiBm98Main", L"EddiS2000", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, CW_USEDEFAULT, CW_USEDEFAULT, 1150, 780, nullptr, bar, inst, nullptr);
    S.font = CreateFontW(-15, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
    S.tab = CreateWindowExW(0, WC_TABCONTROLW, L"", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS, 0, 0, 10, 10, S.main, HMENU(INT_PTR(IDC_TAB)), inst, nullptr);
    SendMessageW(S.tab, WM_SETFONT, WPARAM(S.font), TRUE);
    int n = 0;
    for (const wchar_t* t : {L"Namen", L"Spieler", L"Texte", L"Bilder"}) {
        TCITEMW it{};
        it.mask = TCIF_TEXT;
        it.pszText = const_cast<wchar_t*>(t);
        TabCtrl_InsertItem(S.tab, n++, &it);
    }
    S.status = CreateWindowExW(0, STATUSCLASSNAMEW, L"", WS_CHILD | WS_VISIBLE, 0, 0, 0, 0, S.main, HMENU(INT_PTR(IDC_STATUS)), inst, nullptr);

    // names
    S.n_table = make(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, N_TABLE);
    for (const wchar_t* t : {L"Vereine", L"Schiedsrichter", L"Stadien", L"Städte (Zusatznamen)"}) SendMessageW(S.n_table, CB_ADDSTRING, 0, LPARAM(t));
    SendMessageW(S.n_table, CB_SETCURSEL, 0, 0);
    S.n_list = make_list(N_LIST, {{L"Nr", 60}, {L"Name", 500}});
    S.n_label = make(L"STATIC", L"Name", SS_LEFT, N_LABEL);
    S.n_edit = make(L"EDIT", L"", WS_BORDER | ES_AUTOHSCROLL | WS_TABSTOP, N_EDIT);
    S.n_apply = make(L"BUTTON", L"Übernehmen", BS_PUSHBUTTON | WS_TABSTOP, N_APPLY);
    // players
    S.p_filter = make(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, P_FILTER);
    SendMessageW(S.p_filter, CB_ADDSTRING, 0, LPARAM(L"Alle Spieler"));
    SendMessageW(S.p_filter, CB_ADDSTRING, 0, LPARAM(L"Ohne Verein"));
    if (S.db_ok)
        for (size_t c = 0; c < 138; ++c) SendMessageW(S.p_filter, CB_ADDSTRING, 0, LPARAM(widen(S.db->name(0, c)).c_str()));
    SendMessageW(S.p_filter, CB_SETCURSEL, 0, 0);
    S.p_list = make_list(P_LIST, {{L"Nr", 60}, {L"Name", 240}, {L"Position", 100}, {L"Verein", 300}});
    S.p_labels[0] = make(L"STATIC", L"Name", SS_LEFT, P_LABEL1);
    S.p_name = make(L"EDIT", L"", WS_BORDER | ES_AUTOHSCROLL | WS_TABSTOP, P_NAME);
    S.p_labels[1] = make(L"STATIC", L"Position", SS_LEFT, P_LABEL2);
    S.p_pos = make(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_TABSTOP, P_POS);
    for (auto s : kPos) SendMessageW(S.p_pos, CB_ADDSTRING, 0, LPARAM(s));
    S.p_apply = make(L"BUTTON", L"Übernehmen", BS_PUSHBUTTON | WS_TABSTOP, P_APPLY);
    // texts
    {
        TextsHost th;
        th.inst = inst;
        th.main = S.main;
        th.font = S.font;
        th.folder = folder;
        th.bm98 = true;
        th.status = [](const std::string& s) { set_status(s); };
        th.changed = [] { update_title(); };
        texts_init(th);
    }
    // pictures
    S.g_list = make_list(G_LIST, {{L"Nr", 70}, {L"Größe", 110}});
    S.g_canvas = make(L"EddiBm98Canvas", L"", WS_BORDER | WS_HSCROLL | WS_VSCROLL | WS_TABSTOP, G_CANVAS);
    S.g_zoom = make(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_TABSTOP, G_ZOOM);
    for (int z = 1; z <= 6; ++z) SendMessageW(S.g_zoom, CB_ADDSTRING, 0, LPARAM((L"Zoom " + std::to_wstring(z) + L"x").c_str()));
    SendMessageW(S.g_zoom, CB_SETCURSEL, 0, 0);
    S.g_pen = make(L"BUTTON", L"Stift", BS_AUTORADIOBUTTON | BS_PUSHLIKE | WS_GROUP | WS_TABSTOP, G_PEN);
    SendMessageW(S.g_pen, BM_SETCHECK, BST_CHECKED, 0);
    S.g_fill = make(L"BUTTON", L"Füllen", BS_AUTORADIOBUTTON | BS_PUSHLIKE | WS_TABSTOP, G_FILL);
    S.g_pick = make(L"BUTTON", L"Pipette", BS_AUTORADIOBUTTON | BS_PUSHLIKE | WS_TABSTOP, G_PICK);
    S.g_color = make(L"BUTTON", L"Farbe wählen…", BS_PUSHBUTTON | WS_TABSTOP, G_COLOR);
    S.g_swatch = make(L"EddiBm98Swatch", L"", WS_BORDER, G_SWATCH);
    S.g_undo = make(L"BUTTON", L"Rückgängig", BS_PUSHBUTTON | WS_TABSTOP, G_UNDO);
    S.g_redo = make(L"BUTTON", L"Wiederholen", BS_PUSHBUTTON | WS_TABSTOP, G_REDO);
    S.g_export = make(L"BUTTON", L"Als PNG speichern…", BS_PUSHBUTTON | WS_TABSTOP, G_EXPORT);
    S.g_import = make(L"BUTTON", L"Aus PNG ersetzen…", BS_PUSHBUTTON | WS_TABSTOP, G_IMPORT);
    S.g_reset = make(L"BUTTON", L"Auf Original", BS_PUSHBUTTON | WS_TABSTOP, G_RESET);
    S.g_info = make(L"STATIC", L"", SS_LEFT | SS_ENDELLIPSIS, G_INFO);
    if (S.gfx_ok) ListView_SetItemCountEx(S.g_list, int(S.gfx->count()), 0);
    refresh_gfx();
    rebuild_names();
    rebuild_players();

    ACCEL acc[] = {{FVIRTKEY | FCONTROL, 'S', IDM_SAVE}};
    HACCEL accel = CreateAcceleratorTableW(acc, 1);
    layout();
    update_title();
    set_status(S.db_ok ? S.db->status() : "M3D.MAN konnte nicht gelesen werden: " + S.db->status());
    ShowWindow(S.main, show_cmd);
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (TranslateAcceleratorW(S.main, accel, &msg)) continue;
        if (!IsDialogMessageW(S.main, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    return int(msg.wParam);
}

} // namespace eddi::ui
