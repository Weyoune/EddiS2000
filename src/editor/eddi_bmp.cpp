// SPDX-License-Identifier: GPL-3.0-only
#define NOMINMAX
#include "editor/eddi_bmp.hpp"

#include <commctrl.h>
#include <commdlg.h>
#include <uxtheme.h>
#include <windowsx.h>

#include <algorithm>
#include <memory>
#include <string>
#include <vector>

#include "editor/bmp_docs.hpp"
#include "editor/bmp_pic_doc.hpp"
#include "editor/wic_util.hpp"

#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "uxtheme.lib")
#pragma comment(lib, "comdlg32.lib")

namespace fs = std::filesystem;

namespace eddi::ui {
namespace {

enum {
    IDC_TAB = 5000, IDC_STATUS,
    C_LEAGUE = 5010, C_LIST, C_NAME, C_S0, C_S1, C_S2, C_CREST, C_APPLY, C_L1, C_L2, C_L3, C_L4, C_L5,
    P_CLUB = 5030, P_LIST, P_NAME, P_APPLY, P_L1,
    V_OPEN = 5040, V_PATH, V_INFO, V_POOL, V_LIST, V_NAME, V_APPLY, V_L1,
    B_LIST = 5050, B_PAL, B_VIEW, B_EXPORT, B_IMPORT, B_RESET, B_INFO,
    W_LIST = 5060, W_CANVAS, W_SWATCH, W_IMPORT, W_RESET, W_INFO,
    IDM_SAVE = 5100, IDM_EXIT,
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
int get_int(HWND e, int def = -1) {
    std::wstring s = get_text(e);
    wchar_t* end = nullptr;
    long v = wcstol(s.c_str(), &end, 10);
    return s.empty() || *end ? def : int(v);
}

struct State {
    HINSTANCE inst{};
    HWND main{}, tab{}, status{};
    HFONT font{};
    fs::path folder;
    std::unique_ptr<BmpManaDoc> mana;
    bool mana_ok = false;
    std::wstring buf;
    // clubs
    HWND c_league{}, c_list{}, c_name{}, c_s[3]{}, c_crest{}, c_apply{}, c_l[5]{};
    std::vector<size_t> c_rows;
    long c_sel = -1;
    // players
    HWND p_club{}, p_list{}, p_name{}, p_apply{}, p_l1{};
    long p_sel = -1;
    // save game
    std::unique_ptr<BmpSaveDoc> sv;
    HWND v_open{}, v_path{}, v_info{}, v_pool{}, v_list{}, v_name{}, v_apply{}, v_l1{};
    long v_sel = -1;
    // pictures
    std::unique_ptr<BmpPicDoc> pic;
    HWND b_list{}, b_pal{}, b_view{}, b_export{}, b_import{}, b_reset{}, b_info{};
    long b_sel = -1;
    std::vector<uint8_t> b_bgra;
    int bw = 0, bh = 0;
    // crests (the 38 x 38 pictures of the German clubs)
    HWND w_list{}, w_canvas{}, w_swatch{}, w_import{}, w_reset{}, w_info{};
    long w_sel = -1;   // club
    int w_col = 1;     // palette index to paint with
};
State S;

void set_status(const std::string& s) { SetWindowTextW(S.status, widen(s).c_str()); }
bool any_dirty() { return (S.mana_ok && S.mana->dirty()) || (S.sv && S.sv->dirty()) || (S.pic && S.pic->dirty()); }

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

void update_title() {
    std::wstring t = L"EddiS2000 - Bundesliga Manager Professional";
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

void select_row(HWND lv, int row) {
    ListView_SetItemState(lv, -1, 0, LVIS_SELECTED | LVIS_FOCUSED);
    ListView_SetItemState(lv, row, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
}

// ---- clubs -------------------------------------------------------------------------------------------------------

void clubs_fill_edit() {
    const bool ok = S.mana_ok && S.c_sel >= 0 && size_t(S.c_sel) < S.c_rows.size();
    for (HWND h : {S.c_name, S.c_s[0], S.c_s[1], S.c_s[2], S.c_apply}) EnableWindow(h, ok);
    if (!ok) return;
    const size_t i = S.c_rows[size_t(S.c_sel)];
    SetWindowTextW(S.c_name, widen(S.mana->club_name(i)).c_str());
    for (size_t k = 0; k < 3; ++k) SetWindowTextW(S.c_s[k], std::to_wstring(S.mana->strength(i, k)).c_str());
    const bool german = i < BmpManaDoc::kGerman;
    EnableWindow(S.c_crest, german);
    SetWindowTextW(S.c_crest, german ? std::to_wstring(S.mana->crest(i)).c_str() : L"");
}

void clubs_rebuild() {
    S.c_rows.clear();
    S.c_sel = -1;
    const LRESULT sel = SendMessageW(S.c_league, CB_GETCURSEL, 0, 0);
    if (S.mana_ok)
        for (size_t i = 0; i < BmpManaDoc::kClubs; ++i)
            if (sel <= 0 || bmp_league_of(i) == int(sel) - 1) S.c_rows.push_back(i);
    ListView_SetItemCountEx(S.c_list, int(S.c_rows.size()), 0);
    InvalidateRect(S.c_list, nullptr, TRUE);
    clubs_fill_edit();
}

void clubs_apply() {
    if (!S.mana_ok || S.c_sel < 0 || size_t(S.c_sel) >= S.c_rows.size()) return;
    const size_t i = S.c_rows[size_t(S.c_sel)];
    bool ok = S.mana->set_club_name(i, narrow(get_text(S.c_name)));
    for (size_t k = 0; ok && k < 3; ++k) ok = S.mana->set_strength(i, k, get_int(S.c_s[k]));
    if (ok && i < BmpManaDoc::kGerman) ok = S.mana->set_crest(i, get_int(S.c_crest));
    set_status(ok ? "Verein übernommen (noch nicht gespeichert)" : S.mana->status());
    InvalidateRect(S.c_list, nullptr, FALSE);
    update_title();
}

// ---- players -----------------------------------------------------------------------------------------------------

void players_rebuild() {
    S.p_sel = -1;
    ListView_SetItemCountEx(S.p_list, S.mana_ok ? int(BmpManaDoc::kSlots) : 0, 0);
    InvalidateRect(S.p_list, nullptr, TRUE);
    SetWindowTextW(S.p_name, L"");
    EnableWindow(S.p_name, false);
    EnableWindow(S.p_apply, false);
}

size_t players_club() { return size_t(std::max<LRESULT>(0, SendMessageW(S.p_club, CB_GETCURSEL, 0, 0))); }

void players_apply() {
    if (!S.mana_ok || S.p_sel < 0) return;
    const bool ok = S.mana->set_player_name(players_club(), size_t(S.p_sel), narrow(get_text(S.p_name)));
    set_status(ok ? "Name übernommen (noch nicht gespeichert)" : S.mana->status());
    ListView_RedrawItems(S.p_list, int(S.p_sel), int(S.p_sel));
    update_title();
}

// ---- save game ---------------------------------------------------------------------------------------------------

bool sv_ok() { return S.sv && S.sv->revision() > 0; }

size_t sv_pool() { return size_t(std::max<LRESULT>(0, SendMessageW(S.v_pool, CB_GETCURSEL, 0, 0))); }
size_t sv_count() {
    switch (sv_pool()) {
    case 0: return BmpSaveDoc::kManagers;
    case 1: return BmpSaveDoc::kClubs;
    default: return BmpSaveDoc::kPlayers;
    }
}
std::string sv_name(size_t i) {
    switch (sv_pool()) {
    case 0: return S.sv->manager_name(i);
    case 1: return S.sv->club_name(i);
    default: return S.sv->player_name(i);
    }
}

void sv_enable(bool on) {
    for (HWND h : {S.v_pool, S.v_list}) EnableWindow(h, on);
    EnableWindow(S.v_name, on && S.v_sel >= 0);
    EnableWindow(S.v_apply, on && S.v_sel >= 0);
}

void sv_info() {
    if (!sv_ok()) {
        SetWindowTextW(S.v_info, L"Noch kein Spielstand geöffnet. \"Spielstand öffnen\" wählt eine Datei *.MAN aus dem Spielordner.");
        return;
    }
    std::string t = "Spielstand-Nr. " + std::to_string(S.sv->save_id()) + "  |  Stufe " + std::to_string(S.sv->difficulty_level());
    for (size_t m = 0; m < BmpSaveDoc::kManagers; ++m)
        if (!S.sv->manager_name(m).empty()) {
            const int c = S.sv->manager_club(m);
            t += "  |  " + S.sv->manager_name(m) + (c >= 0 && c < 200 ? " (" + S.sv->club_name(size_t(c)) + ")" : "");
        }
    if (!S.sv->checksums_ok()) t += "  |  PRÜFSUMME STIMMT NICHT";
    SetWindowTextW(S.v_info, widen(t).c_str());
}

void sv_rebuild() {
    S.v_sel = -1;
    ListView_SetItemCountEx(S.v_list, sv_ok() ? int(sv_count()) : 0, 0);
    InvalidateRect(S.v_list, nullptr, TRUE);
    SetWindowTextW(S.v_name, L"");
    sv_enable(sv_ok());
}

void sv_open() {
    std::wstring init = S.folder.wstring();
    wchar_t file[MAX_PATH] = L"";
    OPENFILENAMEW o{sizeof o};
    o.hwndOwner = S.main;
    o.lpstrFilter = L"BMP-Spielstand (*.MAN)\0*.MAN\0Alle Dateien\0*.*\0";
    o.lpstrFile = file;
    o.nMaxFile = MAX_PATH;
    o.lpstrInitialDir = init.c_str();
    o.Flags = OFN_NOCHANGEDIR | OFN_FILEMUSTEXIST;
    if (!GetOpenFileNameW(&o)) return;
    if (S.sv && S.sv->dirty() && MessageBoxW(S.main, L"Der geöffnete Spielstand hat ungespeicherte Änderungen. Verwerfen?", L"EddiS2000", MB_YESNO | MB_ICONQUESTION) != IDYES) return;
    auto doc = std::make_unique<BmpSaveDoc>(fs::path(file));
    if (!doc->load()) {
        set_status(doc->status());
        MessageBoxW(S.main, widen(doc->status()).c_str(), L"EddiS2000", MB_OK | MB_ICONERROR);
        return;
    }
    S.sv = std::move(doc);
    SetWindowTextW(S.v_path, S.sv->file().wstring().c_str());
    sv_info();
    sv_rebuild();
    set_status(S.sv->status());
    update_title();
}

void sv_apply() {
    if (!sv_ok() || S.v_sel < 0) return;
    const std::string n = narrow(get_text(S.v_name));
    const size_t i = size_t(S.v_sel);
    bool ok = false;
    switch (sv_pool()) {
    case 0: ok = S.sv->set_manager_name(i, n); break;
    case 1: ok = S.sv->set_club_name(i, n); break;
    default: ok = S.sv->set_player_name(i, n); break;
    }
    set_status(ok ? "Name übernommen (noch nicht gespeichert)" : S.sv->status());
    InvalidateRect(S.v_list, nullptr, FALSE);
    sv_info();
    update_title();
}

// ---- pictures and crests -------------------------------------------------------------------------------------------

void paint_bgra(HDC dc, const std::vector<uint8_t>& px, int w, int h, int zoom) {
    if (px.empty()) return;
    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof bi.bmiHeader;
    bi.bmiHeader.biWidth = w;
    bi.bmiHeader.biHeight = -h;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    StretchDIBits(dc, 0, 0, w * zoom, h * zoom, 0, 0, w, h, px.data(), &bi, DIB_RGB_COLORS, SRCCOPY);
}

LRESULT CALLBACK view_proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_PAINT) {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        RECT rc;
        GetClientRect(h, &rc);
        FillRect(dc, &rc, GetSysColorBrush(COLOR_BTNFACE));
        if (S.bw > 0 && S.bh > 0) paint_bgra(dc, S.b_bgra, S.bw, S.bh, std::max(1, std::min(8, std::min(int(rc.right - 4) / S.bw, int(rc.bottom - 4) / S.bh))));
        EndPaint(h, &ps);
        return 0;
    }
    if (m == WM_ERASEBKGND) return 1;
    return DefWindowProcW(h, m, w, l);
}

void bilder_preview() {
    S.b_bgra.clear();
    S.bw = S.bh = 0;
    const bool on = S.pic && S.b_sel >= 0 && size_t(S.b_sel) < S.pic->count() && S.pic->readable(size_t(S.b_sel));
    if (on) {
        const size_t i = size_t(S.b_sel);
        S.bw = S.pic->width(i);
        S.bh = S.pic->height(i);
        S.b_bgra = S.pic->export_bgra(i);
        const int id = S.pic->id(i);
        std::wstring info = std::to_wstring(S.bw) + L" x " + std::to_wstring(S.bh) + L" Pixel, Paletten-Nr. 0 bis " + std::to_wstring(S.pic->max_index(i)) + (S.pic->changed(i) ? L" (geändert)" : L"");
        if (!S.pic->is_cp(i) && id >= 200 && id <= 229) info += L"; Foto mit 16 Graustufen";
        SetWindowTextW(S.b_info, info.c_str());
    } else {
        SetWindowTextW(S.b_info, S.pic ? widen(S.pic->status()).c_str() : L"");
    }
    for (HWND h : {S.b_export, S.b_import, S.b_reset}) EnableWindow(h, on);
    InvalidateRect(S.b_view, nullptr, TRUE);
}

void bilder_command(int id) {
    if (!S.pic || S.b_sel < 0 || size_t(S.b_sel) >= S.pic->count()) return;
    const size_t i = size_t(S.b_sel);
    if (id == B_EXPORT) {
        std::wstring p = file_dialog(true, L"PNG-Bild (*.png)\0*.png\0", L"png", L"bild_" + std::to_wstring(S.pic->id(i)) + L".png");
        if (!p.empty()) set_status(wic_save_png(p, S.pic->export_bgra(i), S.pic->width(i), S.pic->height(i)) ? "Bild gespeichert" : "Das Bild konnte nicht gespeichert werden");
    } else if (id == B_IMPORT) {
        std::wstring p = file_dialog(false, L"Bilder (*.png;*.bmp;*.gif;*.jpg)\0*.png;*.bmp;*.gif;*.jpg;*.jpeg\0", L"png", L"");
        if (p.empty()) return;
        std::vector<uint8_t> px;
        int iw = 0, ih = 0;
        if (!wic_load_image(p, px, iw, ih)) set_status("Die Bilddatei konnte nicht gelesen werden");
        else set_status(S.pic->import_bgra(i, px.data(), iw, ih) ? S.pic->status() + " (noch nicht gespeichert)" : S.pic->status());
    } else if (id == B_RESET) {
        S.pic->reset(i);
    }
    bilder_preview();
    ListView_RedrawItems(S.b_list, int(i), int(i));
    InvalidateRect(S.w_canvas, nullptr, FALSE);
    update_title();
}

constexpr int kCrestZoom = 8;

// the picture of the crest of a club (index in the picture list), -1 if there is none
int crest_pic(long club) {
    if (!S.mana_ok || !S.pic || club < 0) return -1;
    const int n = S.mana->crest(size_t(club));
    return n < 0 ? -1 : S.pic->index_of_id(n);
}

LRESULT CALLBACK canvas_proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_PAINT) {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        RECT rc;
        GetClientRect(h, &rc);
        FillRect(dc, &rc, GetSysColorBrush(COLOR_BTNFACE));
        const int pi = crest_pic(S.w_sel);
        if (pi >= 0 && S.pic->readable(size_t(pi))) paint_bgra(dc, S.pic->export_bgra(size_t(pi)), S.pic->width(size_t(pi)), S.pic->height(size_t(pi)), kCrestZoom);
        EndPaint(h, &ps);
        return 0;
    }
    if (m == WM_ERASEBKGND) return 1;
    if (m == WM_LBUTTONDOWN || m == WM_RBUTTONDOWN || (m == WM_MOUSEMOVE && (w & (MK_LBUTTON | MK_RBUTTON)))) {
        const int pi = crest_pic(S.w_sel);
        if (pi < 0 || !S.pic->readable(size_t(pi))) return 0;
        const int x = GET_X_LPARAM(l) / kCrestZoom, y = GET_Y_LPARAM(l) / kCrestZoom;
        if (m == WM_RBUTTONDOWN) {
            S.w_col = std::min(S.pic->pixel(size_t(pi), x, y), S.pic->max_index(size_t(pi)));
            InvalidateRect(S.w_swatch, nullptr, FALSE);
        } else if (S.pic->set_pixel(size_t(pi), x, y, S.w_col)) {
            InvalidateRect(h, nullptr, FALSE);
            update_title();
        }
        if (m == WM_LBUTTONDOWN) SetCapture(h);
        return 0;
    }
    if (m == WM_LBUTTONUP) {
        ReleaseCapture();
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

LRESULT CALLBACK swatch_proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    constexpr int cell = 26;
    if (m == WM_PAINT) {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        RECT rc;
        GetClientRect(h, &rc);
        FillRect(dc, &rc, GetSysColorBrush(COLOR_BTNFACE));
        const int pi = crest_pic(S.w_sel) >= 0 ? crest_pic(S.w_sel) : (S.pic && S.pic->count() ? 0 : -1);
        if (pi >= 0)
            for (int c = 0; c < 32; ++c) {
                const uint32_t col = S.pic->color(size_t(pi), c);
                HBRUSH b = CreateSolidBrush(RGB((col >> 16) & 255, (col >> 8) & 255, col & 255));
                RECT r{(c % 8) * cell, (c / 8) * cell, (c % 8) * cell + cell - 2, (c / 8) * cell + cell - 2};
                FillRect(dc, &r, b);
                DeleteObject(b);
                if (c == S.w_col) {
                    HPEN pen = CreatePen(PS_SOLID, 2, RGB(255, 0, 0));
                    HGDIOBJ op = SelectObject(dc, pen), ob = SelectObject(dc, GetStockObject(NULL_BRUSH));
                    Rectangle(dc, r.left, r.top, r.right, r.bottom);
                    SelectObject(dc, op);
                    SelectObject(dc, ob);
                    DeleteObject(pen);
                }
            }
        EndPaint(h, &ps);
        return 0;
    }
    if (m == WM_ERASEBKGND) return 1;
    if (m == WM_LBUTTONDOWN) {
        const int c = (GET_Y_LPARAM(l) / cell) * 8 + GET_X_LPARAM(l) / cell;
        if (c >= 0 && c < 32) {
            S.w_col = c;
            InvalidateRect(h, nullptr, FALSE);
        }
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

void wappen_select() {
    const int pi = crest_pic(S.w_sel);
    std::wstring info;
    if (pi >= 0) info = L"Wappen " + std::to_wstring(S.pic->id(size_t(pi))) + L": " + std::to_wstring(S.pic->width(size_t(pi))) + L" x " + std::to_wstring(S.pic->height(size_t(pi))) + L" Pixel. Klick = malen, Rechtsklick = Farbe aufnehmen.";
    else if (S.w_sel >= 0) info = L"Zu diesem Verein gibt es kein Wappenbild (PIC\\<Nr>.VGA fehlt).";
    SetWindowTextW(S.w_info, info.c_str());
    for (HWND h : {S.w_import, S.w_reset}) EnableWindow(h, pi >= 0);
    InvalidateRect(S.w_canvas, nullptr, TRUE);
    InvalidateRect(S.w_swatch, nullptr, TRUE);
}

void wappen_command(int id) {
    const int pi = crest_pic(S.w_sel);
    if (pi < 0) return;
    if (id == W_IMPORT) {
        std::wstring p = file_dialog(false, L"Bilder (*.png;*.bmp;*.gif;*.jpg)\0*.png;*.bmp;*.gif;*.jpg;*.jpeg\0", L"png", L"");
        if (p.empty()) return;
        std::vector<uint8_t> px;
        int iw = 0, ih = 0;
        if (!wic_load_image(p, px, iw, ih)) set_status("Die Bilddatei konnte nicht gelesen werden");
        else set_status(S.pic->import_bgra(size_t(pi), px.data(), iw, ih) ? S.pic->status() + " (noch nicht gespeichert)" : S.pic->status());
    } else if (id == W_RESET) {
        S.pic->reset(size_t(pi));
    }
    InvalidateRect(S.w_canvas, nullptr, FALSE);
    bilder_preview();
    update_title();
}

// ---- window ------------------------------------------------------------------------------------------------------

void show_page(int page) {
    auto vis = [](std::initializer_list<HWND> v, bool on) {
        for (HWND h : v) ShowWindow(h, on ? SW_SHOW : SW_HIDE);
    };
    vis({S.c_league, S.c_list, S.c_name, S.c_s[0], S.c_s[1], S.c_s[2], S.c_crest, S.c_apply, S.c_l[0], S.c_l[1], S.c_l[2], S.c_l[3], S.c_l[4]}, page == 0);
    vis({S.p_club, S.p_list, S.p_name, S.p_apply, S.p_l1}, page == 1);
    vis({S.v_open, S.v_path, S.v_info, S.v_pool, S.v_list, S.v_name, S.v_apply, S.v_l1}, page == 2);
    vis({S.b_list, S.b_pal, S.b_view, S.b_export, S.b_import, S.b_reset, S.b_info}, page == 3);
    vis({S.w_list, S.w_canvas, S.w_swatch, S.w_import, S.w_reset, S.w_info}, page == 4);
}

void layout() {
    RECT rc;
    GetClientRect(S.main, &rc);
    const int W = rc.right, H = rc.bottom, sh = 22, top = 30;
    MoveWindow(S.status, 0, H - sh, W, sh, TRUE);
    MoveWindow(S.tab, 0, 0, W, 26, TRUE);
    const int page = TabCtrl_GetCurSel(S.tab);
    show_page(page);
    const int ah = H - sh - top - 4;
    if (page == 0) {
        MoveWindow(S.c_league, 4, top, 260, 200, TRUE);
        MoveWindow(S.c_list, 4, top + 30, W - 8, std::max(100, ah - 30 - 70), TRUE);
        const int y = top + ah - 62;
        MoveWindow(S.c_l[0], 8, y + 3, 40, 18, TRUE);
        MoveWindow(S.c_name, 52, y, 260, 22, TRUE);
        MoveWindow(S.c_l[1], 326, y + 3, 60, 18, TRUE);
        MoveWindow(S.c_s[0], 388, y, 44, 22, TRUE);
        MoveWindow(S.c_s[1], 436, y, 44, 22, TRUE);
        MoveWindow(S.c_s[2], 484, y, 44, 22, TRUE);
        MoveWindow(S.c_l[2], 540, y + 3, 56, 18, TRUE);
        MoveWindow(S.c_crest, 598, y, 50, 22, TRUE);
        MoveWindow(S.c_apply, 664, y - 2, 110, 26, TRUE);
        MoveWindow(S.c_l[3], 8, y + 32, W - 16, 18, TRUE);
    } else if (page == 1) {
        MoveWindow(S.p_club, 4, top, 420, 400, TRUE);
        MoveWindow(S.p_list, 4, top + 30, W - 8, std::max(100, ah - 30 - 40), TRUE);
        const int y = top + ah - 34;
        MoveWindow(S.p_l1, 8, y + 3, 50, 18, TRUE);
        MoveWindow(S.p_name, 60, y, 320, 22, TRUE);
        MoveWindow(S.p_apply, 392, y - 2, 110, 26, TRUE);
    } else if (page == 3) {
        MoveWindow(S.b_list, 4, top, 250, ah, TRUE);
        MoveWindow(S.b_pal, 264, top, 150, 200, TRUE);
        MoveWindow(S.b_export, 424, top - 1, 170, 26, TRUE);
        MoveWindow(S.b_import, 600, top - 1, 170, 26, TRUE);
        MoveWindow(S.b_reset, 776, top - 1, 110, 26, TRUE);
        MoveWindow(S.b_info, 264, top + 30, W - 270, 20, TRUE);
        MoveWindow(S.b_view, 264, top + 56, W - 270, std::max(100, ah - 56), TRUE);
    } else if (page == 4) {
        MoveWindow(S.w_list, 4, top, 360, ah, TRUE);
        MoveWindow(S.w_canvas, 374, top, 38 * kCrestZoom + 2, 38 * kCrestZoom + 2, TRUE);
        MoveWindow(S.w_swatch, 374 + 38 * kCrestZoom + 20, top, 8 * 26, 4 * 26, TRUE);
        MoveWindow(S.w_import, 374 + 38 * kCrestZoom + 20, top + 120, 190, 26, TRUE);
        MoveWindow(S.w_reset, 374 + 38 * kCrestZoom + 20, top + 152, 190, 26, TRUE);
        MoveWindow(S.w_info, 374, top + 38 * kCrestZoom + 12, W - 380, 40, TRUE);
    } else {
        MoveWindow(S.v_open, 4, top, 170, 26, TRUE);
        MoveWindow(S.v_path, 184, top + 4, W - 192, 20, TRUE);
        MoveWindow(S.v_info, 4, top + 32, W - 8, 20, TRUE);
        MoveWindow(S.v_pool, 4, top + 58, 260, 200, TRUE);
        MoveWindow(S.v_list, 4, top + 88, W - 8, std::max(100, ah - 88 - 40), TRUE);
        const int y = top + ah - 34;
        MoveWindow(S.v_l1, 8, y + 3, 50, 18, TRUE);
        MoveWindow(S.v_name, 60, y, 320, 22, TRUE);
        MoveWindow(S.v_apply, 392, y - 2, 110, 26, TRUE);
    }
}

bool save_all() {
    std::string msg;
    bool ok = true;
    if (S.mana_ok && S.mana->dirty()) {
        ok = S.mana->save() && ok;
        msg += S.mana->status() + "  ";
    }
    if (S.sv && S.sv->dirty()) {
        ok = S.sv->save() && ok;
        msg += S.sv->status() + "  ";
    }
    if (S.pic && S.pic->dirty()) {
        ok = S.pic->save() && ok;
        msg += S.pic->status() + "  ";
    }
    set_status(msg.empty() ? "Nichts zu speichern" : msg);
    update_title();
    if (!ok) MessageBoxW(S.main, widen(msg).c_str(), L"EddiS2000", MB_OK | MB_ICONERROR);
    return ok;
}

bool confirm_close() {
    if (!any_dirty()) return true;
    const int r = MessageBoxW(S.main, L"Es gibt ungespeicherte Änderungen. Speichern?", L"EddiS2000", MB_YESNOCANCEL | MB_ICONQUESTION);
    if (r == IDCANCEL) return false;
    return r != IDYES || save_all();
}

LRESULT wndproc_impl(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_SIZE:
        if (S.tab) layout();
        return 0;
    case WM_COMMAND: {
        const int id = LOWORD(w), code = HIWORD(w);
        if (id == IDM_SAVE) save_all();
        else if (id == IDM_EXIT) SendMessageW(h, WM_CLOSE, 0, 0);
        else if (id == C_LEAGUE && code == CBN_SELCHANGE) clubs_rebuild();
        else if (id == C_APPLY) clubs_apply();
        else if (id == P_CLUB && code == CBN_SELCHANGE) players_rebuild();
        else if (id == P_APPLY) players_apply();
        else if (id == V_OPEN) sv_open();
        else if (id == V_APPLY) sv_apply();
        else if (id == V_POOL && code == CBN_SELCHANGE) sv_rebuild();
        else if (id == B_PAL && code == CBN_SELCHANGE) {
            S.pic->set_palette(int(SendMessageW(S.b_pal, CB_GETCURSEL, 0, 0)));
            bilder_preview();
            InvalidateRect(S.w_canvas, nullptr, TRUE);
            InvalidateRect(S.w_swatch, nullptr, TRUE);
        } else if (id >= B_EXPORT && id <= B_RESET) bilder_command(id);
        else if (id == W_IMPORT || id == W_RESET) wappen_command(id);
        return 0;
    }
    case WM_NOTIFY: {
        auto* nm = reinterpret_cast<NMHDR*>(l);
        if (nm->idFrom == IDC_TAB && nm->code == TCN_SELCHANGE) {
            layout();
            return 0;
        }
        if (nm->code == LVN_GETDISPINFOW) {
            auto* di = reinterpret_cast<NMLVDISPINFOW*>(l);
            if (di->item.mask & LVIF_TEXT) {
                const size_t r = size_t(di->item.iItem);
                const int c = di->item.iSubItem;
                std::wstring t;
                if (nm->hwndFrom == S.c_list && S.mana_ok && r < S.c_rows.size()) {
                    const size_t i = S.c_rows[r];
                    switch (c) {
                    case 0: t = std::to_wstring(i); break;
                    case 1: t = widen(S.mana->club_name(i)); break;
                    case 2: t = widen(bmp_league_names()[size_t(bmp_league_of(i))]); break;
                    case 3: case 4: case 5: t = std::to_wstring(S.mana->strength(i, size_t(c - 3))); break;
                    default: t = i < BmpManaDoc::kGerman ? std::to_wstring(S.mana->crest(i)) : L"-"; break;
                    }
                } else if (nm->hwndFrom == S.p_list && S.mana_ok && r < BmpManaDoc::kSlots) {
                    t = c == 0 ? std::to_wstring(r + 1) : widen(S.mana->player_name(players_club(), r));
                } else if (nm->hwndFrom == S.b_list && S.pic && r < S.pic->count()) {
                    t = c == 0 ? std::to_wstring(S.pic->id(r)) + (S.pic->changed(r) ? L" *" : L"") : c == 1 ? (S.pic->is_cp(r) ? L"Bildschirm" : L"Bild") : std::to_wstring(S.pic->width(r)) + L" x " + std::to_wstring(S.pic->height(r));
                } else if (nm->hwndFrom == S.w_list && S.mana_ok && r < BmpManaDoc::kGerman) {
                    t = c == 0 ? std::to_wstring(r) : c == 1 ? widen(S.mana->club_name(r)) : std::to_wstring(S.mana->crest(r));
                } else if (nm->hwndFrom == S.v_list && sv_ok() && r < sv_count()) {
                    t = c == 0 ? std::to_wstring(r) : widen(sv_name(r));
                    if (c == 2 && sv_pool() == 0) {
                        const int cl = S.sv->manager_club(r);
                        t = cl >= 0 && cl < 200 ? widen(S.sv->club_name(size_t(cl))) : L"-";
                    }
                }
                S.buf = t;
                di->item.pszText = S.buf.data();
            }
            return 0;
        }
        if (nm->code == LVN_ITEMCHANGED) {
            auto* lv = reinterpret_cast<NMLISTVIEW*>(l);
            if ((lv->uChanged & LVIF_STATE) && (lv->uNewState & LVIS_SELECTED)) {
                if (nm->hwndFrom == S.c_list) {
                    S.c_sel = lv->iItem;
                    clubs_fill_edit();
                } else if (nm->hwndFrom == S.p_list && S.mana_ok) {
                    S.p_sel = lv->iItem;
                    SetWindowTextW(S.p_name, widen(S.mana->player_name(players_club(), size_t(S.p_sel))).c_str());
                    EnableWindow(S.p_name, true);
                    EnableWindow(S.p_apply, true);
                } else if (nm->hwndFrom == S.b_list) {
                    S.b_sel = lv->iItem;
                    bilder_preview();
                } else if (nm->hwndFrom == S.w_list) {
                    S.w_sel = lv->iItem;
                    wappen_select();
                } else if (nm->hwndFrom == S.v_list && sv_ok()) {
                    S.v_sel = lv->iItem;
                    SetWindowTextW(S.v_name, widen(sv_name(size_t(S.v_sel))).c_str());
                    sv_enable(true);
                }
            }
        }
        return 0;
    }
    case WM_CLOSE:
        if (!confirm_close()) return 0;
        DestroyWindow(h);
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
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

int bmp_run(HINSTANCE inst, const fs::path& folder, int show_cmd) {
    S.inst = inst;
    S.folder = folder;
    INITCOMMONCONTROLSEX icc{sizeof icc, ICC_TAB_CLASSES | ICC_LISTVIEW_CLASSES | ICC_BAR_CLASSES};
    InitCommonControlsEx(&icc);
    S.mana = std::make_unique<BmpManaDoc>(folder);
    S.mana_ok = S.mana->load();

    WNDCLASSEXW wc{sizeof wc};
    wc.hInstance = inst;
    wc.lpfnWndProc = wndproc;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    wc.lpszClassName = L"EddiBmpMain";
    RegisterClassExW(&wc);
    wc.lpfnWndProc = view_proc;
    wc.lpszClassName = L"EddiBmpView";
    RegisterClassExW(&wc);
    wc.lpfnWndProc = canvas_proc;
    wc.hCursor = LoadCursor(nullptr, IDC_CROSS);
    wc.lpszClassName = L"EddiBmpCanvas";
    RegisterClassExW(&wc);
    wc.lpfnWndProc = swatch_proc;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.lpszClassName = L"EddiBmpSwatch";
    RegisterClassExW(&wc);

    HMENU bar = CreateMenu(), file = CreatePopupMenu();
    AppendMenuW(file, MF_STRING, IDM_SAVE, L"&Speichern\tCtrl+S");
    AppendMenuW(file, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(file, MF_STRING, IDM_EXIT, L"&Beenden");
    AppendMenuW(bar, MF_POPUP, UINT_PTR(file), L"&Datei");

    S.main = CreateWindowExW(0, L"EddiBmpMain", L"EddiS2000", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, CW_USEDEFAULT, CW_USEDEFAULT, 1150, 780, nullptr, bar, inst, nullptr);
    S.font = CreateFontW(-15, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
    S.tab = CreateWindowExW(0, WC_TABCONTROLW, L"", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS, 0, 0, 10, 10, S.main, HMENU(INT_PTR(IDC_TAB)), inst, nullptr);
    SendMessageW(S.tab, WM_SETFONT, WPARAM(S.font), TRUE);
    int n = 0;
    for (const wchar_t* t : {L"Vereine", L"Spieler", L"Spielstand", L"Bilder", L"Wappen"}) {
        TCITEMW it{};
        it.mask = TCIF_TEXT;
        it.pszText = const_cast<wchar_t*>(t);
        TabCtrl_InsertItem(S.tab, n++, &it);
    }
    S.status = CreateWindowExW(0, STATUSCLASSNAMEW, L"", WS_CHILD | WS_VISIBLE, 0, 0, 0, 0, S.main, HMENU(INT_PTR(IDC_STATUS)), inst, nullptr);

    // clubs
    S.c_league = make(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, C_LEAGUE);
    SendMessageW(S.c_league, CB_ADDSTRING, 0, LPARAM(L"Alle Vereine (200)"));
    for (const auto& ln : bmp_league_names()) SendMessageW(S.c_league, CB_ADDSTRING, 0, LPARAM(widen(ln).c_str()));
    SendMessageW(S.c_league, CB_SETCURSEL, 0, 0);
    S.c_list = make_list(C_LIST, {{L"Nr", 50}, {L"Verein", 260}, {L"Liga", 170}, {L"Abwehr", 70}, {L"Mittelfeld", 80}, {L"Angriff", 70}, {L"Wappen", 70}});
    S.c_l[0] = make(L"STATIC", L"Name", SS_LEFT, C_L1);
    S.c_name = make(L"EDIT", L"", WS_BORDER | ES_AUTOHSCROLL | WS_TABSTOP, C_NAME);
    S.c_l[1] = make(L"STATIC", L"Stärke", SS_LEFT, C_L2);
    for (int k = 0; k < 3; ++k) S.c_s[k] = make(L"EDIT", L"", WS_BORDER | ES_NUMBER | WS_TABSTOP, C_S0 + k);
    S.c_l[2] = make(L"STATIC", L"Wappen", SS_LEFT, C_L3);
    S.c_crest = make(L"EDIT", L"", WS_BORDER | ES_NUMBER | WS_TABSTOP, C_CREST);
    S.c_apply = make(L"BUTTON", L"Übernehmen", BS_PUSHBUTTON | WS_TABSTOP, C_APPLY);
    S.c_l[3] = make(L"STATIC", L"Stärke = Abwehr, Mittelfeld, Angriff. Die Wappennummer gilt nur für die 64 deutschen Vereine (Bild PIC\\<Nr>.VGA).", SS_LEFT, C_L4);
    S.c_l[4] = make(L"STATIC", L"", SS_LEFT, C_L5);
    // players
    S.p_club = make(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, P_CLUB);
    if (S.mana_ok)
        for (size_t i = 0; i < BmpManaDoc::kGerman; ++i)
            SendMessageW(S.p_club, CB_ADDSTRING, 0, LPARAM(widen(bmp_league_names()[size_t(bmp_league_of(i))] + " - " + S.mana->club_name(i)).c_str()));
    SendMessageW(S.p_club, CB_SETCURSEL, 0, 0);
    S.p_list = make_list(P_LIST, {{L"Platz", 60}, {L"Name", 360}});
    S.p_l1 = make(L"STATIC", L"Name", SS_LEFT, P_L1);
    S.p_name = make(L"EDIT", L"", WS_BORDER | ES_AUTOHSCROLL | WS_TABSTOP, P_NAME);
    S.p_apply = make(L"BUTTON", L"Übernehmen", BS_PUSHBUTTON | WS_TABSTOP, P_APPLY);
    // save game
    S.v_open = make(L"BUTTON", L"Spielstand öffnen…", BS_PUSHBUTTON | WS_TABSTOP, V_OPEN);
    S.v_path = make(L"STATIC", L"", SS_LEFT | SS_PATHELLIPSIS, V_PATH);
    S.v_info = make(L"STATIC", L"", SS_LEFT | SS_ENDELLIPSIS, V_INFO);
    S.v_pool = make(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_TABSTOP, V_POOL);
    for (const wchar_t* t : {L"Manager (4)", L"Vereine im Spielstand (200)", L"Spieler im Spielstand (151)"}) SendMessageW(S.v_pool, CB_ADDSTRING, 0, LPARAM(t));
    SendMessageW(S.v_pool, CB_SETCURSEL, 0, 0);
    S.v_list = make_list(V_LIST, {{L"Nr", 60}, {L"Name", 360}, {L"Verein (nur Manager)", 260}});
    S.v_l1 = make(L"STATIC", L"Name", SS_LEFT, V_L1);
    S.v_name = make(L"EDIT", L"", WS_BORDER | ES_AUTOHSCROLL | WS_TABSTOP, V_NAME);
    S.v_apply = make(L"BUTTON", L"Übernehmen", BS_PUSHBUTTON | WS_TABSTOP, V_APPLY);
    // pictures
    S.pic = std::make_unique<BmpPicDoc>(folder);
    S.pic->load();
    S.b_list = make_list(B_LIST, {{L"Nr", 70}, {L"Art", 90}, {L"Größe", 80}});
    S.b_pal = make(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_TABSTOP, B_PAL);
    for (const wchar_t* t : {L"Palette 1", L"Palette 2", L"Palette 3"}) SendMessageW(S.b_pal, CB_ADDSTRING, 0, LPARAM(t));
    SendMessageW(S.b_pal, CB_SETCURSEL, 0, 0);
    S.b_view = make(L"EddiBmpView", L"", WS_BORDER, B_VIEW);
    S.b_export = make(L"BUTTON", L"Als PNG speichern…", BS_PUSHBUTTON | WS_TABSTOP, B_EXPORT);
    S.b_import = make(L"BUTTON", L"Aus PNG ersetzen…", BS_PUSHBUTTON | WS_TABSTOP, B_IMPORT);
    S.b_reset = make(L"BUTTON", L"Auf Original", BS_PUSHBUTTON | WS_TABSTOP, B_RESET);
    S.b_info = make(L"STATIC", L"", SS_LEFT | SS_ENDELLIPSIS, B_INFO);
    ListView_SetItemCountEx(S.b_list, int(S.pic->count()), 0);
    // crests
    S.w_list = make_list(W_LIST, {{L"Nr", 50}, {L"Verein", 240}, {L"Wappen", 60}});
    S.w_canvas = make(L"EddiBmpCanvas", L"", WS_BORDER, W_CANVAS);
    S.w_swatch = make(L"EddiBmpSwatch", L"", WS_BORDER, W_SWATCH);
    S.w_import = make(L"BUTTON", L"Wappen aus PNG ersetzen…", BS_PUSHBUTTON | WS_TABSTOP, W_IMPORT);
    S.w_reset = make(L"BUTTON", L"Wappen auf Original", BS_PUSHBUTTON | WS_TABSTOP, W_RESET);
    S.w_info = make(L"STATIC", L"", SS_LEFT, W_INFO);
    ListView_SetItemCountEx(S.w_list, S.mana_ok ? int(BmpManaDoc::kGerman) : 0, 0);
    sv_info();
    sv_enable(false);
    clubs_rebuild();
    players_rebuild();

    ACCEL acc[] = {{FVIRTKEY | FCONTROL, 'S', IDM_SAVE}};
    HACCEL accel = CreateAcceleratorTableW(acc, 1);
    layout();
    update_title();
    set_status(S.mana_ok ? S.mana->status() : "MANA.DAT konnte nicht gelesen werden: " + S.mana->status());
    ShowWindow(S.main, show_cmd);
    if (S.mana_ok) select_row(S.c_list, 0);
    if (S.pic->count()) select_row(S.b_list, 0);
    if (S.mana_ok) select_row(S.w_list, 0);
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
