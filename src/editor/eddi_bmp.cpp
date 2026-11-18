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

#include "editor/bm98_db_doc.hpp"
#include "editor/bmp_docs.hpp"
#include "editor/bmp_pic_doc.hpp"
#include "editor/bmp_font_doc.hpp"
#include "editor/bmp_scene_doc.hpp"
#include "editor/bmp_sound_doc.hpp"
#include "editor/wic_util.hpp"
#include "formats/bmp_cmf.hpp"

#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "winmm.lib")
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
    S_LIST = 5070, S_TRACK, S_FRAMELBL, S_PLAY, S_COPY, S_DEL, S_CANVAS, S_SHEET, S_OBJS, S_X, S_Y, S_SPR, S_APPLYOBJ, S_CX, S_CY, S_SND0, S_SND1, S_SND2, S_SND3, S_AUTHOR, S_APPLYMISC,
    T_LIST = 5300, T_PLAY, T_STOP, T_EXPORT, T_REPLACE, T_RESET, T_INFO,
    F_FONT = 5320, F_LIST, F_CANVAS, F_SAMPLE, F_INFO,
    M_INSTR = 5360, M_EVENTS, M_DELTA, M_D1, M_D2, M_APPLYEV, M_DELEV, M_TEMPO, M_APPLYTEMPO, M_TRANS, M_APPLYTRANS, M_APPLYINS, M_INFO,
    M_INS0 = 5375, M_L0 = 5390,   // 11 instrument edits (5375..5385) and 8 labels (5390..5397)
    G_MODE = 5400, G_SUB, G_LIST, G_APPLY, G_INFO,
    G_EDIT0 = 5410, G_LBL0 = 5440,   // up to 24 edit fields (5410..5433) with labels (5440..5463)
    S_L0 = 5200, S_L1, S_L2, S_L3, S_L4, S_L5, S_L6, S_L7, S_L8, S_L9,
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
    // music notes (CMF)
    bmp::Cmf cmf;
    bool cmf_ok = false;
    std::vector<uint64_t> m_time;   // start tick of every event
    HWND m_instr{}, m_events{}, m_delta{}, m_d1{}, m_d2{}, m_applyev{}, m_delev{}, m_tempo{}, m_applytempo{}, m_trans{}, m_applytrans{}, m_applyins{}, m_info{};
    HWND m_ins[11]{}, m_l[8]{};
    long m_selev = -1, m_selins = -1;
    // save game values (managers, clubs, players, squads)
    HWND g_mode{}, g_sub{}, g_list{}, g_apply{}, g_info{};
    HWND g_edit[24]{}, g_lbl[24]{};
    long g_sel = -1;
    // fonts (compiled into BMP.EXE)
    std::unique_ptr<BmpFontDoc> fnt;
    HWND f_font{}, f_list{}, f_canvas{}, f_sample{}, f_info{};
    int f_ch = -1;
    // sounds
    std::unique_ptr<BmpSoundDoc> sn;
    HWND t_list{}, t_play{}, t_stop{}, t_export{}, t_replace{}, t_reset{}, t_info{};
    long t_sel = -1;
    em::Bytes t_playing;   // the WAV in memory while it plays (PlaySound needs it to stay alive)
    // goal scenes
    std::unique_ptr<BmpSceneDoc> sc;
    HWND s_list{}, s_track{}, s_framelbl{}, s_play{}, s_copy{}, s_del{}, s_canvas{}, s_sheet{}, s_objs{}, s_x{}, s_y{}, s_spr{}, s_applyobj{}, s_cx{}, s_cy{}, s_snd[4]{}, s_author{}, s_applymisc{}, s_l[10]{};
    long s_sel = -1;
    int s_frame = 0, s_obj = 0;
    bool s_playing = false;
    HWND w_list{}, w_canvas{}, w_swatch{}, w_import{}, w_reset{}, w_info{};
    long w_sel = -1;   // club
    int w_col = 1;     // palette index to paint with
};
State S;

void set_status(const std::string& s) { SetWindowTextW(S.status, widen(s).c_str()); }
bool any_dirty() { return (S.mana_ok && S.mana->dirty()) || (S.sv && S.sv->dirty()) || (S.pic && S.pic->dirty()) || (S.sc && S.sc->dirty()) || (S.sn && S.sn->dirty()) || (S.fnt && S.fnt->dirty()); }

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

void gv_rebuild();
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
    gv_rebuild();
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

// ---- goal scenes ---------------------------------------------------------------------------------------------------

constexpr int kSceneZoom = 2;

bool scene_ok() { return S.sc && S.s_sel >= 0 && size_t(S.s_sel) < S.sc->count() && S.sc->readable(size_t(S.s_sel)); }
size_t scene_frames() { return scene_ok() ? S.sc->scene(size_t(S.s_sel)).frames.size() : 0; }
bmp::SceneObject* scene_object() {
    if (!scene_ok() || size_t(S.s_frame) >= scene_frames()) return nullptr;
    return &S.sc->edit(size_t(S.s_sel)).frames[size_t(S.s_frame)].obj[size_t(std::clamp(S.s_obj, 0, int(bmp::kObjects) - 1))];
}

void scene_fill_edits() {
    bmp::SceneObject* o = scene_object();
    for (HWND h : {S.s_x, S.s_y, S.s_spr, S.s_applyobj}) EnableWindow(h, o != nullptr);
    if (o) {
        SetWindowTextW(S.s_x, std::to_wstring(o->x).c_str());
        SetWindowTextW(S.s_y, std::to_wstring(o->y).c_str());
        SetWindowTextW(S.s_spr, std::to_wstring(o->sprite).c_str());
    }
    const bool ok = scene_ok();
    for (HWND h : {S.s_cx, S.s_cy, S.s_snd[0], S.s_snd[1], S.s_snd[2], S.s_snd[3], S.s_author, S.s_applymisc, S.s_copy, S.s_del, S.s_play}) EnableWindow(h, ok);
    if (!ok) return;
    const bmp::Scene& sc = S.sc->scene(size_t(S.s_sel));
    const bmp::SceneFrame& fr = sc.frames[size_t(std::min<size_t>(size_t(S.s_frame), sc.frames.size() - 1))];
    SetWindowTextW(S.s_cx, std::to_wstring(fr.camera_x).c_str());
    SetWindowTextW(S.s_cy, std::to_wstring(fr.camera_y).c_str());
    for (size_t k = 0; k < 4; ++k) SetWindowTextW(S.s_snd[k], std::to_wstring(sc.sound[k]).c_str());
    SetWindowTextW(S.s_author, widen(Bm98DbDoc::to_utf8(sc.author_text())).c_str());
}

void scene_refresh() {
    const size_t n = scene_frames();
    if (n) S.s_frame = std::clamp(S.s_frame, 0, int(n) - 1);
    SendMessageW(S.s_track, TBM_SETRANGE, TRUE, MAKELONG(0, n ? int(n) - 1 : 0));
    SendMessageW(S.s_track, TBM_SETPOS, TRUE, S.s_frame);
    SetWindowTextW(S.s_framelbl, n ? (L"Bild " + std::to_wstring(S.s_frame + 1) + L" von " + std::to_wstring(n)).c_str() : L"");
    ListView_SetItemCountEx(S.s_objs, n ? int(bmp::kObjects) : 0, 0);
    InvalidateRect(S.s_objs, nullptr, TRUE);
    InvalidateRect(S.s_canvas, nullptr, FALSE);
    InvalidateRect(S.s_sheet, nullptr, FALSE);
    scene_fill_edits();
}

void scene_stop() {
    if (S.s_playing) KillTimer(S.main, 1);
    S.s_playing = false;
    SetWindowTextW(S.s_play, L"Abspielen");
}

LRESULT CALLBACK scene_canvas_proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    static int anchor_x = 0, anchor_y = 0, orig_x = 0, orig_y = 0;
    if (m == WM_PAINT) {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        RECT rc;
        GetClientRect(h, &rc);
        FillRect(dc, &rc, GetSysColorBrush(COLOR_BTNFACE));
        if (scene_ok() && S.pic) {
            const std::vector<uint8_t> canvas = S.sc->render(size_t(S.s_sel), size_t(S.s_frame), *S.pic);
            const int p26 = S.pic->index_of_id(26);
            if (!canvas.empty() && p26 >= 0) {
                std::vector<uint8_t> bgra(canvas.size() * 4);
                for (size_t k = 0; k < canvas.size(); ++k) {
                    const uint32_t c = S.pic->color(size_t(p26), canvas[k]);
                    bgra[k * 4] = uint8_t(c);
                    bgra[k * 4 + 1] = uint8_t(c >> 8);
                    bgra[k * 4 + 2] = uint8_t(c >> 16);
                    bgra[k * 4 + 3] = 255;
                }
                paint_bgra(dc, bgra, BmpSceneDoc::kCanvasW, BmpSceneDoc::kCanvasH, kSceneZoom);
                const bmp::SceneFrame& fr = S.sc->scene(size_t(S.s_sel)).frames[size_t(S.s_frame)];
                HGDIOBJ ob = SelectObject(dc, GetStockObject(NULL_BRUSH));
                HPEN white = CreatePen(PS_SOLID, 1, RGB(255, 255, 255)), red = CreatePen(PS_SOLID, 2, RGB(255, 40, 40));
                HGDIOBJ op = SelectObject(dc, white);
                Rectangle(dc, fr.camera_x * kSceneZoom, fr.camera_y * kSceneZoom, (fr.camera_x + BmpSceneDoc::kWindowW) * kSceneZoom, (fr.camera_y + BmpSceneDoc::kWindowH) * kSceneZoom);
                SelectObject(dc, red);
                if (bmp::SceneObject* o = scene_object()) {
                    int x, y, ow, oh;
                    BmpSceneDoc::object_rect(*o, x, y, ow, oh);
                    Rectangle(dc, x * kSceneZoom - 1, y * kSceneZoom - 1, (x + ow) * kSceneZoom + 1, (y + oh) * kSceneZoom + 1);
                }
                SelectObject(dc, op);
                SelectObject(dc, ob);
                DeleteObject(white);
                DeleteObject(red);
            }
        }
        EndPaint(h, &ps);
        return 0;
    }
    if (m == WM_ERASEBKGND) return 1;
    if (m == WM_LBUTTONDOWN && scene_ok()) {
        const int px = GET_X_LPARAM(l) / kSceneZoom, py = GET_Y_LPARAM(l) / kSceneZoom;
        const bmp::SceneFrame& fr = S.sc->scene(size_t(S.s_sel)).frames[size_t(S.s_frame)];
        for (int j = int(bmp::kObjects) - 1; j >= 0; --j) {  // topmost object first (the last one is drawn last)
            int x, y, ow, oh;
            BmpSceneDoc::object_rect(fr.obj[size_t(j)], x, y, ow, oh);
            if (px >= x && px < x + ow && py >= y && py < y + oh) {
                S.s_obj = j;
                anchor_x = GET_X_LPARAM(l);
                anchor_y = GET_Y_LPARAM(l);
                orig_x = fr.obj[size_t(j)].x;
                orig_y = fr.obj[size_t(j)].y;
                SetCapture(h);
                ListView_SetItemState(S.s_objs, -1, 0, LVIS_SELECTED);
                ListView_SetItemState(S.s_objs, j, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
                scene_fill_edits();
                InvalidateRect(h, nullptr, FALSE);
                break;
            }
        }
        return 0;
    }
    if (m == WM_MOUSEMOVE && (w & MK_LBUTTON) && GetCapture() == h && scene_ok()) {
        if (bmp::SceneObject* o = scene_object()) {
            const int nx = std::clamp(orig_x + (GET_X_LPARAM(l) - anchor_x) / kSceneZoom, 0, 1000), ny = std::clamp(orig_y + (GET_Y_LPARAM(l) - anchor_y) / kSceneZoom, 0, 255);
            if (o->sprite < 1000 && (nx != o->x || ny != o->y)) {
                o->x = uint16_t(nx);
                o->y = uint8_t(ny);
                scene_fill_edits();
                InvalidateRect(h, nullptr, FALSE);
                InvalidateRect(S.s_objs, nullptr, FALSE);
                update_title();
            }
        }
        return 0;
    }
    if (m == WM_LBUTTONUP) {
        ReleaseCapture();
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

constexpr int kSheetZoom = 2;

LRESULT CALLBACK sheet_proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    const int p27 = S.pic ? S.pic->index_of_id(27) : -1;
    if (m == WM_PAINT) {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        RECT rc;
        GetClientRect(h, &rc);
        FillRect(dc, &rc, GetSysColorBrush(COLOR_BTNFACE));
        if (p27 >= 0 && S.pic->readable(size_t(p27))) {
            std::vector<uint8_t> bgra = S.pic->export_bgra(size_t(p27));
            paint_bgra(dc, bgra, S.pic->width(size_t(p27)), S.pic->height(size_t(p27)), kSheetZoom);
            HPEN grid = CreatePen(PS_SOLID, 1, RGB(90, 90, 90)), red = CreatePen(PS_SOLID, 2, RGB(255, 40, 40));
            HGDIOBJ ob = SelectObject(dc, GetStockObject(NULL_BRUSH)), op = SelectObject(dc, grid);
            for (int cx = 0; cx < 24; ++cx)
                for (int cy = 0; cy < 7; ++cy) Rectangle(dc, cx * 12 * kSheetZoom, cy * 11 * kSheetZoom, (cx + 1) * 12 * kSheetZoom + 1, (cy + 1) * 11 * kSheetZoom + 1);
            if (bmp::SceneObject* o = scene_object(); o && o->sprite < 168) {
                SelectObject(dc, red);
                const int cx = o->sprite % 24, cy = o->sprite / 24;
                Rectangle(dc, cx * 12 * kSheetZoom, cy * 11 * kSheetZoom, (cx + 1) * 12 * kSheetZoom + 1, (cy + 1) * 11 * kSheetZoom + 1);
            }
            SelectObject(dc, op);
            SelectObject(dc, ob);
            DeleteObject(grid);
            DeleteObject(red);
        }
        EndPaint(h, &ps);
        return 0;
    }
    if (m == WM_ERASEBKGND) return 1;
    if (m == WM_LBUTTONDOWN && scene_ok()) {
        const int cx = GET_X_LPARAM(l) / (12 * kSheetZoom), cy = GET_Y_LPARAM(l) / (11 * kSheetZoom);
        if (cx >= 0 && cx < 24 && cy >= 0 && cy < 7)
            if (bmp::SceneObject* o = scene_object()) {
                o->sprite = uint16_t(cy * 24 + cx);
                scene_fill_edits();
                InvalidateRect(h, nullptr, FALSE);
                InvalidateRect(S.s_canvas, nullptr, FALSE);
                InvalidateRect(S.s_objs, nullptr, FALSE);
                update_title();
            }
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

void scene_select(long i) {
    scene_stop();
    S.s_sel = i;
    S.s_frame = 0;
    S.s_obj = 0;
    scene_refresh();
    if (scene_ok()) set_status(S.sc->name(size_t(i)) + ": " + S.sc->description(size_t(i)) + ", " + std::to_string(scene_frames()) + " Bilder");
}

void scene_command(int id) {
    if (!scene_ok()) return;
    const size_t i = size_t(S.s_sel);
    if (id == S_PLAY) {
        if (S.s_playing) {
            scene_stop();
        } else {
            if (size_t(S.s_frame) + 1 >= scene_frames()) S.s_frame = 0;
            S.s_playing = true;
            SetWindowTextW(S.s_play, L"Stopp");
            SetTimer(S.main, 1, 110, nullptr);  // the game shows about 9 pictures per second
        }
        scene_refresh();
        return;
    }
    scene_stop();
    bool ok = true;
    if (id == S_COPY) ok = S.sc->duplicate_frame(i, size_t(S.s_frame)) && (++S.s_frame, true);
    else if (id == S_DEL) ok = S.sc->delete_frame(i, size_t(S.s_frame));
    else if (id == S_APPLYOBJ) ok = S.sc->set_object(i, size_t(S.s_frame), size_t(S.s_obj), get_int(S.s_x), get_int(S.s_y), get_int(S.s_spr));
    else if (id == S_APPLYMISC) {
        ok = S.sc->set_camera(i, size_t(S.s_frame), get_int(S.s_cx), get_int(S.s_cy));
        for (size_t k = 0; ok && k < 4; ++k) ok = S.sc->set_sound(i, k, get_int(S.s_snd[k]));
        if (ok) ok = S.sc->set_author(i, narrow(get_text(S.s_author)));
    }
    set_status(ok ? "Übernommen (noch nicht gespeichert)" : S.sc->status());
    scene_refresh();
    ListView_RedrawItems(S.s_list, int(i), int(i));
    update_title();
}

// ---- sounds ---------------------------------------------------------------------------------------------------------

bool sound_ok() { return S.sn && S.t_sel >= 0 && size_t(S.t_sel) < S.sn->count(); }

void sound_update() {
    const bool ok = sound_ok();
    const bool music = ok && S.sn->is_music(size_t(S.t_sel));
    EnableWindow(S.t_play, ok && !music);
    for (HWND h : {S.t_export, S.t_replace, S.t_reset}) EnableWindow(h, ok);
    std::wstring t;
    if (ok) {
        t = widen(S.sn->info(size_t(S.t_sel)));
        if (!music) t += L". Im Spiel hat der Platz eine feste Länge und Abtastrate: ein neuer Ton wird darauf gebracht (zu lang = abgeschnitten, zu kurz = Stille).";
        else t += L". Wird als ganze Datei ersetzt; die Musik selbst (MIDI-ähnliche Befehle für den FM-Chip) lässt sich hier nicht bearbeiten.";
    }
    SetWindowTextW(S.t_info, t.c_str());
}

void sound_command(int id) {
    if (!S.sn) return;
    if (id == T_STOP) {
        PlaySoundW(nullptr, nullptr, 0);
        return;
    }
    if (!sound_ok()) return;
    const size_t i = size_t(S.t_sel);
    if (id == T_PLAY) {
        S.t_playing = S.sn->voice_wav(i);
        if (!PlaySoundW(reinterpret_cast<LPCWSTR>(S.t_playing.data()), nullptr, SND_MEMORY | SND_ASYNC | SND_NODEFAULT)) set_status("Der Ton lässt sich nicht abspielen");
    } else if (id == T_EXPORT) {
        const bool music = S.sn->is_music(i);
        std::wstring p = file_dialog(true, music ? L"CMF-Datei (*.cmf)\0*.cmf\0" : L"WAV-Datei (*.wav)\0*.wav\0", music ? L"cmf" : L"wav", widen(music ? "BM2TITLE" : "ton_" + std::to_string(i + 1)) + (music ? L".cmf" : L".wav"));
        if (p.empty()) return;
        const em::Bytes data = S.sn->file_bytes(i);
        HANDLE f = CreateFileW(p.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        DWORD wrote = 0;
        const bool ok = f != INVALID_HANDLE_VALUE && WriteFile(f, data.data(), DWORD(data.size()), &wrote, nullptr) && wrote == data.size();
        if (f != INVALID_HANDLE_VALUE) CloseHandle(f);
        set_status(ok ? "Datei gespeichert" : "Die Datei konnte nicht geschrieben werden");
    } else if (id == T_REPLACE) {
        const bool music = S.sn->is_music(i);
        std::wstring p = file_dialog(false, music ? L"CMF-Datei (*.cmf)\0*.cmf\0" : L"WAV-Datei (*.wav)\0*.wav\0", music ? L"cmf" : L"wav", L"");
        if (p.empty()) return;
        PlaySoundW(nullptr, nullptr, 0);
        try {
            const em::Bytes data = em::read_file(fs::path(p));
            const bool ok = music ? S.sn->replace_music(data) : S.sn->replace_voice_from_wav(i, data);
            set_status(ok ? S.sn->status() + " (noch nicht gespeichert)" : S.sn->status());
        } catch (const std::exception& e) {
            set_status(std::string("Die Datei konnte nicht gelesen werden: ") + e.what());
        }
    } else if (id == T_RESET) {
        PlaySoundW(nullptr, nullptr, 0);
        S.sn->reset(i);
    }
    sound_update();
    ListView_RedrawItems(S.t_list, int(i), int(i));
    update_title();
}

// ---- music notes (CMF) ---------------------------------------------------------------------------------------------------

std::wstring note_name(int n) {
    static const wchar_t* names[12] = {L"C", L"C#", L"D", L"D#", L"E", L"F", L"F#", L"G", L"G#", L"A", L"A#", L"B"};
    return std::to_wstring(n) + L" " + names[n % 12] + std::to_wstring(n / 12 - 1);
}

void music_times() {
    S.m_time.assign(S.cmf.events.size(), 0);
    uint64_t t = 0;
    for (size_t i = 0; i < S.cmf.events.size(); ++i) {
        t += S.cmf.events[i].delta;
        S.m_time[i] = t;
    }
}

// the changed music goes back into the sound document (Strg+S writes BM2TITLE.CMF)
void music_commit(const char* what) {
    if (!S.sn || !S.sn->replace_music(bmp::serialize_cmf(S.cmf))) {
        set_status("Die Musik lässt sich nicht übernehmen");
        return;
    }
    music_times();
    ListView_SetItemCountEx(S.m_events, int(S.cmf.events.size()), LVSICF_NOINVALIDATEALL);
    InvalidateRect(S.m_events, nullptr, FALSE);
    InvalidateRect(S.m_instr, nullptr, FALSE);
    set_status(std::string(what) + " (noch nicht gespeichert)");
    update_title();
}

void music_info() {
    if (!S.cmf_ok) {
        SetWindowTextW(S.m_info, L"Keine Titelmusik (SOUND\\BM2TITLE.CMF) gefunden.");
        return;
    }
    const double secs = double(S.cmf.total_ticks()) / std::max(1, S.cmf.ticks_per_second());
    wchar_t b[256];
    swprintf_s(b, L"%zu Instrumente, %zu Ereignisse, %llu Ticks bei %d Ticks je Sekunde = %.1f Sekunden. Die Musik ist für den FM-Chip (OPL2); hier gibt es keine Wiedergabe.",
        S.cmf.instruments.size(), S.cmf.events.size(), (unsigned long long)S.cmf.total_ticks(), S.cmf.ticks_per_second(), secs);
    SetWindowTextW(S.m_info, b);
}

void music_fill_edits() {
    const bool ev = S.cmf_ok && S.m_selev >= 0 && size_t(S.m_selev) < S.cmf.events.size();
    bool chan = false;
    if (ev) {
        const bmp::CmfEvent& e = S.cmf.events[size_t(S.m_selev)];
        chan = e.is_channel();
        SetWindowTextW(S.m_delta, std::to_wstring(e.delta).c_str());
        SetWindowTextW(S.m_d1, chan && !e.data.empty() ? std::to_wstring(e.data[0]).c_str() : L"");
        SetWindowTextW(S.m_d2, chan && e.data.size() > 1 ? std::to_wstring(e.data[1]).c_str() : L"");
        EnableWindow(S.m_d2, chan && e.data.size() > 1);
    }
    EnableWindow(S.m_delta, ev);
    EnableWindow(S.m_d1, ev && chan);
    EnableWindow(S.m_applyev, ev);
    EnableWindow(S.m_delev, ev && !S.cmf.events[size_t(S.m_selev)].is_end());
    const bool ins = S.cmf_ok && S.m_selins >= 0 && size_t(S.m_selins) < S.cmf.instruments.size();
    for (int k = 0; k < 11; ++k) {
        EnableWindow(S.m_ins[k], ins);
        SetWindowTextW(S.m_ins[k], ins ? std::to_wstring(S.cmf.instruments[size_t(S.m_selins)][size_t(k)]).c_str() : L"");
    }
    EnableWindow(S.m_applyins, ins);
    EnableWindow(S.m_tempo, S.cmf_ok);
    EnableWindow(S.m_applytempo, S.cmf_ok);
    EnableWindow(S.m_trans, S.cmf_ok);
    EnableWindow(S.m_applytrans, S.cmf_ok);
    if (S.cmf_ok) SetWindowTextW(S.m_tempo, std::to_wstring(S.cmf.ticks_per_second()).c_str());
}

void music_command(int id) {
    if (!S.cmf_ok) return;
    if (id == M_APPLYEV && S.m_selev >= 0) {
        bmp::CmfEvent& e = S.cmf.events[size_t(S.m_selev)];
        const int delta = get_int(S.m_delta), d1 = get_int(S.m_d1), d2 = e.data.size() > 1 ? get_int(S.m_d2) : 0;
        if (delta < 0 || delta > 0x0FFFFFFF || (e.is_channel() && (d1 < 0 || d1 > 127 || d2 < 0 || d2 > 127))) {
            set_status("Delta 0 bis 268435455, Werte 0 bis 127");
            return;
        }
        if (uint32_t(delta) != e.delta) {
            e.delta = uint32_t(delta);
            e.delta_raw.clear();
        }
        if (e.is_channel()) {
            e.data[0] = uint8_t(d1);
            if (e.data.size() > 1) e.data[1] = uint8_t(d2);
        }
        music_commit("Ereignis übernommen");
        music_fill_edits();
    } else if (id == M_DELEV && S.m_selev >= 0 && size_t(S.m_selev) + 1 < S.cmf.events.size()) {
        const size_t i = size_t(S.m_selev);
        // the next event keeps its time: it takes over the delta; if it relied on running status it now needs its status byte
        S.cmf.events[i + 1].delta += S.cmf.events[i].delta;
        S.cmf.events[i + 1].delta_raw.clear();
        S.cmf.events.erase(S.cmf.events.begin() + long(i));
        music_commit("Ereignis gelöscht");
        music_info();
        music_fill_edits();
    } else if (id == M_APPLYTEMPO) {
        const int t = get_int(S.m_tempo);
        if (t < 1 || t > 65535) {
            set_status("Ticks je Sekunde 1 bis 65535 (Original: 96)");
            return;
        }
        S.cmf.set_ticks_per_second(t);
        music_commit("Tempo übernommen");
        music_info();
    } else if (id == M_APPLYTRANS) {
        const int semis = get_int(S.m_trans, 0);
        if (semis < -48 || semis > 48 || semis == 0) {
            set_status("Transponieren um -48 bis 48 Halbtöne (nicht 0)");
            return;
        }
        for (const bmp::CmfEvent& e : S.cmf.events)
            if (e.is_channel() && (e.type() == 8 || e.type() == 9) && (e.data[0] + semis < 0 || e.data[0] + semis > 127)) {
                set_status("Eine Note würde den Bereich 0 bis 127 verlassen");
                return;
            }
        for (bmp::CmfEvent& e : S.cmf.events)
            if (e.is_channel() && (e.type() == 8 || e.type() == 9)) e.data[0] = uint8_t(e.data[0] + semis);
        music_commit("Transponiert");
        music_fill_edits();
    } else if (id == M_APPLYINS && S.m_selins >= 0) {
        for (int k = 0; k < 11; ++k) {
            const int v = get_int(S.m_ins[k]);
            if (v < 0 || v > 255) {
                set_status("Instrumentwerte 0 bis 255");
                return;
            }
            S.cmf.instruments[size_t(S.m_selins)][size_t(k)] = uint8_t(v);
        }
        music_commit("Instrument übernommen");
    }
}

// ---- save game values ---------------------------------------------------------------------------------------------------

BmpSaveDoc::Table gv_table() {
    switch (std::max<LRESULT>(0, SendMessageW(S.g_mode, CB_GETCURSEL, 0, 0))) {
    case 0: return BmpSaveDoc::Table::Manager;
    case 1: return BmpSaveDoc::Table::Club;
    case 2: return BmpSaveDoc::Table::Player;
    default: return BmpSaveDoc::Table::Squad;
    }
}
size_t gv_sub() { return size_t(std::max<LRESULT>(0, SendMessageW(S.g_sub, CB_GETCURSEL, 0, 0))); }

void gv_fill_edits() {
    const auto& fd = BmpSaveDoc::fields(gv_table());
    const bool ok = sv_ok() && S.g_sel >= 0 && size_t(S.g_sel) < BmpSaveDoc::rows(gv_table());
    for (size_t k = 0; k < 24; ++k) {
        const bool used = k < fd.size();
        ShowWindow(S.g_edit[k], used ? SW_SHOW : SW_HIDE);
        ShowWindow(S.g_lbl[k], used ? SW_SHOW : SW_HIDE);
        if (!used) continue;
        SetWindowTextW(S.g_lbl[k], widen(fd[k].name).c_str());
        EnableWindow(S.g_edit[k], ok);
        SetWindowTextW(S.g_edit[k], ok ? std::to_wstring(S.sv->field(gv_table(), size_t(S.g_sel), k, gv_sub())).c_str() : L"");
    }
    EnableWindow(S.g_apply, ok);
}

void gv_rebuild() {
    S.g_sel = -1;
    const auto t = gv_table();
    const auto& fd = BmpSaveDoc::fields(t);
    EnableWindow(S.g_sub, t == BmpSaveDoc::Table::Squad && sv_ok());
    ShowWindow(S.g_sub, t == BmpSaveDoc::Table::Squad ? SW_SHOW : SW_HIDE);
    const wchar_t* heads[4] = {L"Wert 1", L"Wert 2", L"Wert 3", L"Wert 4"};
    for (int c = 0; c < 4; ++c) {
        std::wstring h = size_t(c) < fd.size() ? widen(fd[size_t(c)].name) : heads[c];
        LVCOLUMNW col{LVCF_TEXT};
        col.pszText = h.data();
        ListView_SetColumn(S.g_list, c + 2, &col);
    }
    ListView_SetItemCountEx(S.g_list, sv_ok() ? int(BmpSaveDoc::rows(t)) : 0, 0);
    InvalidateRect(S.g_list, nullptr, TRUE);
    gv_fill_edits();
    if (sv_ok() && BmpSaveDoc::rows(t) > 0) select_row(S.g_list, t == BmpSaveDoc::Table::Player ? 1 : 0);
    SetWindowTextW(S.g_info, sv_ok() ? L"Zeile wählen, Zahlen ändern, „Übernehmen“. Die Werte stammen aus der Beschreibung des Spielstands im Port bundesliga-manager-rs; der Editor prüft nur den Zahlenbereich, nicht den Sinn."
                                    : L"Noch kein Spielstand geöffnet (Seite „Spielstand“ → „Spielstand öffnen“).");
}

void gv_apply() {
    if (!sv_ok() || S.g_sel < 0) return;
    const auto t = gv_table();
    const auto& fd = BmpSaveDoc::fields(t);
    bool ok = true;
    for (size_t k = 0; ok && k < fd.size(); ++k) {
        const std::wstring s = get_text(S.g_edit[k]);
        wchar_t* end = nullptr;
        const long long v = wcstoll(s.c_str(), &end, 10);
        if (s.empty() || *end) {
            set_status(std::string(fd[k].name) + ": bitte eine ganze Zahl eingeben");
            return;
        }
        if (v != S.sv->field(t, size_t(S.g_sel), k, gv_sub())) ok = S.sv->set_field(t, size_t(S.g_sel), k, v, gv_sub());
    }
    set_status(ok ? "Werte übernommen (noch nicht gespeichert)" : S.sv->status());
    gv_fill_edits();
    InvalidateRect(S.g_list, nullptr, FALSE);
    update_title();
}

// ---- fonts (in BMP.EXE) -----------------------------------------------------------------------------------------------

constexpr int kFontZoom = 18;
// the game shows the German umlauts from these ASCII slots; the sample text uses them directly
const char* kFontSample = "Bundesliga Manager Professional: Tore, Punkte, Gelb-Rote Karten 0123456789 [\\] {|} ~";

size_t font_index() { return size_t(std::max<LRESULT>(0, SendMessageW(S.f_font, CB_GETCURSEL, 0, 0))); }

void font_info() {
    std::wstring t;
    if (S.fnt && S.fnt->count() && S.f_ch >= 0) {
        const size_t f = font_index();
        t = widen(S.fnt->name(f)) + L": Zeichen " + widen(BmpFontDoc::char_label(S.f_ch)) + L", " + std::to_wstring(S.fnt->width(f, S.f_ch)) + L" x " + std::to_wstring(S.fnt->height(f)) + L" Pixel. ";
        if (!S.fnt->glyph_editable(f, S.f_ch)) t += L"Dieses Zeichen liegt in einem gepackten Lauf der EXE und lässt sich nicht ändern. ";
        const int sh = S.fnt->shared_with(f, S.f_ch);
        if (sh >= 0) t += L"Das Zeichen teilt sich sein Bild mit " + widen(BmpFontDoc::char_label(sh)) + L" (Änderungen gelten für beide). ";
        t += L"Klick = Pixel setzen, Rechtsklick = löschen. Breite und Lage der Zeichen bleiben.";
    } else if (S.fnt) {
        t = widen(S.fnt->status());
    }
    SetWindowTextW(S.f_info, t.c_str());
}

LRESULT CALLBACK font_canvas_proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_PAINT) {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        RECT rc;
        GetClientRect(h, &rc);
        FillRect(dc, &rc, GetSysColorBrush(COLOR_BTNFACE));
        if (S.fnt && S.fnt->count() && S.f_ch >= 0) {
            const size_t f = font_index();
            const int gw = S.fnt->width(f, S.f_ch), gh = S.fnt->height(f);
            HPEN grid = CreatePen(PS_SOLID, 1, RGB(200, 200, 200));
            HGDIOBJ old = SelectObject(dc, grid);
            for (int y = 0; y < gh; ++y)
                for (int x = 0; x < gw; ++x) {
                    HBRUSH b = CreateSolidBrush(S.fnt->pixel(f, S.f_ch, x, y) ? RGB(20, 20, 60) : RGB(245, 245, 245));
                    HGDIOBJ ob = SelectObject(dc, b);
                    Rectangle(dc, x * kFontZoom, y * kFontZoom, (x + 1) * kFontZoom + 1, (y + 1) * kFontZoom + 1);
                    SelectObject(dc, ob);
                    DeleteObject(b);
                }
            // the baseline: descent rows lie below it
            HPEN base = CreatePen(PS_SOLID, 2, RGB(220, 60, 60));
            SelectObject(dc, base);
            const int by = (gh - S.fnt->descent(f)) * kFontZoom;
            MoveToEx(dc, 0, by, nullptr);
            LineTo(dc, gw * kFontZoom + 1, by);
            SelectObject(dc, old);
            DeleteObject(grid);
            DeleteObject(base);
        }
        EndPaint(h, &ps);
        return 0;
    }
    if (m == WM_ERASEBKGND) return 1;
    if ((m == WM_LBUTTONDOWN || m == WM_RBUTTONDOWN || (m == WM_MOUSEMOVE && (w & (MK_LBUTTON | MK_RBUTTON)))) && S.fnt && S.fnt->count() && S.f_ch >= 0) {
        const size_t f = font_index();
        const bool on = m == WM_LBUTTONDOWN || (m == WM_MOUSEMOVE && (w & MK_LBUTTON));
        const int x = GET_X_LPARAM(l) / kFontZoom, y = GET_Y_LPARAM(l) / kFontZoom;
        if (x >= 0 && y >= 0 && x < S.fnt->width(f, S.f_ch) && y < S.fnt->height(f)) {
            if (S.fnt->set_pixel(f, S.f_ch, x, y, on)) {
                InvalidateRect(h, nullptr, FALSE);
                InvalidateRect(S.f_sample, nullptr, FALSE);
                update_title();
            } else {
                set_status(S.fnt->status());
            }
        }
        if (m == WM_LBUTTONDOWN || m == WM_RBUTTONDOWN) SetCapture(h);
        return 0;
    }
    if (m == WM_LBUTTONUP || m == WM_RBUTTONUP) {
        ReleaseCapture();
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

LRESULT CALLBACK font_sample_proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_PAINT) {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        RECT rc;
        GetClientRect(h, &rc);
        FillRect(dc, &rc, GetSysColorBrush(COLOR_BTNFACE));
        if (S.fnt && S.fnt->count()) {
            const size_t f = font_index();
            const int gh = S.fnt->height(f), z = 2;
            const int lw = rc.right / z + 2;
            std::vector<uint8_t> line(size_t(lw) * size_t(gh) * 4, 0);
            for (size_t k = 0; k < line.size(); k += 4) line[k] = line[k + 1] = line[k + 2] = 0xE8, line[k + 3] = 255;
            int x = 2;
            for (const char* p = kFontSample; *p; ++p) {
                const int ch = static_cast<unsigned char>(*p);
                const int gw = S.fnt->width(f, ch);
                for (int yy = 0; yy < gh; ++yy)
                    for (int xx = 0; xx < gw && x + xx < lw; ++xx)
                        if (S.fnt->pixel(f, ch, xx, yy)) {
                            uint8_t* d = &line[(size_t(yy) * size_t(lw) + size_t(x + xx)) * 4];
                            d[0] = 0x3c;
                            d[1] = 0x14;
                            d[2] = 0x14;
                        }
                x += gw;
            }
            paint_bgra(dc, line, lw, gh, z);
        }
        EndPaint(h, &ps);
        return 0;
    }
    if (m == WM_ERASEBKGND) return 1;
    return DefWindowProcW(h, m, w, l);
}

void font_select_font() {
    S.f_ch = -1;
    ListView_SetItemCountEx(S.f_list, S.fnt && S.fnt->count() ? BmpFontDoc::kGlyphs : 0, 0);
    InvalidateRect(S.f_list, nullptr, TRUE);
    InvalidateRect(S.f_canvas, nullptr, TRUE);
    InvalidateRect(S.f_sample, nullptr, TRUE);
    if (S.fnt && S.fnt->count()) {
        ListView_SetItemState(S.f_list, -1, 0, LVIS_SELECTED | LVIS_FOCUSED);
        ListView_SetItemState(S.f_list, 33 - BmpFontDoc::kFirst, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
    }
    font_info();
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
    vis({S.s_list, S.s_track, S.s_framelbl, S.s_play, S.s_copy, S.s_del, S.s_canvas, S.s_sheet, S.s_objs, S.s_x, S.s_y, S.s_spr, S.s_applyobj, S.s_cx, S.s_cy, S.s_snd[0], S.s_snd[1], S.s_snd[2],
         S.s_snd[3], S.s_author, S.s_applymisc, S.s_l[0], S.s_l[1], S.s_l[2], S.s_l[3], S.s_l[4], S.s_l[5], S.s_l[6], S.s_l[7], S.s_l[8], S.s_l[9]}, page == 5);
    vis({S.t_list, S.t_play, S.t_stop, S.t_export, S.t_replace, S.t_reset, S.t_info}, page == 6);
    vis({S.f_font, S.f_list, S.f_canvas, S.f_sample, S.f_info}, page == 7);
    {
        std::vector<HWND> mw = {S.m_instr, S.m_events, S.m_delta, S.m_d1, S.m_d2, S.m_applyev, S.m_delev, S.m_tempo, S.m_applytempo, S.m_trans, S.m_applytrans, S.m_applyins, S.m_info};
        for (HWND h : S.m_ins) mw.push_back(h);
        for (HWND h : S.m_l) mw.push_back(h);
        for (HWND h : mw) ShowWindow(h, page == 9 ? SW_SHOW : SW_HIDE);
    }
    vis({S.g_mode, S.g_list, S.g_apply, S.g_info}, page == 8);
    ShowWindow(S.g_sub, page == 8 && gv_table() == BmpSaveDoc::Table::Squad ? SW_SHOW : SW_HIDE);
    for (size_t k = 0; k < 24; ++k) {
        const bool used = page == 8 && k < BmpSaveDoc::fields(gv_table()).size();
        ShowWindow(S.g_edit[k], used ? SW_SHOW : SW_HIDE);
        ShowWindow(S.g_lbl[k], used ? SW_SHOW : SW_HIDE);
    }
    if (page != 5) scene_stop();
    if (page != 6) PlaySoundW(nullptr, nullptr, 0);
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
    } else if (page == 9) {
        MoveWindow(S.m_info, 4, top, W - 8, 20, TRUE);
        MoveWindow(S.m_instr, 4, top + 26, 560, 280, TRUE);
        const int rx = 576;
        MoveWindow(S.m_l[0], rx, top + 28, 200, 18, TRUE);
        for (int k = 0; k < 11; ++k) MoveWindow(S.m_ins[k], rx + (k % 6) * 90, top + 50 + (k / 6) * 28, 80, 22, TRUE);
        MoveWindow(S.m_l[1], rx, top + 110, 540, 36, TRUE);
        MoveWindow(S.m_applyins, rx, top + 150, 220, 26, TRUE);
        MoveWindow(S.m_l[2], rx, top + 190, 150, 18, TRUE);
        MoveWindow(S.m_tempo, rx + 150, top + 187, 70, 22, TRUE);
        MoveWindow(S.m_applytempo, rx + 230, top + 184, 160, 26, TRUE);
        MoveWindow(S.m_l[3], rx, top + 224, 150, 18, TRUE);
        MoveWindow(S.m_trans, rx + 150, top + 221, 70, 22, TRUE);
        MoveWindow(S.m_applytrans, rx + 230, top + 218, 200, 26, TRUE);
        MoveWindow(S.m_l[4], rx, top + 252, W - rx - 8, 54, TRUE);
        const int y = top + 316;
        MoveWindow(S.m_events, 4, y, 760, top + ah - y - 4, TRUE);
        const int ex = 776;
        MoveWindow(S.m_l[5], ex, y + 3, 50, 18, TRUE);
        MoveWindow(S.m_delta, ex + 50, y, 80, 22, TRUE);
        MoveWindow(S.m_l[6], ex, y + 31, 50, 18, TRUE);
        MoveWindow(S.m_d1, ex + 50, y + 28, 50, 22, TRUE);
        MoveWindow(S.m_d2, ex + 106, y + 28, 50, 22, TRUE);
        MoveWindow(S.m_applyev, ex, y + 62, 160, 26, TRUE);
        MoveWindow(S.m_delev, ex, y + 94, 160, 26, TRUE);
        MoveWindow(S.m_l[7], ex, y + 130, W - ex - 8, 110, TRUE);
    } else if (page == 8) {
        MoveWindow(S.g_mode, 4, top, 200, 200, TRUE);
        MoveWindow(S.g_sub, 212, top, 200, 200, TRUE);
        MoveWindow(S.g_list, 4, top + 30, 560, ah - 30, TRUE);
        const int rx = 576;
        for (size_t k = 0; k < 24; ++k) {
            MoveWindow(S.g_lbl[k], rx, top + 4 + int(k) * 25 + 3, W - rx - 90, 18, TRUE);
            MoveWindow(S.g_edit[k], W - 86, top + 4 + int(k) * 25, 80, 22, TRUE);
        }
        MoveWindow(S.g_apply, rx, top + 4 + 24 * 25 + 4, 140, 28, TRUE);
        MoveWindow(S.g_info, rx + 150, top + 4 + 24 * 25 + 2, W - rx - 156, 34, TRUE);
    } else if (page == 7) {
        MoveWindow(S.f_font, 4, top, 220, 200, TRUE);
        MoveWindow(S.f_list, 4, top + 28, 220, ah - 28, TRUE);
        MoveWindow(S.f_sample, 234, top, W - 240, 60, TRUE);
        MoveWindow(S.f_canvas, 234, top + 70, 24 * kFontZoom + 2, 16 * kFontZoom + 2, TRUE);
        MoveWindow(S.f_info, 234, top + 70 + 16 * kFontZoom + 12, W - 240, 80, TRUE);
    } else if (page == 6) {
        MoveWindow(S.t_list, 4, top, W - 8, 200, TRUE);
        MoveWindow(S.t_play, 4, top + 210, 110, 28, TRUE);
        MoveWindow(S.t_stop, 120, top + 210, 90, 28, TRUE);
        MoveWindow(S.t_export, 226, top + 210, 190, 28, TRUE);
        MoveWindow(S.t_replace, 422, top + 210, 210, 28, TRUE);
        MoveWindow(S.t_reset, 638, top + 210, 130, 28, TRUE);
        MoveWindow(S.t_info, 4, top + 250, W - 8, 60, TRUE);
    } else if (page == 5) {
        const int x0 = 264;
        MoveWindow(S.s_list, 4, top, 250, ah, TRUE);
        MoveWindow(S.s_track, x0, top, 420, 28, TRUE);
        MoveWindow(S.s_framelbl, x0 + 430, top + 5, 130, 20, TRUE);
        MoveWindow(S.s_play, x0 + 566, top, 90, 26, TRUE);
        MoveWindow(S.s_copy, x0 + 662, top, 100, 26, TRUE);
        MoveWindow(S.s_del, x0 + 768, top, 100, 26, TRUE);
        MoveWindow(S.s_canvas, x0, top + 34, BmpSceneDoc::kCanvasW * kSceneZoom + 2, BmpSceneDoc::kCanvasH * kSceneZoom + 2, TRUE);
        const int y2 = top + 34 + BmpSceneDoc::kCanvasH * kSceneZoom + 8;
        MoveWindow(S.s_sheet, x0, y2, 288 * kSheetZoom + 2, 77 * kSheetZoom + 2, TRUE);
        const int rx = x0 + 288 * kSheetZoom + 14;
        MoveWindow(S.s_l[0], rx, y2 + 3, 50, 18, TRUE);
        MoveWindow(S.s_cx, rx + 54, y2, 46, 22, TRUE);
        MoveWindow(S.s_cy, rx + 104, y2, 46, 22, TRUE);
        MoveWindow(S.s_l[1], rx, y2 + 30, 60, 18, TRUE);
        for (int k = 0; k < 4; ++k) MoveWindow(S.s_snd[k], rx + 64 + k * 50, y2 + 27, 46, 22, TRUE);
        MoveWindow(S.s_l[2], rx, y2 + 57, 50, 18, TRUE);
        MoveWindow(S.s_author, rx + 54, y2 + 54, 150, 22, TRUE);
        MoveWindow(S.s_applymisc, rx, y2 + 84, 260, 26, TRUE);
        MoveWindow(S.s_l[3], rx, y2 + 116, 285, 54, TRUE);
        const int y3 = y2 + 77 * kSheetZoom + 8;
        MoveWindow(S.s_objs, x0, y3, 330, std::max(80, top + ah - y3), TRUE);
        MoveWindow(S.s_l[4], x0 + 346, y3 + 3, 20, 18, TRUE);
        MoveWindow(S.s_x, x0 + 368, y3, 60, 22, TRUE);
        MoveWindow(S.s_l[5], x0 + 438, y3 + 3, 20, 18, TRUE);
        MoveWindow(S.s_y, x0 + 460, y3, 50, 22, TRUE);
        MoveWindow(S.s_l[6], x0 + 520, y3 + 3, 44, 18, TRUE);
        MoveWindow(S.s_spr, x0 + 566, y3, 60, 22, TRUE);
        MoveWindow(S.s_applyobj, x0 + 346, y3 + 30, 180, 26, TRUE);
        MoveWindow(S.s_l[7], x0 + 346, y3 + 64, 520, 54, TRUE);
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
    if (S.sc && S.sc->dirty()) {
        ok = S.sc->save() && ok;
        msg += S.sc->status() + "  ";
    }
    if (S.sn && S.sn->dirty()) {
        ok = S.sn->save() && ok;
        msg += S.sn->status() + "  ";
    }
    if (S.fnt && S.fnt->dirty()) {
        ok = S.fnt->save() && ok;
        msg += S.fnt->status() + "  ";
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
        else if (id >= T_PLAY && id <= T_RESET) sound_command(id);
        else if ((id == G_MODE || id == G_SUB) && code == CBN_SELCHANGE) { gv_rebuild(); layout(); }
        else if (id == G_APPLY) gv_apply();
        else if (id == M_APPLYEV || id == M_DELEV || id == M_APPLYTEMPO || id == M_APPLYTRANS || id == M_APPLYINS) music_command(id);
        else if (id == F_FONT && code == CBN_SELCHANGE) font_select_font();
        else if (id == S_PLAY || id == S_COPY || id == S_DEL || id == S_APPLYOBJ || id == S_APPLYMISC) scene_command(id);
        return 0;
    }
    case WM_HSCROLL:
        if (reinterpret_cast<HWND>(l) == S.s_track && scene_ok()) {
            scene_stop();
            S.s_frame = int(SendMessageW(S.s_track, TBM_GETPOS, 0, 0));
            scene_refresh();
        }
        return 0;
    case WM_TIMER:
        if (w == 1) {
            if (size_t(S.s_frame) + 1 >= scene_frames()) {
                scene_stop();
            } else {
                ++S.s_frame;
                scene_refresh();
            }
        }
        return 0;
    case WM_NULL: {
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
                } else if (nm->hwndFrom == S.m_instr && S.cmf_ok && r < S.cmf.instruments.size()) {
                    t = c == 0 ? std::to_wstring(r + 1) : std::to_wstring(S.cmf.instruments[r][size_t(c - 1)]);
                } else if (nm->hwndFrom == S.m_events && S.cmf_ok && r < S.cmf.events.size() && r < S.m_time.size()) {
                    const bmp::CmfEvent& e = S.cmf.events[r];
                    wchar_t b[40];
                    if (c == 0) t = std::to_wstring(r + 1);
                    else if (c == 1) t = std::to_wstring(S.m_time[r]);
                    else if (c == 2) t = std::to_wstring(e.delta);
                    else if (c == 3) t = e.is_channel() ? std::to_wstring(e.channel()) : L"";
                    else if (c == 4) {
                        if (e.is_channel()) {
                            const int ty = e.type();
                            t = ty == 8 || (ty == 9 && e.data[1] == 0) ? L"Note aus" : ty == 9 ? L"Note an" : ty == 0xB ? L"Controller" : ty == 0xC ? L"Programm" : ty == 0xA ? L"Aftertouch" : ty == 0xD ? L"Kanaldruck" : L"Tonhöhe";
                        } else {
                            swprintf_s(b, e.is_end() ? L"Ende der Spur" : L"System (%02X)", e.status);
                            t = b;
                        }
                    } else if (c == 5) t = e.is_channel() && !e.data.empty() ? ((e.type() == 8 || e.type() == 9) ? note_name(e.data[0]) : std::to_wstring(e.data[0])) : L"";
                    else t = e.is_channel() && e.data.size() > 1 ? std::to_wstring(e.data[1]) : L"";
                } else if (nm->hwndFrom == S.g_list && sv_ok() && r < BmpSaveDoc::rows(gv_table())) {
                    const auto tb = gv_table();
                    const auto& fd = BmpSaveDoc::fields(tb);
                    if (c == 0) t = std::to_wstring(r + (tb == BmpSaveDoc::Table::Squad ? 1 : 0));
                    else if (c == 1) t = widen(S.sv->row_label(tb, r, gv_sub()));
                    else if (size_t(c - 2) < fd.size()) t = std::to_wstring(S.sv->field(tb, r, size_t(c - 2), gv_sub()));
                } else if (nm->hwndFrom == S.f_list && S.fnt && S.fnt->count() && r < size_t(BmpFontDoc::kGlyphs)) {
                    const int ch = BmpFontDoc::kFirst + int(r);
                    t = c == 0 ? widen(BmpFontDoc::char_label(ch)) : c == 1 ? std::to_wstring(ch) : std::to_wstring(S.fnt->width(font_index(), ch)) + (S.fnt->glyph_editable(font_index(), ch) ? L"" : L" (fest)");
                } else if (nm->hwndFrom == S.t_list && S.sn && r < S.sn->count()) {
                    wchar_t b[32];
                    if (c == 0) t = widen(S.sn->name(r)) + (S.sn->changed(r) ? L" *" : L"");
                    else if (c == 1) t = S.sn->is_music(r) ? L"FM-Musik" : std::to_wstring(S.sn->rate(r)) + L" Hz";
                    else if (c == 2) {
                        if (S.sn->is_music(r)) t = L"-";
                        else {
                            swprintf_s(b, L"%.2f s", S.sn->seconds(r));
                            t = b;
                        }
                    } else t = std::to_wstring(S.sn->samples(r)) + (S.sn->is_music(r) ? L" Byte" : L" Werte");
                } else if (nm->hwndFrom == S.s_list && S.sc && r < S.sc->count()) {
                    t = c == 0 ? widen(S.sc->name(r)) + (S.sc->changed(r) ? L" *" : L"") : widen(S.sc->description(r));
                } else if (nm->hwndFrom == S.s_objs && scene_ok() && r < bmp::kObjects && size_t(S.s_frame) < scene_frames()) {
                    const bmp::SceneObject& o = S.sc->scene(size_t(S.s_sel)).frames[size_t(S.s_frame)].obj[r];
                    t = c == 0 ? std::to_wstring(r + 1) : c == 1 ? std::to_wstring(o.x) : c == 2 ? std::to_wstring(o.y) : std::to_wstring(o.sprite);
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
                } else if (nm->hwndFrom == S.m_instr) {
                    S.m_selins = lv->iItem;
                    music_fill_edits();
                } else if (nm->hwndFrom == S.m_events) {
                    S.m_selev = lv->iItem;
                    music_fill_edits();
                } else if (nm->hwndFrom == S.g_list) {
                    S.g_sel = lv->iItem;
                    gv_fill_edits();
                } else if (nm->hwndFrom == S.f_list) {
                    S.f_ch = BmpFontDoc::kFirst + lv->iItem;
                    InvalidateRect(S.f_canvas, nullptr, TRUE);
                    font_info();
                } else if (nm->hwndFrom == S.t_list) {
                    S.t_sel = lv->iItem;
                    sound_update();
                } else if (nm->hwndFrom == S.s_list) {
                    scene_select(lv->iItem);
                } else if (nm->hwndFrom == S.s_objs) {
                    S.s_obj = lv->iItem;
                    scene_fill_edits();
                    InvalidateRect(S.s_canvas, nullptr, FALSE);
                    InvalidateRect(S.s_sheet, nullptr, FALSE);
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
    wc.lpfnWndProc = scene_canvas_proc;
    wc.hCursor = LoadCursor(nullptr, IDC_SIZEALL);
    wc.lpszClassName = L"EddiBmpScene";
    RegisterClassExW(&wc);
    wc.lpfnWndProc = sheet_proc;
    wc.hCursor = LoadCursor(nullptr, IDC_HAND);
    wc.lpszClassName = L"EddiBmpSheet";
    RegisterClassExW(&wc);
    wc.lpfnWndProc = font_canvas_proc;
    wc.hCursor = LoadCursor(nullptr, IDC_CROSS);
    wc.lpszClassName = L"EddiBmpFontCanvas";
    RegisterClassExW(&wc);
    wc.lpfnWndProc = font_sample_proc;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.lpszClassName = L"EddiBmpFontSample";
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
    for (const wchar_t* t : {L"Vereine", L"Spieler", L"Spielstand", L"Bilder", L"Wappen", L"Torszenen", L"Töne", L"Schriften", L"Spielstand-Werte", L"Musik"}) {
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
    // music notes (the CMF of the sound document)
    S.m_instr = make_list(M_INSTR, {{L"Nr", 40}, {L"20m", 44}, {L"20c", 44}, {L"40m", 44}, {L"40c", 44}, {L"60m", 44}, {L"60c", 44}, {L"80m", 44}, {L"80c", 44}, {L"E0m", 44}, {L"E0c", 44}, {L"C0", 44}});
    S.m_events = make_list(M_EVENTS, {{L"Nr", 60}, {L"Zeit (Ticks)", 90}, {L"Delta", 60}, {L"Kanal", 56}, {L"Ereignis", 130}, {L"Wert 1", 100}, {L"Wert 2", 70}});
    S.m_info = make(L"STATIC", L"", SS_LEFT | SS_ENDELLIPSIS, M_INFO);
    const wchar_t* mlabels[8] = {L"Instrument (OPL-Registerwerte, Modulator m / Träger c)", L"Schreibweise: 20 = AM/Vibrato/Hüllkurve/Faktor, 40 = Lautstärke, 60 = Attack/Decay, 80 = Sustain/Release, E0 = Wellenform, C0 = Rückkopplung.",
                                 L"Tempo (Ticks/s)", L"Transponieren (Halbtöne)", L"Der Editor prüft nur die Zahlenbereiche. Die Noten (Ereignisse) einzeln: Zeile wählen, Delta (Ticks bis zum Ereignis) und Werte ändern. Löschen schiebt die Zeit auf das nächste Ereignis.",
                                 L"Delta", L"Wert 1/2", L"Bei Noten: Wert 1 = Tonhöhe (0 bis 127, 60 = C4), Wert 2 = Anschlagstärke (0 bei „Note an“ heißt „Note aus“). Bei Controllern: Nr. und Wert (0x66 = Marke, 0x67 = Schlagzeugmodus, 0x68/0x69 = Tonhöhenverschiebung); bei Programm: Instrument-Nr. (0 bis 11)."};
    for (int k = 0; k < 8; ++k) S.m_l[k] = make(L"STATIC", mlabels[k], SS_LEFT, M_L0 + k);
    for (int k = 0; k < 11; ++k) S.m_ins[k] = make(L"EDIT", L"", WS_BORDER | ES_NUMBER | WS_TABSTOP, M_INS0 + k);
    S.m_applyins = make(L"BUTTON", L"Instrument übernehmen", BS_PUSHBUTTON | WS_TABSTOP, M_APPLYINS);
    S.m_delta = make(L"EDIT", L"", WS_BORDER | ES_NUMBER | WS_TABSTOP, M_DELTA);
    S.m_d1 = make(L"EDIT", L"", WS_BORDER | ES_NUMBER | WS_TABSTOP, M_D1);
    S.m_d2 = make(L"EDIT", L"", WS_BORDER | ES_NUMBER | WS_TABSTOP, M_D2);
    S.m_applyev = make(L"BUTTON", L"Ereignis übernehmen", BS_PUSHBUTTON | WS_TABSTOP, M_APPLYEV);
    S.m_delev = make(L"BUTTON", L"Ereignis löschen", BS_PUSHBUTTON | WS_TABSTOP, M_DELEV);
    S.m_tempo = make(L"EDIT", L"", WS_BORDER | ES_NUMBER | WS_TABSTOP, M_TEMPO);
    S.m_applytempo = make(L"BUTTON", L"Tempo übernehmen", BS_PUSHBUTTON | WS_TABSTOP, M_APPLYTEMPO);
    S.m_trans = make(L"EDIT", L"", WS_BORDER | WS_TABSTOP, M_TRANS);
    S.m_applytrans = make(L"BUTTON", L"Alle Noten transponieren", BS_PUSHBUTTON | WS_TABSTOP, M_APPLYTRANS);
    // save game values
    S.g_mode = make(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_TABSTOP, G_MODE);
    for (const wchar_t* t : {L"Manager (4)", L"Vereine (200)", L"Spieler (151)", L"Kader (25 Plätze)"}) SendMessageW(S.g_mode, CB_ADDSTRING, 0, LPARAM(t));
    SendMessageW(S.g_mode, CB_SETCURSEL, 0, 0);
    S.g_sub = make(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_TABSTOP, G_SUB);
    for (const wchar_t* t : {L"Kader Manager 1", L"Kader Manager 2", L"Kader Manager 3", L"Kader Manager 4", L"Transferliste"}) SendMessageW(S.g_sub, CB_ADDSTRING, 0, LPARAM(t));
    SendMessageW(S.g_sub, CB_SETCURSEL, 0, 0);
    S.g_list = make_list(G_LIST, {{L"Nr", 44}, {L"Name", 170}, {L"Wert 1", 100}, {L"Wert 2", 100}, {L"Wert 3", 100}, {L"Wert 4", 100}});
    S.g_apply = make(L"BUTTON", L"Übernehmen", BS_PUSHBUTTON | WS_TABSTOP, G_APPLY);
    S.g_info = make(L"STATIC", L"", SS_LEFT, G_INFO);
    for (int k = 0; k < 24; ++k) {
        S.g_lbl[k] = make(L"STATIC", L"", SS_LEFT | SS_ENDELLIPSIS, G_LBL0 + k);
        S.g_edit[k] = make(L"EDIT", L"", WS_BORDER | ES_AUTOHSCROLL | WS_TABSTOP, G_EDIT0 + k);
    }
    // fonts
    S.fnt = std::make_unique<BmpFontDoc>(folder);
    S.fnt->load();
    S.f_font = make(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_TABSTOP, F_FONT);
    for (size_t i = 0; i < S.fnt->count(); ++i) {
        const std::wstring n = widen(S.fnt->name(i)) + L" (" + std::to_wstring(S.fnt->height(i)) + L" Pixel hoch)";
        SendMessageW(S.f_font, CB_ADDSTRING, 0, LPARAM(n.c_str()));
    }
    SendMessageW(S.f_font, CB_SETCURSEL, 1, 0);   // flow: the main font of the game
    S.f_list = make_list(F_LIST, {{L"Zeichen", 110}, {L"Code", 50}, {L"Breite", 70}});
    S.f_canvas = make(L"EddiBmpFontCanvas", L"", WS_BORDER, F_CANVAS);
    S.f_sample = make(L"EddiBmpFontSample", L"", WS_BORDER, F_SAMPLE);
    S.f_info = make(L"STATIC", L"", SS_LEFT, F_INFO);
    // sounds
    S.sn = std::make_unique<BmpSoundDoc>(folder);
    S.sn->load();
    S.t_list = make_list(T_LIST, {{L"Ton", 260}, {L"Abtastrate", 110}, {L"Dauer", 90}, {L"Größe", 130}});
    S.t_play = make(L"BUTTON", L"Abspielen", BS_PUSHBUTTON | WS_TABSTOP, T_PLAY);
    S.t_stop = make(L"BUTTON", L"Stopp", BS_PUSHBUTTON | WS_TABSTOP, T_STOP);
    S.t_export = make(L"BUTTON", L"Als Datei speichern…", BS_PUSHBUTTON | WS_TABSTOP, T_EXPORT);
    S.t_replace = make(L"BUTTON", L"Durch Datei ersetzen…", BS_PUSHBUTTON | WS_TABSTOP, T_REPLACE);
    S.t_reset = make(L"BUTTON", L"Auf Original", BS_PUSHBUTTON | WS_TABSTOP, T_RESET);
    S.t_info = make(L"STATIC", L"", SS_LEFT, T_INFO);
    ListView_SetItemCountEx(S.t_list, int(S.sn->count()), 0);
    // goal scenes
    S.sc = std::make_unique<BmpSceneDoc>(folder);
    S.sc->load();
    S.s_list = make_list(S_LIST, {{L"Datei", 70}, {L"Szene", 160}});
    S.s_track = make(TRACKBAR_CLASSW, L"", TBS_AUTOTICKS | WS_TABSTOP, S_TRACK);
    S.s_framelbl = make(L"STATIC", L"", SS_LEFT, S_FRAMELBL);
    S.s_play = make(L"BUTTON", L"Abspielen", BS_PUSHBUTTON | WS_TABSTOP, S_PLAY);
    S.s_copy = make(L"BUTTON", L"Bild kopieren", BS_PUSHBUTTON | WS_TABSTOP, S_COPY);
    S.s_del = make(L"BUTTON", L"Bild löschen", BS_PUSHBUTTON | WS_TABSTOP, S_DEL);
    S.s_canvas = make(L"EddiBmpScene", L"", WS_BORDER, S_CANVAS);
    S.s_sheet = make(L"EddiBmpSheet", L"", WS_BORDER, S_SHEET);
    S.s_objs = make_list(S_OBJS, {{L"Nr", 40}, {L"x", 70}, {L"y", 60}, {L"Figur", 70}});
    const wchar_t* labels[10] = {L"Kamera", L"Ton bei Bild", L"Autor", L"Kamera x, y = linke obere Ecke des sichtbaren Fensters (182 x 96). Ton bei Bild: Bild, bei dem der Ton 2, 3, 4, 5 beginnt (255 = nie).",
                                 L"x", L"y", L"Figur", L"Klick ins Bild wählt eine Figur, Ziehen verschiebt sie; ein Klick in die Figurentafel setzt die Figur 0 bis 167 (Mannschaft A: 0 bis 58, B: 59 bis 117, 118 bis 139 Schiedsrichter u. a., ab 142 Ball; 1000 und 1024 sind die Tore).", L"", L""};
    for (int k = 0; k < 10; ++k) S.s_l[k] = make(L"STATIC", labels[k], SS_LEFT, S_L0 + k);
    S.s_x = make(L"EDIT", L"", WS_BORDER | ES_NUMBER | WS_TABSTOP, S_X);
    S.s_y = make(L"EDIT", L"", WS_BORDER | ES_NUMBER | WS_TABSTOP, S_Y);
    S.s_spr = make(L"EDIT", L"", WS_BORDER | ES_NUMBER | WS_TABSTOP, S_SPR);
    S.s_applyobj = make(L"BUTTON", L"Figur übernehmen", BS_PUSHBUTTON | WS_TABSTOP, S_APPLYOBJ);
    S.s_cx = make(L"EDIT", L"", WS_BORDER | ES_NUMBER | WS_TABSTOP, S_CX);
    S.s_cy = make(L"EDIT", L"", WS_BORDER | ES_NUMBER | WS_TABSTOP, S_CY);
    for (int k = 0; k < 4; ++k) S.s_snd[k] = make(L"EDIT", L"", WS_BORDER | ES_NUMBER | WS_TABSTOP, S_SND0 + k);
    S.s_author = make(L"EDIT", L"", WS_BORDER | ES_AUTOHSCROLL | WS_TABSTOP, S_AUTHOR);
    S.s_applymisc = make(L"BUTTON", L"Kamera, Ton, Autor übernehmen", BS_PUSHBUTTON | WS_TABSTOP, S_APPLYMISC);
    ListView_SetItemCountEx(S.s_list, int(S.sc->count()), 0);
    scene_refresh();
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
    if (S.sc->count()) select_row(S.s_list, 0);
    if (S.sn->count()) select_row(S.t_list, 0);
    font_select_font();
    gv_rebuild();
    if (S.sn && S.sn->count() > BmpSoundDoc::kVoices) {   // the title music of the sound document
        try {
            S.cmf = bmp::parse_cmf(S.sn->file_bytes(BmpSoundDoc::kVoices));
            S.cmf_ok = true;
        } catch (const std::exception&) {
            S.cmf_ok = false;
        }
    }
    music_times();
    ListView_SetItemCountEx(S.m_instr, S.cmf_ok ? int(S.cmf.instruments.size()) : 0, 0);
    ListView_SetItemCountEx(S.m_events, S.cmf_ok ? int(S.cmf.events.size()) : 0, 0);
    if (S.cmf_ok) {
        select_row(S.m_instr, 0);
        select_row(S.m_events, 0);
    }
    music_info();
    music_fill_edits();
    {   // EDDI_BMP_SAVE=<file>: open this save game at start (used by the automated screenshots)
        wchar_t path[MAX_PATH];
        if (GetEnvironmentVariableW(L"EDDI_BMP_SAVE", path, MAX_PATH) > 0) {
            auto doc = std::make_unique<BmpSaveDoc>(fs::path(path));
            if (doc->load()) {
                S.sv = std::move(doc);
                SetWindowTextW(S.v_path, S.sv->file().wstring().c_str());
                sv_info();
                sv_rebuild();
                gv_rebuild();
            }
        }
    }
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
