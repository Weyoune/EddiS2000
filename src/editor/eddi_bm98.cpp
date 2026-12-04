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

#include "core/leagues.hpp"
#include "editor/bm98_db_doc.hpp"
#include "editor/bm98_gfx_doc.hpp"
#include "editor/bm98_save_doc.hpp"
#include "editor/bm98_all_doc.hpp"
#include "formats/bm98_allf.hpp"
#include "formats/binary.hpp"
#include "editor/bm98_font_doc.hpp"
#include "editor/bm98_pcx_doc.hpp"
#include "editor/bm98_wav_doc.hpp"
#include "editor/eddi_bm98_extra.hpp"
#include "editor/eddi_portrait_wizard.hpp"
#include "editor/eddi_crest_wizard.hpp"
#include "editor/eddi_texts.hpp"
#include "editor/ui_shell.hpp"
#include "editor/wic_util.hpp"

#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "uxtheme.lib")
#pragma comment(lib, "comdlg32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "winmm.lib")

namespace fs = std::filesystem;

namespace eddi::ui {
namespace {

enum {
    IDC_TAB = 4000, IDC_STATUS,
    N_TABLE = 4010, N_LIST, N_EDIT, N_APPLY, N_LABEL, N_LEAGUE, N_CREST, N_CRESTINFO, N_CRESTBTN, N_CRESTASSIGN,
    P_FILTER = 4020, P_LIST, P_NAME, P_POS, P_APPLY, P_LABEL1, P_LABEL2, P_PHOTO,
    G_LIST = 4030, G_CANVAS, G_ZOOM, G_PEN, G_FILL, G_PICK, G_COLOR, G_UNDO, G_REDO, G_EXPORT, G_IMPORT, G_RESET, G_INFO, G_SWATCH,
    V_OPEN = 4040, V_PATH, V_INFO, V_MGR, V_CASH, V_LIMIT, V_DAY, V_APPLY, V_POOL, V_LIST, V_NAME, V_NAMEAPPLY, V_L1, V_L2, V_L3, V_L4, V_L5,
    W_FOLDER = 4060, W_LIST, W_PLAY, W_STOP, W_EXPORT, W_REPLACE, W_INFO,
    X_LIST = 4070, X_PIC, X_EXPORT, X_IMPORT, X_RESET, X_INFO, X_WIZARD,
    Y_LIST = 4080, Y_PIC, Y_EXPORT, Y_IMPORT, Y_RESET, Y_INFO, Y_FOLDER, Y_CREST,
    Z_FILE = 4090, Z_LIST, Z_CANVAS, Z_COLOR, Z_EXPORT, Z_IMPORT, Z_RESET, Z_INFO, Z_SAMPLE,
    
};

Shell G;   // the common window frame (menu, toolbar, tabs, status bar)

HBRUSH dark_brush() {
    static HBRUSH b = CreateSolidBrush(kPanelDark);   // the dark picture background of the OpenEM editor
    return b;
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
    HWND n_table{}, n_list{}, n_edit{}, n_apply{}, n_label{}, n_crest{}, n_crestinfo{}, n_crestbtn{}, n_crestassign{};
    int crest_no = -1;   // crest number of the selected club (-1: none)
    std::vector<uint8_t> crest_bgra;   // the crest of the selected club (BGRA, key colour = alpha 0)
    int crest_w = 0, crest_h = 0;
    long n_sel = -1;      // selected row of the names list (row -> id through n_rows)
    HWND n_league{};
    std::vector<size_t> n_rows;
    // players page
    HWND p_filter{}, p_list{}, p_name{}, p_pos{}, p_apply{}, p_photo{}, p_labels[2]{};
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
    // savegame page (game.97)
    std::unique_ptr<Bm98SaveDoc> sv;
    HWND v_open{}, v_path{}, v_info{}, v_mgr{}, v_cash{}, v_limit{}, v_day{}, v_apply{}, v_pool{}, v_list{}, v_name{}, v_nameapply{}, v_l[5]{};
    long v_sel = -1;
    // sounds page (WAV files)
    std::unique_ptr<Bm98WavDoc> wav;
    HWND w_folder{}, w_list{}, w_play{}, w_stop{}, w_export{}, w_replace{}, w_info{};
    long w_sel = -1;
    // manager photos page
    std::unique_ptr<Bm98PcxDoc> pcx;
    HWND x_list{}, x_pic{}, x_export{}, x_import{}, x_reset{}, x_info{}, x_wiz{};
    long x_sel = -1;
    // icon sheets page
    std::unique_ptr<Bm98AllDoc> all;
    HWND y_folder{}, y_list{}, y_pic{}, y_export{}, y_import{}, y_reset{}, y_info{}, y_crest{};
    // fonts page
    std::unique_ptr<Bm98FontDoc> fnt;
    HWND z_file{}, z_list{}, z_canvas{}, z_color{}, z_export{}, z_import{}, z_reset{}, z_info{}, z_sample{};
    int z_ch = -1;
    std::vector<int> z_colors;
    long y_sel = -1;
    LRESULT y_cur = 0;  // folder shown in the list
    std::vector<uint8_t> y_bgra;
    int yw = 0, yh = 0;
    std::vector<uint8_t> x_bgra;
    int xw = 0, xh = 0;
};
State S;

void set_status(const std::string& s) { G.set_status(s); }

bool any_dirty() { return (S.db_ok && S.db->dirty()) || (S.gfx_ok && S.gfx->dirty()) || (S.sv && S.sv->dirty()) || (S.pcx && S.pcx->dirty()) || (S.all && S.all->dirty()) || (S.fnt && S.fnt->dirty()) || texts_dirty() || extra_dirty(); }

void update_title() { G.refresh(); }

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

// ---- savegame page ---------------------------------------------------------------------------------------------

bool sv_loaded() { return S.sv && S.sv->revision() > 0 && !S.sv->header_strings().empty(); }

void sv_enable(bool on) {
    for (HWND h : {S.v_mgr, S.v_cash, S.v_limit, S.v_day, S.v_apply, S.v_pool, S.v_list}) EnableWindow(h, on);
    EnableWindow(S.v_name, on && S.v_sel >= 0);
    EnableWindow(S.v_nameapply, on && S.v_sel >= 0);
}

void sv_fill_manager() {
    if (!sv_loaded()) return;
    size_t m = size_t(std::max<LRESULT>(0, SendMessageW(S.v_mgr, CB_GETCURSEL, 0, 0)));
    SetWindowTextW(S.v_cash, std::to_wstring(S.sv->cash(m)).c_str());
    SetWindowTextW(S.v_limit, std::to_wstring(S.sv->credit_limit(m)).c_str());
    SetWindowTextW(S.v_day, std::to_wstring(S.sv->day_counter()).c_str());
}

void sv_refresh_info() {
    if (!sv_loaded()) {
        SetWindowTextW(S.v_info, L"Noch kein Spielstand geöffnet. \"Spielstand öffnen\" wählt eine Datei game.97 aus dem Ordner SAVE\\SPIELn.");
        return;
    }
    std::string t;
    for (const auto& h : S.sv->header_strings()) t += h + " | ";
    t += "Datum im Spiel: " + S.sv->date_text() + "  |  menschliche Manager: " + std::to_string(S.sv->human_managers());
    if (!S.sv->checksum_ok()) t += "  |  PRÜFSUMME STIMMT NICHT";
    SetWindowTextW(S.v_info, widen(t).c_str());
}

void sv_rebuild_list() {
    S.v_sel = -1;
    size_t pool = size_t(std::max<LRESULT>(0, SendMessageW(S.v_pool, CB_GETCURSEL, 0, 0)));
    ListView_SetItemCountEx(S.v_list, sv_loaded() ? int(Bm98SaveDoc::name_count(pool)) : 0, 0);
    InvalidateRect(S.v_list, nullptr, TRUE);
    SetWindowTextW(S.v_name, L"");
    sv_enable(sv_loaded());
}

void sv_load(const fs::path& path);
void sv_open() {
    std::wstring init = (S.folder / "SAVE").wstring();
    wchar_t file[MAX_PATH] = L"game.97";
    OPENFILENAMEW o{sizeof o};
    o.hwndOwner = S.main;
    o.lpstrFilter = L"BM97/98-Spielstand (game.97)\0*.97\0Alle Dateien\0*.*\0";
    o.lpstrFile = file;
    o.nMaxFile = MAX_PATH;
    o.lpstrInitialDir = init.c_str();
    o.Flags = OFN_NOCHANGEDIR | OFN_FILEMUSTEXIST;
    if (!GetOpenFileNameW(&o)) return;
    sv_load(fs::path(file));
}

void sv_load(const fs::path& path) {
    if (S.sv && S.sv->dirty()) {
        int r = MessageBoxW(S.main, L"Der geöffnete Spielstand hat ungespeicherte Änderungen. Verwerfen?", L"EddiS2000", MB_YESNO | MB_ICONQUESTION);
        if (r != IDYES) return;
    }
    auto doc = std::make_unique<Bm98SaveDoc>(path);
    if (!doc->load()) {
        set_status(doc->status());
        MessageBoxW(S.main, widen(doc->status()).c_str(), L"EddiS2000", MB_OK | MB_ICONERROR);
        return;
    }
    S.sv = std::move(doc);
    SetWindowTextW(S.v_path, S.sv->file().wstring().c_str());
    SendMessageW(S.v_mgr, CB_SETCURSEL, 0, 0);
    sv_refresh_info();
    sv_fill_manager();
    sv_rebuild_list();
    set_status(S.sv->status());
    update_title();
}

bool sv_int(HWND e, long long lo, long long hi, long long& out) {
    std::wstring s = get_text(e);
    wchar_t* end = nullptr;
    long long v = wcstoll(s.c_str(), &end, 10);
    if (s.empty() || *end != 0 || v < lo || v > hi) return false;
    out = v;
    return true;
}

void sv_apply_values() {
    if (!sv_loaded()) return;
    size_t m = size_t(std::max<LRESULT>(0, SendMessageW(S.v_mgr, CB_GETCURSEL, 0, 0)));
    long long cash = 0, limit = 0, day = 0;
    if (!sv_int(S.v_cash, INT32_MIN, INT32_MAX, cash) || !sv_int(S.v_limit, INT32_MIN, INT32_MAX, limit) || !sv_int(S.v_day, 0, 20000, day)) {
        set_status("Bitte ganze Zahlen eingeben (Kasse und Kreditlimit 32 Bit, Tageszähler 0 bis 20000)");
        return;
    }
    bool ok = S.sv->set_cash(m, int32_t(cash)) && S.sv->set_credit_limit(m, int32_t(limit)) && S.sv->set_day_counter(uint32_t(day));
    set_status(ok ? "Werte übernommen (noch nicht gespeichert)" : S.sv->status());
    sv_refresh_info();
    update_title();
}

void sv_apply_name() {
    if (!sv_loaded() || S.v_sel < 0) return;
    size_t pool = size_t(std::max<LRESULT>(0, SendMessageW(S.v_pool, CB_GETCURSEL, 0, 0)));
    bool ok = S.sv->set_name(pool, size_t(S.v_sel), narrow(get_text(S.v_name)));
    set_status(ok ? "Name übernommen (noch nicht gespeichert)" : S.sv->status());
    InvalidateRect(S.v_list, nullptr, FALSE);
    sv_refresh_info();
    update_title();
}

// ---- names page ----------------------------------------------------------------------------------------------
void show_club_crest();
void layout();
void crest_wizard(int preselect = -1);
void assign_crest();
void portrait_wizard();
void player_photo_wizard();
constexpr int kPortraitCmd = 9190;   // menu Bearbeiten: portrait wizard

size_t names_pool() {
    static const size_t pools[] = {0, 2, 3, 4};
    int s = int(SendMessageW(S.n_table, CB_GETCURSEL, 0, 0));
    return pools[size_t(std::clamp(s, 0, 3))];
}

// ---- crest of the selected club -------------------------------------------------------------------------------
// Clubs 0..89 and 138..167 have their own crest: file number = (crest word at M3D.MAN + 78351 + 2 * club) & 0x1FF (checked on the pictures);
// the other clubs show a national flag, which is chosen elsewhere in the game. The 256 x 256 picture WAPPEN\nnnT.ALL is shown.
LRESULT CALLBACK crest_proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_PAINT) {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        RECT rc;
        GetClientRect(h, &rc);
        FillRect(dc, &rc, GetSysColorBrush(COLOR_BTNFACE));
        if (!S.crest_bgra.empty()) {
            BITMAPINFO bi{};
            bi.bmiHeader.biSize = sizeof bi.bmiHeader;
            bi.bmiHeader.biWidth = S.crest_w;
            bi.bmiHeader.biHeight = -S.crest_h;
            bi.bmiHeader.biPlanes = 1;
            bi.bmiHeader.biBitCount = 32;
            bi.bmiHeader.biCompression = BI_RGB;
            SetStretchBltMode(dc, HALFTONE);
            SetBrushOrgEx(dc, 0, 0, nullptr);
            StretchDIBits(dc, 0, 0, rc.right, rc.bottom, 0, 0, S.crest_w, S.crest_h, S.crest_bgra.data(), &bi, DIB_RGB_COLORS, SRCCOPY);
        }
        EndPaint(h, &ps);
        return 0;
    }
    if (m == WM_ERASEBKGND) return 1;
    return DefWindowProcW(h, m, w, l);
}

void show_club_crest() {
    S.crest_bgra.clear();
    S.crest_no = -1;
    std::wstring info;
    if (S.db_ok && names_pool() == 0 && S.n_sel >= 0 && size_t(S.n_sel) < S.n_rows.size()) {
        const size_t club = S.n_rows[size_t(S.n_sel)];
        const int n = S.db->crest_number(club);
        S.crest_no = n;
        if (n < 0) {
            info = L"Kein eigenes Wappen: dieser Verein zeigt im Spiel eine Landesflagge.";
        } else {
            char nm[40];
            std::snprintf(nm, sizeof nm, "%03dT.ALL", n);
            info = L"Wappen Nr. " + std::to_wstring(n) + L"\nWAPPEN\\" + widen(nm) + L" (großes Bild)\nWAPPEN\\W" + (n < 10 ? L"0" : L"") + std::to_wstring(n) + L".ALL (drehendes Wappen)\nÄndern: Seite \"Bilder (ALL)\" oder dort der Wappen-Assistent.";
            std::error_code ec;
            std::string wn = "W" + std::string(n < 10 ? "0" : "") + std::to_string(n) + ".ALL";
            if (!std::filesystem::exists(S.folder / "WAPPEN" / nm, ec) || !std::filesystem::exists(S.folder / "WAPPEN" / wn, ec))
                info = L"Wappen Nr. " + std::to_wstring(n) + L": dafür gibt es keine Bilddateien im Ordner WAPPEN – der Verein zeigt im Spiel kein Wappen.\nLösung: \"Anderes Wappen zuweisen…\" (vorhandenes wählen) oder \"Wappen-Assistent…\" (neues bauen).";
            try {
                auto pic = bm98::decode_allf(em::read_file(S.folder / "WAPPEN" / nm));
                if (pic.rgb565.present && pic.width > 0) {
                    S.crest_w = pic.width, S.crest_h = pic.height;
                    S.crest_bgra.assign(size_t(pic.width) * size_t(pic.height) * 4, 0);
                    for (size_t i = 0; i < size_t(pic.width) * size_t(pic.height); ++i) {
                        const unsigned v = pic.rgb565.pixels[2 * i] | (pic.rgb565.pixels[2 * i + 1] << 8);
                        uint8_t* d = &S.crest_bgra[i * 4];
                        const bool key = v == 0x07E0;
                        const COLORREF bg = GetSysColor(COLOR_BTNFACE);
                        d[0] = key ? GetBValue(bg) : uint8_t((v & 31) * 255 / 31);
                        d[1] = key ? GetGValue(bg) : uint8_t((v >> 5 & 63) * 255 / 63);
                        d[2] = key ? GetRValue(bg) : uint8_t((v >> 11 & 31) * 255 / 31);
                        d[3] = 255;
                    }
                }
            } catch (const std::exception&) {
                info += L"\n(das Bild lässt sich nicht lesen)";
            }
        }
    }
    SetWindowTextW(S.n_crestinfo, info.c_str());
    EnableWindow(S.n_crestbtn, S.crest_no >= 0);
    EnableWindow(S.n_crestassign, S.crest_no >= 0);
    InvalidateRect(S.n_crest, nullptr, TRUE);
}

void rebuild_names() {
    S.n_sel = -1;
    // the club pool can be limited to one league (the 138 league clubs are contiguous, like in BMH)
    S.n_rows.clear();
    const bool clubs = names_pool() == 0;
    EnableWindow(S.n_league, clubs);
    const LRESULT lsel = clubs ? SendMessageW(S.n_league, CB_GETCURSEL, 0, 0) : 0;
    const size_t nl = leagues(false).size();
    if (S.db_ok)
        for (size_t i = 0; i < Bm98DbDoc::name_count(names_pool()); ++i) {
            const int l = clubs ? league_of(i, false) : -1;
            if (lsel <= 0 || (lsel <= LRESULT(nl) && l == int(lsel) - 1) || (lsel == LRESULT(nl) + 1 && l < 0)) S.n_rows.push_back(i);
        }
    ListView_SetItemCountEx(S.n_list, int(S.n_rows.size()), 0);
    InvalidateRect(S.n_list, nullptr, TRUE);
    SetWindowTextW(S.n_edit, L"");
    EnableWindow(S.n_edit, false);
    EnableWindow(S.n_apply, false);
    show_club_crest();
    if (S.main) layout();   // the crest panel exists only for the club pool
}

void apply_name() {
    if (S.n_sel < 0 || !S.db_ok || size_t(S.n_sel) >= S.n_rows.size()) return;
    bool ok = S.db->set_name(names_pool(), S.n_rows.at(size_t(S.n_sel)), narrow(get_text(S.n_edit)));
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
    for (HWND h : {S.p_name, S.p_pos, S.p_apply, S.p_photo}) EnableWindow(h, false);
}

void fill_player_edit() {
    bool ok = S.db_ok && S.p_sel >= 0 && size_t(S.p_sel) < S.p_shown.size();
    for (HWND h : {S.p_name, S.p_pos, S.p_apply, S.p_photo}) EnableWindow(h, ok);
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
    std::wstring t = !S.gfx_ok ? (S.bm97 ? L"BM97 hat keine GFX.BIN (die Bilder stehen auf der Seite \"Bilder (ALL)\")" : L"GRAFIK\\GFX.BIN nicht verfügbar") : sel ? widen("Bild " + std::to_string(S.g_sel) + ": " + std::to_string(S.gfx->width(size_t(S.g_sel))) + " x " + std::to_string(S.gfx->height(size_t(S.g_sel))) + " Pixel, RGB565 (ohne Palette)" + (S.gfx->changed(size_t(S.g_sel)) ? ", geändert" : "")) : L"Links ein Bild wählen";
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
    return eddi::ui::file_dialog(S.main, save, filter, defext, name);
}

// ---- sounds page (WAV files) ---------------------------------------------------------------------------------

size_t wav_folder() { return size_t(std::max<LRESULT>(0, SendMessageW(S.w_folder, CB_GETCURSEL, 0, 0))); }

void wav_enable() {
    bool on = S.wav && S.w_sel >= 0 && size_t(S.w_sel) < S.wav->count();
    for (HWND h : {S.w_play, S.w_export, S.w_replace}) EnableWindow(h, on);
}

void wav_rebuild() {
    PlaySoundW(nullptr, nullptr, 0);
    S.w_sel = -1;
    S.wav = std::make_unique<Bm98WavDoc>(S.folder);
    S.wav->load(wav_folder());
    ListView_SetItemCountEx(S.w_list, int(S.wav->count()), 0);
    InvalidateRect(S.w_list, nullptr, TRUE);
    SetWindowTextW(S.w_info, widen(S.wav->status()).c_str());
    wav_enable();
}

void wav_command(int id) {
    if (!S.wav) return;
    if (id == W_STOP) {
        PlaySoundW(nullptr, nullptr, 0);
        return;
    }
    if (S.w_sel < 0 || size_t(S.w_sel) >= S.wav->count()) return;
    const WavInfo& w = S.wav->at(size_t(S.w_sel));
    if (id == W_PLAY) {
        if (!PlaySoundW(w.path.c_str(), nullptr, SND_FILENAME | SND_ASYNC | SND_NODEFAULT)) set_status("Die Datei lässt sich nicht abspielen");
    } else if (id == W_EXPORT) {
        std::wstring p = file_dialog(true, L"WAV-Datei (*.wav)\0*.wav\0", L"wav", w.path.filename().wstring());
        if (!p.empty()) {
            std::error_code ec;
            fs::copy_file(w.path, p, fs::copy_options::overwrite_existing, ec);
            set_status(ec ? "Kopieren fehlgeschlagen" : "Datei gespeichert");
        }
    } else if (id == W_REPLACE) {
        std::wstring p = file_dialog(false, L"WAV-Datei (*.wav)\0*.wav\0", L"wav", L"");
        if (!p.empty()) {
            PlaySoundW(nullptr, nullptr, 0);  // the player may still hold the file
            bool ok = S.wav->replace(size_t(S.w_sel), fs::path(p));
            set_status(S.wav->status() + (ok ? " (sofort geschrieben, Sicherung: .bak)" : ""));
            ListView_RedrawItems(S.w_list, int(S.w_sel), int(S.w_sel));
        }
    }
}

// ---- manager photos (MANAGER\*.PCX) -----------------------------------------------------------------------------

constexpr int kPicZoom = 3;

LRESULT CALLBACK pic_proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_PAINT) {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        RECT rc;
        GetClientRect(h, &rc);
        FillRect(dc, &rc, dark_brush());
        if (!S.x_bgra.empty()) {
            BITMAPINFO bi{};
            bi.bmiHeader.biSize = sizeof bi.bmiHeader;
            bi.bmiHeader.biWidth = S.xw;
            bi.bmiHeader.biHeight = -S.xh;
            bi.bmiHeader.biPlanes = 1;
            bi.bmiHeader.biBitCount = 32;
            StretchDIBits(dc, 0, 0, S.xw * kPicZoom, S.xh * kPicZoom, 0, 0, S.xw, S.xh, S.x_bgra.data(), &bi, DIB_RGB_COLORS, SRCCOPY);
        }
        EndPaint(h, &ps);
        return 0;
    }
    if (m == WM_ERASEBKGND) return 1;
    return DefWindowProcW(h, m, w, l);
}

void pcx_preview() {
    S.x_bgra.clear();
    S.xw = S.xh = 0;
    if (S.pcx && S.x_sel >= 0 && size_t(S.x_sel) < S.pcx->count()) {
        S.xw = S.pcx->width(size_t(S.x_sel));
        S.xh = S.pcx->height(size_t(S.x_sel));
        S.x_bgra = S.pcx->export_bgra(size_t(S.x_sel));
    }
    bool on = !S.x_bgra.empty();
    for (HWND hh : {S.x_export, S.x_import, S.x_reset}) EnableWindow(hh, on);
    SetWindowTextW(S.x_info, on ? (std::to_wstring(S.xw) + L" x " + std::to_wstring(S.xh) + L" Pixel, 256 Farben" + (S.pcx->changed(size_t(S.x_sel)) ? L" (geändert)" : L"")).c_str() : L"");
    InvalidateRect(S.x_pic, nullptr, TRUE);
}

void pcx_reload() {
    S.pcx = std::make_unique<Bm98PcxDoc>(S.folder);
    S.pcx->load();
    ListView_SetItemCountEx(S.x_list, int(S.pcx->count()), 0);
    InvalidateRect(S.x_list, nullptr, TRUE);
    pcx_preview();
}

void pcx_command(int id) {
    if (!S.pcx || S.x_sel < 0 || size_t(S.x_sel) >= S.pcx->count()) return;
    size_t i = size_t(S.x_sel);
    if (id == X_EXPORT) {
        std::wstring p = file_dialog(true, L"PNG-Bild (*.png)\0*.png\0", L"png", widen(S.pcx->name(i)) + L".png");
        if (!p.empty()) set_status(wic_save_png(p, S.pcx->export_bgra(i), S.pcx->width(i), S.pcx->height(i)) ? "Bild gespeichert" : "Das Bild konnte nicht gespeichert werden");
    } else if (id == X_IMPORT) {
        std::wstring p = file_dialog(false, L"Bilder (*.png;*.bmp;*.gif;*.jpg)\0*.png;*.bmp;*.gif;*.jpg;*.jpeg\0", L"png", L"");
        if (p.empty()) return;
        std::vector<uint8_t> px;
        int iw = 0, ih = 0;
        if (!wic_load_image(p, px, iw, ih)) set_status("Die Bilddatei konnte nicht gelesen werden");
        else set_status(S.pcx->import_bgra(i, px.data(), iw, ih) ? S.pcx->status() + " (noch nicht gespeichert)" : S.pcx->status());
    } else if (id == X_RESET) {
        S.pcx->reset(i);
    }
    pcx_preview();
    ListView_RedrawItems(S.x_list, int(i), int(i));
    update_title();
}

// ---- ALLF pictures (WAPPEN, FASTGFX, GRAFIK) ---------------------------------------------------------------------

LRESULT CALLBACK pic2_proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_PAINT) {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        RECT rc;
        GetClientRect(h, &rc);
        FillRect(dc, &rc, dark_brush());
        if (!S.y_bgra.empty()) {
            BITMAPINFO bi{};
            bi.bmiHeader.biSize = sizeof bi.bmiHeader;
            bi.bmiHeader.biWidth = S.yw;
            bi.bmiHeader.biHeight = -S.yh;
            bi.bmiHeader.biPlanes = 1;
            bi.bmiHeader.biBitCount = 32;
            bi.bmiHeader.biCompression = BI_RGB;
            const int z = std::max(1, std::min(6, std::min(int(rc.right - 4) / S.yw, int(rc.bottom - 4) / S.yh)));
            StretchDIBits(dc, 0, 0, S.yw * z, S.yh * z, 0, 0, S.yw, S.yh, S.y_bgra.data(), &bi, DIB_RGB_COLORS, SRCCOPY);
        }
        EndPaint(h, &ps);
        return 0;
    }
    if (m == WM_ERASEBKGND) return 1;
    return DefWindowProcW(h, m, w, l);
}

void all_preview() {
    S.y_bgra.clear();
    S.yw = S.yh = 0;
    bool on = S.all && S.y_sel >= 0 && size_t(S.y_sel) < S.all->count() && S.all->readable(size_t(S.y_sel));
    bool edit = on && S.all->editable(size_t(S.y_sel));
    if (on) {
        size_t f = size_t(S.y_sel);
        S.y_bgra = S.all->export_bgra(f);
        S.yw = S.all->width(f);
        S.yh = S.all->height(f);
        SetWindowTextW(S.y_info, (std::to_wstring(S.yw) + L" x " + std::to_wstring(S.yh) + L" Pixel" + (S.all->changed(f) ? L" (geändert)" : L"") +
                                  L"; Grün (0x07E0) = durchsichtig; das 15-Bit-Gegenstück wird beim Ersetzen mitgeführt").c_str());
    } else {
        SetWindowTextW(S.y_info, S.y_sel >= 0 ? widen(S.all ? S.all->status() : "").c_str() : L"");
    }
    EnableWindow(S.y_export, on);
    for (HWND hh : {S.y_import, S.y_reset}) EnableWindow(hh, edit);
    InvalidateRect(S.y_pic, nullptr, TRUE);
}

// the portrait wizard writes MANAGER\*.PCX; the page reads the files again afterwards
void pcx_reload();
void portrait_wizard() {
    if (S.pcx && S.pcx->dirty()) {
        MessageBoxW(S.main, L"Auf der Seite \"Manager-Fotos\" gibt es noch nicht gespeicherte Änderungen. Bitte erst speichern (Strg+S), damit der Assistent nicht dagegen arbeitet.", L"Porträt-Assistent", MB_ICONINFORMATION);
        return;
    }
    std::string why;
    auto t = eddi::open_portraits(eddi::PortraitGame::BM98, S.folder, &why);
    if (!t) {
        MessageBoxW(S.main, widen("Die Manager-Bilder lassen sich nicht öffnen: " + why).c_str(), L"Porträt-Assistent", MB_ICONWARNING);
        return;
    }
    const int pre = S.x_sel;
    if (run_portrait_wizard(S.main, std::move(t), pre)) {
        pcx_reload();
        set_status("Manager-Porträt geschrieben");
    }
}

// Player photos (40 x 46): the wizard opens with the squad of the selected player's club as slots (only the selected player if he has no club) and writes
// SPBILDER\SPPIC.BIN (BM98) or SPBILDER\nnnn.PCX (BM97) immediately. The picture lists of "Bilder (ALL)" are loaded again afterwards.
void all_rebuild();
void player_photo_wizard() {
    if (!S.db_ok || S.p_sel < 0 || size_t(S.p_sel) >= S.p_shown.size()) return;
    if (S.all && S.all->dirty()) {
        MessageBoxW(G.main, L"Auf der Seite \"Bilder (ALL)\" gibt es noch nicht gespeicherte Änderungen. Bitte erst speichern (Strg+S), damit der Assistent nicht dagegen arbeitet.", L"Spielerfoto", MB_ICONINFORMATION);
        return;
    }
    const size_t sel = S.p_shown[size_t(S.p_sel)];
    std::vector<size_t> ids;
    const int club = S.db->club_of(sel);
    if (club >= 0) ids = S.db->players_of(club);
    if (std::find(ids.begin(), ids.end(), sel) == ids.end()) ids.push_back(sel);
    std::vector<std::pair<size_t, std::string>> players;
    int pre = 0;
    for (size_t id : ids) {
        if (id == sel) pre = int(players.size());
        players.emplace_back(id, S.db->name(1, id));
    }
    std::string why;
    auto t = eddi::open_player_photos(S.folder, players, &why);
    if (!t) {
        MessageBoxW(G.main, widen("Die Spielerfotos lassen sich nicht öffnen: " + why).c_str(), L"Spielerfoto", MB_ICONINFORMATION);
        return;
    }
    if (run_portrait_wizard(G.main, std::move(t), pre)) {
        S.all = std::make_unique<Bm98AllDoc>(S.folder);   // the files changed on disk
        all_rebuild();
        set_status("Spielerfoto geschrieben");
    }
}

// the crest wizard builds the rotating crest and all other crest pictures from one logo and writes them into the game folder
void all_rebuild();

// Gives the selected club another crest number (stored in M3D.MAN with the next save). If the number has no pictures yet, the crest wizard opens for it.
void assign_crest() {
    if (!S.db_ok || names_pool() != 0 || S.n_sel < 0 || size_t(S.n_sel) >= S.n_rows.size()) return;
    const size_t club = S.n_rows[size_t(S.n_sel)];
    const int cur = S.db->crest_number(club);
    if (cur < 0) return;
    const int n = pick_crest_number(G.main, S.folder, S.db->name(0, club), cur);
    if (n < 0) return;
    if (!S.db->set_crest_number(club, n)) {
        set_status(S.db->status());
        return;
    }
    show_club_crest();
    update_title();
    set_status("Wappen Nr. " + std::to_string(n) + " zugewiesen (M3D.MAN noch nicht gespeichert: Strg+S)");
    char nm[40], wn[40];
    std::snprintf(nm, sizeof nm, "%03dT.ALL", n);
    std::snprintf(wn, sizeof wn, "W%02d.ALL", n);
    std::error_code ec;
    if (!std::filesystem::exists(S.folder / "WAPPEN" / nm, ec) || !std::filesystem::exists(S.folder / "WAPPEN" / wn, ec)) {
        if (MessageBoxW(G.main, L"Für diese Wappennummer gibt es noch keine Bilder. Jetzt im Wappen-Assistenten ein Logo dafür bauen?", L"Wappen zuweisen", MB_YESNO | MB_ICONQUESTION) == IDYES) crest_wizard(n);
    }
}

void crest_wizard(int preselect) {   // preselect: crest number to replace (-1: none)
    if (S.all && S.all->dirty()) {
        MessageBoxW(G.main, L"Auf der Seite gibt es noch nicht gespeicherte Änderungen. Bitte erst speichern (Strg+S) oder verwerfen, damit der Assistent nicht dagegen arbeitet.", L"Wappen-Assistent", MB_ICONINFORMATION);
        return;
    }
    if (run_crest_wizard(G.main, S.folder, preselect)) {
        S.all = std::make_unique<Bm98AllDoc>(S.folder);   // the files changed on disk
        all_rebuild();
        show_club_crest();
    }
}

void all_rebuild() {
    S.y_sel = -1;
    if (S.all) S.all->load(size_t(std::max<LRESULT>(0, SendMessageW(S.y_folder, CB_GETCURSEL, 0, 0))));
    ListView_SetItemCountEx(S.y_list, S.all ? int(S.all->count()) : 0, 0);
    InvalidateRect(S.y_list, nullptr, TRUE);
    ListView_SetItemState(S.y_list, -1, 0, LVIS_SELECTED | LVIS_FOCUSED);  // the old selection would swallow the notification of the new one
    if (S.all && S.all->count()) ListView_SetItemState(S.y_list, 0, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
    all_preview();
    if (S.all) set_status(S.all->status());
}

void all_command(int id) {
    if (!S.all || S.y_sel < 0 || size_t(S.y_sel) >= S.all->count()) return;
    size_t f = size_t(S.y_sel);
    if (id == Y_EXPORT) {
        std::wstring p = file_dialog(true, L"PNG-Bild (*.png)\0*.png\0", L"png", widen(S.all->name(f)) + L".png");
        if (!p.empty()) set_status(wic_save_png(p, S.all->export_bgra(f), S.all->width(f), S.all->height(f)) ? "Bild gespeichert" : "Das Bild konnte nicht gespeichert werden");
    } else if (id == Y_IMPORT) {
        std::wstring p = file_dialog(false, L"Bilder (*.png;*.bmp;*.gif;*.jpg)\0*.png;*.bmp;*.gif;*.jpg;*.jpeg\0", L"png", L"");
        if (p.empty()) return;
        std::vector<uint8_t> px;
        int iw = 0, ih = 0;
        if (!wic_load_image(p, px, iw, ih)) set_status("Die Bilddatei konnte nicht gelesen werden");
        else set_status(S.all->import_bgra(f, px.data(), iw, ih) ? S.all->status() + " (noch nicht gespeichert)" : S.all->status());
    } else if (id == Y_RESET) {
        S.all->reset(f);
    }
    all_preview();
    ListView_RedrawItems(S.y_list, int(f), int(f));
    update_title();
}

// A folder switch drops the pictures that were edited: ask first. Returns false if the switch was cancelled.
bool all_folder_change() {
    const LRESULT want = SendMessageW(S.y_folder, CB_GETCURSEL, 0, 0);
    if (S.all && S.all->dirty()) {
        int r = MessageBoxW(S.main, L"Es gibt ungespeicherte Änderungen an Bilddateien. Vor dem Wechsel speichern?", L"EddiS2000", MB_YESNOCANCEL | MB_ICONQUESTION);
        if (r == IDCANCEL) return false;
        if (r == IDYES && !S.all->save()) return false;
    }
    S.y_cur = want;
    all_rebuild();
    update_title();
    return true;
}

// ---- fonts (FONT\*.FNT) -------------------------------------------------------------------------------------------

constexpr int kGlyphZoom = 18;
const char* kFontSample = "Bundesliga Manager 98: Tore, Punkte und Gelb-Rote Karten 0123456789";

size_t fnt_file() { return size_t(std::max<LRESULT>(0, SendMessageW(S.z_file, CB_GETCURSEL, 0, 0))); }

int fnt_color() {
    const LRESULT s = SendMessageW(S.z_color, CB_GETCURSEL, 0, 0);
    return s >= 0 && size_t(s) < S.z_colors.size() ? S.z_colors[size_t(s)] : 0;
}

LRESULT CALLBACK glyph_proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    auto cell = [&](LPARAM lp, int& gx, int& gy) {
        gx = GET_X_LPARAM(lp) / kGlyphZoom;
        gy = GET_Y_LPARAM(lp) / kGlyphZoom;
    };
    if (m == WM_PAINT) {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        RECT rc;
        GetClientRect(h, &rc);
        FillRect(dc, &rc, dark_brush());
        if (S.fnt && S.fnt->count() && S.z_ch >= 0) {
            const size_t f = fnt_file();
            const int gw = S.fnt->glyph_w(f, S.z_ch), gh = S.fnt->height(f), gx0 = S.fnt->glyph_x(f, S.z_ch);
            HPEN grid = CreatePen(PS_SOLID, 1, RGB(200, 200, 200));
            HGDIOBJ old = SelectObject(dc, grid);
            for (int y = 0; y < gh; ++y)
                for (int x = 0; x < gw; ++x) {
                    const int pix = S.fnt->pixel(f, gx0 + x, y);
                    uint32_t c = pix == 0 ? 0xE8E8E8u : S.fnt->color(f, pix);  // index 0 = background of the strip
                    HBRUSH b = CreateSolidBrush(RGB((c >> 16) & 255, (c >> 8) & 255, c & 255));
                    HGDIOBJ ob = SelectObject(dc, b);
                    Rectangle(dc, x * kGlyphZoom, y * kGlyphZoom, (x + 1) * kGlyphZoom + 1, (y + 1) * kGlyphZoom + 1);
                    SelectObject(dc, ob);
                    DeleteObject(b);
                }
            SelectObject(dc, old);
            DeleteObject(grid);
        }
        EndPaint(h, &ps);
        return 0;
    }
    if (m == WM_ERASEBKGND) return 1;
    if ((m == WM_LBUTTONDOWN || m == WM_RBUTTONDOWN || (m == WM_MOUSEMOVE && (w & (MK_LBUTTON | MK_RBUTTON)))) && S.fnt && S.fnt->count() && S.z_ch >= 0) {
        const size_t f = fnt_file();
        int gx, gy;
        cell(l, gx, gy);
        if (gx >= 0 && gy >= 0 && gx < S.fnt->glyph_w(f, S.z_ch) && gy < S.fnt->height(f)) {
            if (m == WM_RBUTTONDOWN) {  // pick the colour under the cursor
                const int idx = S.fnt->pixel(f, S.fnt->glyph_x(f, S.z_ch) + gx, gy);
                for (size_t k = 0; k < S.z_colors.size(); ++k)
                    if (S.z_colors[k] == idx) SendMessageW(S.z_color, CB_SETCURSEL, k, 0);
            } else if (S.fnt->set_glyph_pixel(f, S.z_ch, gx, gy, fnt_color())) {
                InvalidateRect(h, nullptr, FALSE);
                InvalidateRect(S.z_sample, nullptr, FALSE);
                InvalidateRect(S.z_list, nullptr, FALSE);
                update_title();
            }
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

LRESULT CALLBACK sample_proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_PAINT) {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        RECT rc;
        GetClientRect(h, &rc);
        FillRect(dc, &rc, dark_brush());
        if (S.fnt && S.fnt->count()) {
            const size_t f = fnt_file();
            const int sh = S.fnt->height(f), z = 2;
            std::vector<uint8_t> line(size_t(rc.right / z + 2) * size_t(sh) * 4, 0);
            const int lw = rc.right / z + 2;
            int x = 2;
            for (const char* p = kFontSample; *p; ++p) {
                const int ch = static_cast<unsigned char>(*p);
                if (ch < S.fnt->first(f) || ch > S.fnt->last(f)) continue;
                const int gw = S.fnt->glyph_w(f, ch), gx = S.fnt->glyph_x(f, ch);
                if (ch == 32) {  // the space shares the columns of the next glyph in AR20/AR24: advance only, draw nothing
                    x += gw + 1;
                    continue;
                }
                for (int yy = 0; yy < sh; ++yy)
                    for (int xx = 0; xx < gw && x + xx < lw; ++xx)
                    {
                        const int idx = S.fnt->pixel(f, gx + xx, yy);  // index 0 is the background of the strip: shown transparent
                        const uint32_t c = idx == 0 ? uint32_t(GetSysColor(COLOR_BTNFACE)) : S.fnt->color(f, idx);
                        uint8_t* d = &line[(size_t(yy) * size_t(lw) + size_t(x + xx)) * 4];
                        d[0] = idx == 0 ? uint8_t(c >> 16) : uint8_t(c); d[1] = uint8_t(c >> 8); d[2] = idx == 0 ? uint8_t(c) : uint8_t(c >> 16); d[3] = 255;
                    }
                x += gw + 1;
            }
            BITMAPINFO bi{};
            bi.bmiHeader.biSize = sizeof bi.bmiHeader;
            bi.bmiHeader.biWidth = lw;
            bi.bmiHeader.biHeight = -sh;
            bi.bmiHeader.biPlanes = 1;
            bi.bmiHeader.biBitCount = 32;
            bi.bmiHeader.biCompression = BI_RGB;
            StretchDIBits(dc, 0, 0, lw * z, sh * z, 0, 0, lw, sh, line.data(), &bi, DIB_RGB_COLORS, SRCCOPY);
        }
        EndPaint(h, &ps);
        return 0;
    }
    if (m == WM_ERASEBKGND) return 1;
    return DefWindowProcW(h, m, w, l);
}

void fnt_select_file() {
    S.z_ch = -1;
    S.z_colors.clear();
    SendMessageW(S.z_color, CB_RESETCONTENT, 0, 0);
    if (S.fnt && S.fnt->count()) {
        const size_t f = fnt_file();
        for (int c : S.fnt->used_colors(f)) {
            S.z_colors.push_back(c);
            uint32_t rgb = S.fnt->color(f, c);
            wchar_t b[64];
            swprintf_s(b, L"Farbe %d  (#%06X)", c, rgb);
            SendMessageW(S.z_color, CB_ADDSTRING, 0, LPARAM(b));
        }
        SendMessageW(S.z_color, CB_SETCURSEL, S.z_colors.size() > 1 ? 1 : 0, 0);
        ListView_SetItemCountEx(S.z_list, int(S.fnt->last(f) - S.fnt->first(f) + 1), 0);
        SetWindowTextW(S.z_info, (std::to_wstring(S.fnt->height(f)) + L" Pixel hoch, Streifen " + std::to_wstring(S.fnt->strip_width(f)) + L" Pixel breit, Zeichen " + std::to_wstring(S.fnt->first(f)) + L" bis " + std::to_wstring(S.fnt->last(f)) +
                                 L". Klick = malen, Rechtsklick = Farbe aufnehmen. Breite und Lage der Zeichen bleiben.").c_str());
    }
    if (S.fnt && S.fnt->count() > 1) ListView_SetItemState(S.z_list, 1, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
    InvalidateRect(S.z_list, nullptr, TRUE);
    InvalidateRect(S.z_canvas, nullptr, TRUE);
    InvalidateRect(S.z_sample, nullptr, TRUE);
}

void fnt_command(int id) {
    if (!S.fnt || !S.fnt->count()) return;
    const size_t f = fnt_file();
    if (id == Z_EXPORT) {
        std::wstring p = file_dialog(true, L"PNG-Bild (*.png)\0*.png\0", L"png", widen(S.fnt->name(f)) + L".png");
        if (!p.empty()) set_status(wic_save_png(p, S.fnt->strip_bgra(f), S.fnt->strip_width(f), S.fnt->height(f)) ? "Schriftstreifen gespeichert" : "Das Bild konnte nicht gespeichert werden");
    } else if (id == Z_IMPORT) {
        std::wstring p = file_dialog(false, L"Bilder (*.png;*.bmp;*.gif)\0*.png;*.bmp;*.gif\0", L"png", L"");
        if (p.empty()) return;
        std::vector<uint8_t> px;
        int iw = 0, ih = 0;
        if (!wic_load_image(p, px, iw, ih)) set_status("Die Bilddatei konnte nicht gelesen werden");
        else set_status(S.fnt->import_strip_bgra(f, px.data(), iw, ih) ? S.fnt->status() + " (noch nicht gespeichert)" : S.fnt->status());
    } else if (id == Z_RESET) {
        S.fnt->reset(f);
    }
    InvalidateRect(S.z_canvas, nullptr, FALSE);
    InvalidateRect(S.z_sample, nullptr, FALSE);
    InvalidateRect(S.z_list, nullptr, FALSE);
    update_title();
}

// ---- layout and commands -------------------------------------------------------------------------------------

void show_page(int page) {
    auto vis = [](std::initializer_list<HWND> v, bool on) {
        for (HWND h : v) ShowWindow(h, on ? SW_SHOW : SW_HIDE);
    };
    vis({S.n_table, S.n_league, S.n_list, S.n_edit, S.n_apply, S.n_label}, page == 0);
    vis({S.n_crest, S.n_crestinfo, S.n_crestbtn, S.n_crestassign}, page == 0 && names_pool() == 0);
    vis({S.p_filter, S.p_list, S.p_name, S.p_pos, S.p_apply, S.p_photo, S.p_labels[0], S.p_labels[1]}, page == 1);
    texts_show(page == 2);
    extra_show(page);
    vis({S.g_list, S.g_canvas, S.g_zoom, S.g_pen, S.g_fill, S.g_pick, S.g_color, S.g_undo, S.g_redo, S.g_export, S.g_import, S.g_reset, S.g_info, S.g_swatch}, page == 3);
    vis({S.v_open, S.v_path, S.v_info, S.v_mgr, S.v_cash, S.v_limit, S.v_day, S.v_apply, S.v_pool, S.v_list, S.v_name, S.v_nameapply, S.v_l[0], S.v_l[1], S.v_l[2], S.v_l[3], S.v_l[4]}, page == 4);
    vis({S.w_folder, S.w_list, S.w_play, S.w_stop, S.w_export, S.w_replace, S.w_info}, page == 5);
    vis({S.x_list, S.x_pic, S.x_export, S.x_import, S.x_reset, S.x_info, S.x_wiz}, page == 6);
    vis({S.y_folder, S.y_list, S.y_pic, S.y_export, S.y_import, S.y_reset, S.y_info, S.y_crest}, page == 7);
    vis({S.z_file, S.z_list, S.z_canvas, S.z_color, S.z_export, S.z_import, S.z_reset, S.z_info, S.z_sample}, page == 8);
}

void layout() {
    const RECT rc = G.content();   // below the toolbar and tabs, above the status bar
    int W = rc.right, top = rc.top + 4;
    int page = G.page();
    show_page(page);
    int ah = rc.bottom - top - 4;
    if (page == 0) {
        MoveWindow(S.n_table, 4, top, 200, 200, TRUE);
        MoveWindow(S.n_league, 212, top, 260, 300, TRUE);
        const int crest_h = names_pool() == 0 ? 140 : 0;   // below the club list: the crest of the selected club
        MoveWindow(S.n_list, 4, top + 30, W - 8, std::max(100, ah - 30 - 40 - crest_h), TRUE);
        int y = top + ah - 34;
        MoveWindow(S.n_crest, 8, y - crest_h + 4, 132, 132, TRUE);
        MoveWindow(S.n_crestinfo, 150, y - crest_h + 8, std::max(100, W - 160), 74, TRUE);
        MoveWindow(S.n_crestbtn, 150, y - crest_h + 92, 200, 28, TRUE);
        MoveWindow(S.n_crestassign, 360, y - crest_h + 92, 200, 28, TRUE);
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
        MoveWindow(S.p_photo, 644, y - 2, 170, 26, TRUE);
    } else if (page == 2) {
        texts_layout(4, top, W - 8, ah);
    } else if (page >= kExtraFirstPage && page <= kExtraLastPage) {
        extra_layout(page, 4, top, W - 8, ah);
    } else if (page == 8) {
        MoveWindow(S.z_file, 4, top, 200, 200, TRUE);
        MoveWindow(S.z_list, 4, top + 28, 200, ah - 28, TRUE);
        MoveWindow(S.z_color, 214, top, 230, 200, TRUE);
        MoveWindow(S.z_export, 452, top - 1, 170, 26, TRUE);
        MoveWindow(S.z_import, 628, top - 1, 170, 26, TRUE);
        MoveWindow(S.z_reset, 804, top - 1, 120, 26, TRUE);
        MoveWindow(S.z_info, 214, top + 30, W - 220, 20, TRUE);
        MoveWindow(S.z_sample, 214, top + 56, W - 220, 80, TRUE);
        MoveWindow(S.z_canvas, 214, top + 144, std::min(W - 220, 40 * kGlyphZoom), std::max(100, ah - 144), TRUE);
    } else if (page == 7) {
        MoveWindow(S.y_folder, 4, top, 260, 200, TRUE);
        MoveWindow(S.y_list, 4, top + 28, 260, ah - 28, TRUE);
        MoveWindow(S.y_export, 274, top, 170, 26, TRUE);
        MoveWindow(S.y_import, 450, top, 170, 26, TRUE);
        MoveWindow(S.y_reset, 626, top, 130, 26, TRUE);
        MoveWindow(S.y_crest, 762, top, 200, 26, TRUE);
        MoveWindow(S.y_info, 274, top + 32, W - 280, 20, TRUE);
        MoveWindow(S.y_pic, 274, top + 58, W - 280, std::max(100, ah - 58), TRUE);
    } else if (page == 6) {
        MoveWindow(S.x_list, 4, top, 200, ah, TRUE);
        MoveWindow(S.x_export, 214, top, 170, 26, TRUE);
        MoveWindow(S.x_import, 390, top, 170, 26, TRUE);
        MoveWindow(S.x_reset, 566, top, 110, 26, TRUE);
        MoveWindow(S.x_wiz, 684, top, 180, 26, TRUE);
        MoveWindow(S.x_info, 214, top + 32, W - 220, 20, TRUE);
        MoveWindow(S.x_pic, 214, top + 58, 340, 360, TRUE);
    } else if (page == 5) {
        MoveWindow(S.w_folder, 4, top, 200, 200, TRUE);
        MoveWindow(S.w_play, 216, top - 1, 110, 26, TRUE);
        MoveWindow(S.w_stop, 330, top - 1, 90, 26, TRUE);
        MoveWindow(S.w_export, 432, top - 1, 150, 26, TRUE);
        MoveWindow(S.w_replace, 586, top - 1, 190, 26, TRUE);
        MoveWindow(S.w_info, 4, top + 30, W - 8, 20, TRUE);
        MoveWindow(S.w_list, 4, top + 54, W - 8, std::max(100, ah - 54), TRUE);
    } else if (page == 4) {
        MoveWindow(S.v_open, 4, top, 170, 26, TRUE);
        MoveWindow(S.v_path, 184, top + 4, W - 192, 20, TRUE);
        MoveWindow(S.v_info, 4, top + 32, W - 8, 20, TRUE);
        int y = top + 62;
        MoveWindow(S.v_l[0], 8, y + 3, 60, 18, TRUE);
        MoveWindow(S.v_mgr, 72, y, 150, 200, TRUE);
        MoveWindow(S.v_l[1], 236, y + 3, 50, 18, TRUE);
        MoveWindow(S.v_cash, 290, y, 120, 22, TRUE);
        MoveWindow(S.v_l[2], 422, y + 3, 90, 18, TRUE);
        MoveWindow(S.v_limit, 514, y, 110, 22, TRUE);
        MoveWindow(S.v_l[3], 636, y + 3, 80, 18, TRUE);
        MoveWindow(S.v_day, 720, y, 70, 22, TRUE);
        MoveWindow(S.v_apply, 802, y - 2, 130, 26, TRUE);
        y += 36;
        MoveWindow(S.v_pool, 4, y, 260, 200, TRUE);
        MoveWindow(S.v_list, 4, y + 30, W - 8, std::max(100, top + ah - (y + 30) - 40), TRUE);
        int ey = top + ah - 34;
        MoveWindow(S.v_l[4], 8, ey + 3, 50, 18, TRUE);
        MoveWindow(S.v_name, 60, ey, 320, 22, TRUE);
        MoveWindow(S.v_nameapply, 392, ey - 2, 110, 26, TRUE);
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
    if (extra_dirty()) ok = extra_save(msg) && ok;
    if (S.sv && S.sv->dirty()) {
        ok = S.sv->save() && ok;
        msg += S.sv->status() + "  ";
    }
    if (S.fnt && S.fnt->dirty()) {
        ok = S.fnt->save() && ok;
        msg += S.fnt->status() + "  ";
    }
    if (S.all && S.all->dirty()) {
        ok = S.all->save() && ok;
        msg += S.all->status() + "  ";
    }
    if (S.pcx && S.pcx->dirty()) {
        ok = S.pcx->save() && ok;
        msg += S.pcx->status() + "  ";
    }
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


LRESULT wndproc_impl(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_COMMAND: {
        int id = LOWORD(w), code = HIWORD(w);
        if (texts_command(id, code)) return 0;
        if (extra_command(id, code)) return 0;
        if ((id == N_TABLE || id == N_LEAGUE) && code == CBN_SELCHANGE) rebuild_names();
        else if (id == N_APPLY) apply_name();
        else if (id == P_FILTER && code == CBN_SELCHANGE) rebuild_players();
        else if (id == P_APPLY) apply_player();
        else if (id == P_PHOTO) player_photo_wizard();
        else if (id == Z_FILE && code == CBN_SELCHANGE) fnt_select_file();
        else if (id >= Z_EXPORT && id <= Z_RESET) fnt_command(id);
        else if (id == Y_FOLDER && code == CBN_SELCHANGE) { if (!all_folder_change()) SendMessageW(S.y_folder, CB_SETCURSEL, WPARAM(S.y_cur), 0); }
        else if (id >= Y_EXPORT && id <= Y_RESET) all_command(id);
        else if (id == Y_CREST) crest_wizard(-1);
        else if (id == kPortraitCmd || id == X_WIZARD) portrait_wizard();
        else if (id == N_CRESTBTN) crest_wizard(S.crest_no);
        else if (id == N_CRESTASSIGN) assign_crest();
        else if (id >= X_EXPORT && id <= X_RESET) pcx_command(id);
        else if (id == W_FOLDER && code == CBN_SELCHANGE) wav_rebuild();
        else if (id >= W_PLAY && id <= W_REPLACE) wav_command(id);
        else if (id == V_OPEN) sv_open();
        else if (id == V_APPLY) sv_apply_values();
        else if (id == V_NAMEAPPLY) sv_apply_name();
        else if (id == V_MGR && code == CBN_SELCHANGE) sv_fill_manager();
        else if (id == V_POOL && code == CBN_SELCHANGE) sv_rebuild_list();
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
        { LRESULT res = 0; if (extra_notify(nm, l, res)) return res; }
        if (nm->code == LVN_GETDISPINFOW) {
            auto* di = reinterpret_cast<NMLVDISPINFOW*>(l);
            if (di->item.mask & LVIF_TEXT) {
                size_t r = size_t(di->item.iItem);
                int c = di->item.iSubItem;
                std::wstring t;
                if (nm->hwndFrom == S.n_list && S.db_ok && r < S.n_rows.size()) {
                    if (c == 0) t = std::to_wstring(S.n_rows[r]);
                    else t = widen(S.db->name(names_pool(), S.n_rows[r]));
                } else if (nm->hwndFrom == S.p_list && S.db_ok && r < S.p_shown.size()) {
                    size_t id = S.p_shown[r];
                    if (c == 0) t = std::to_wstring(id);
                    else if (c == 1) t = widen(S.db->name(1, id));
                    else if (c == 2) t = kPos[S.db->position(id)];
                    else {
                        int club = S.db->club_of(id);
                        t = club < 0 ? L"-" : widen(S.db->name(0, size_t(club)));
                    }
                } else if (nm->hwndFrom == S.v_list && sv_loaded()) {
                    size_t pool = size_t(std::max<LRESULT>(0, SendMessageW(S.v_pool, CB_GETCURSEL, 0, 0)));
                    t = c == 0 ? std::to_wstring(r) : widen(S.sv->name(pool, r));
                } else if (nm->hwndFrom == S.z_list && S.fnt && S.fnt->count() && int(r) <= S.fnt->last(fnt_file()) - S.fnt->first(fnt_file())) {
                    const int ch = S.fnt->first(fnt_file()) + int(r);
                    if (c == 0) t = ch >= 33 && ch < 127 ? std::wstring(1, wchar_t(ch)) : (ch == 32 ? L"(Leerzeichen)" : L"");
                    else if (c == 1) t = std::to_wstring(ch);
                    else t = std::to_wstring(S.fnt->glyph_w(fnt_file(), ch));
                } else if (nm->hwndFrom == S.y_list && S.all && r < S.all->count()) {
                    t = c == 0 ? widen(S.all->name(r)) + (S.all->changed(r) ? L" *" : L"") : std::to_wstring(S.all->width(r)) + L" x " + std::to_wstring(S.all->height(r));
                } else if (nm->hwndFrom == S.x_list && S.pcx && r < S.pcx->count()) {
                    t = c == 0 ? widen(S.pcx->name(r)) + (S.pcx->changed(r) ? L" *" : L"") : std::to_wstring(S.pcx->width(r)) + L" x " + std::to_wstring(S.pcx->height(r));
                } else if (nm->hwndFrom == S.w_list && S.wav && r < S.wav->count()) {
                    const WavInfo& w = S.wav->at(r);
                    if (c == 0) t = w.path.filename().wstring() + (S.wav->changed(r) ? L" *" : L"");
                    else if (c == 1) t = std::to_wstring((w.bytes + 1023) / 1024) + L" KB";
                    else if (!w.valid) t = L"unlesbar";
                    else if (c == 2) t = std::to_wstring(w.rate) + L" Hz, " + std::to_wstring(w.bits) + L" Bit, " + (w.channels == 1 ? L"mono" : L"stereo") + (w.format == 1 ? L"" : L", nicht PCM");
                    else { wchar_t b[32]; swprintf_s(b, L"%.2f s", w.seconds); t = b; }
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
                if (nm->hwndFrom == S.n_list && S.db_ok && size_t(lv->iItem) < S.n_rows.size()) {
                    S.n_sel = lv->iItem;
                    SetWindowTextW(S.n_edit, widen(S.db->name(names_pool(), S.n_rows[size_t(S.n_sel)])).c_str());
                    EnableWindow(S.n_edit, true);
                    EnableWindow(S.n_apply, true);
                    show_club_crest();
                } else if (nm->hwndFrom == S.v_list && sv_loaded()) {
                    S.v_sel = lv->iItem;
                    size_t pool = size_t(std::max<LRESULT>(0, SendMessageW(S.v_pool, CB_GETCURSEL, 0, 0)));
                    SetWindowTextW(S.v_name, widen(S.sv->name(pool, size_t(S.v_sel))).c_str());
                    sv_enable(true);
                } else if (nm->hwndFrom == S.z_list && S.fnt && S.fnt->count()) {
                    S.z_ch = S.fnt->first(fnt_file()) + lv->iItem;
                    InvalidateRect(S.z_canvas, nullptr, TRUE);
                } else if (nm->hwndFrom == S.y_list) {
                    S.y_sel = lv->iItem;
                    all_preview();
                } else if (nm->hwndFrom == S.x_list) {
                    S.x_sel = lv->iItem;
                    pcx_preview();
                } else if (nm->hwndFrom == S.w_list) {
                    S.w_sel = lv->iItem;
                    wav_enable();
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
    }
    return DefWindowProcW(h, m, w, l);
}

// the shell asks for every message it does not handle itself; messages the page code ignores fall through to DefWindowProc there
bool on_message(HWND h, UINT m, WPARAM w, LPARAM l, LRESULT& result) {
    if (m != WM_COMMAND && m != WM_NOTIFY && m != WM_HSCROLL && m != WM_VSCROLL && m != WM_TIMER && m != WM_DRAWITEM) return false;
    result = wndproc_impl(h, m, w, l);
    return true;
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
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    wc.lpfnWndProc = canvas_proc;
    wc.hCursor = LoadCursor(nullptr, IDC_CROSS);
    wc.lpszClassName = L"EddiBm98Canvas";
    RegisterClassExW(&wc);
    wc.lpfnWndProc = glyph_proc;
    wc.lpszClassName = L"EddiBm98Glyph";
    RegisterClassExW(&wc);
    wc.lpfnWndProc = sample_proc;
    wc.lpszClassName = L"EddiBm98Sample";
    RegisterClassExW(&wc);
    wc.lpfnWndProc = pic2_proc;
    wc.lpszClassName = L"EddiBm98Pic2";
    RegisterClassExW(&wc);
    wc.lpfnWndProc = crest_proc;
    wc.lpszClassName = L"EddiBm98Crest";
    RegisterClassExW(&wc);
    wc.lpfnWndProc = pic_proc;
    wc.lpszClassName = L"EddiBm98Pic";
    RegisterClassExW(&wc);
    wc.lpfnWndProc = swatch_proc;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.lpszClassName = L"EddiBm98Swatch";
    RegisterClassExW(&wc);

    // the common frame: menu, toolbar, tabs and status bar are the same in every EddiS2000 window
    Options opt;
    opt.window_class = L"EddiBm98Main";
    opt.title = L"EddiS2000";
    opt.game = is_bm97 ? L"Bundesliga Manager 97" : L"Bundesliga Manager 98";
    opt.pages = {L"Namen", L"Spieler", L"Texte", L"Bilder", L"Spielstand", L"Töne", L"Manager-Fotos", L"Bilder (ALL)", L"Schriften", L"Rekorde", L"Mauszeiger", L"Aufstellung"};
    opt.menu_items.push_back({kPortraitCmd, L"Manager-&Porträt-Assistent…", 1});
    Hooks hk;
    hk.layout = [] { layout(); };
    hk.page_changed = [](int page) {
        if (page == 0) rebuild_names();
        if (page == 1) rebuild_players();
        if (page == 5) wav_rebuild();
        if (page >= kExtraFirstPage && page <= kExtraLastPage) extra_page_changed(page);
    };
    hk.message = on_message;
    hk.dirty = [] { return any_dirty(); };
    hk.save = [] { return save_all(); };
    // undo of the picture page (GFX.BIN) is available in the menu and toolbar while that page is shown
    hk.can_undo = [] { return G.page() == 3 && S.gfx_ok && S.gfx->can_undo(); };
    hk.can_redo = [] { return G.page() == 3 && S.gfx_ok && S.gfx->can_redo(); };
    hk.undo = [] { SendMessageW(S.main, WM_COMMAND, G_UNDO, 0); };
    hk.redo = [] { SendMessageW(S.main, WM_COMMAND, G_REDO, 0); };
    if (!G.create(inst, opt, hk)) return 1;
    S.main = G.main;
    S.tab = G.tab;
    S.status = G.status;
    S.font = G.font;

    // names
    S.n_table = make(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, N_TABLE);
    for (const wchar_t* t : {L"Vereine", L"Schiedsrichter", L"Stadien", L"Städte (Zusatznamen)"}) SendMessageW(S.n_table, CB_ADDSTRING, 0, LPARAM(t));
    SendMessageW(S.n_table, CB_SETCURSEL, 0, 0);
    S.n_league = make(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, N_LEAGUE);
    SendMessageW(S.n_league, CB_ADDSTRING, 0, LPARAM(L"Alle Vereine"));
    for (const auto& lg : leagues(false)) SendMessageW(S.n_league, CB_ADDSTRING, 0, LPARAM(widen(lg.name + " (" + std::to_string(lg.count) + ")").c_str()));
    SendMessageW(S.n_league, CB_ADDSTRING, 0, LPARAM(L"Ohne Liga"));
    SendMessageW(S.n_league, CB_SETCURSEL, 0, 0);
    S.n_list = make_list(N_LIST, {{L"Nr", 60}, {L"Name", 500}});
    S.n_label = make(L"STATIC", L"Name", SS_LEFT, N_LABEL);
    S.n_crest = make(L"EddiBm98Crest", L"", WS_BORDER, N_CREST);
    S.n_crestinfo = make(L"STATIC", L"", SS_LEFT, N_CRESTINFO);
    S.n_crestbtn = make(L"BUTTON", L"Wappen-Assistent…", BS_PUSHBUTTON | WS_TABSTOP, N_CRESTBTN);
    S.n_crestassign = make(L"BUTTON", L"Anderes Wappen zuweisen…", BS_PUSHBUTTON | WS_TABSTOP, N_CRESTASSIGN);
    S.n_edit = make(L"EDIT", L"", WS_BORDER | ES_AUTOHSCROLL | WS_TABSTOP, N_EDIT);
    S.n_apply = make(L"BUTTON", L"Übernehmen", BS_PUSHBUTTON | WS_TABSTOP, N_APPLY);
    // players
    S.p_filter = make(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, P_FILTER);
    SendMessageW(S.p_filter, CB_ADDSTRING, 0, LPARAM(L"Alle Spieler"));
    SendMessageW(S.p_filter, CB_ADDSTRING, 0, LPARAM(L"Ohne Verein"));
    if (S.db_ok)
        for (size_t c = 0; c < 138; ++c) SendMessageW(S.p_filter, CB_ADDSTRING, 0, LPARAM(widen(leagues(false)[size_t(league_of(c, false))].name + " – " + S.db->name(0, c)).c_str()));
    SendMessageW(S.p_filter, CB_SETCURSEL, 0, 0);
    S.p_list = make_list(P_LIST, {{L"Nr", 60}, {L"Name", 240}, {L"Position", 100}, {L"Verein", 300}});
    S.p_labels[0] = make(L"STATIC", L"Name", SS_LEFT, P_LABEL1);
    S.p_name = make(L"EDIT", L"", WS_BORDER | ES_AUTOHSCROLL | WS_TABSTOP, P_NAME);
    S.p_labels[1] = make(L"STATIC", L"Position", SS_LEFT, P_LABEL2);
    S.p_pos = make(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_TABSTOP, P_POS);
    for (auto s : kPos) SendMessageW(S.p_pos, CB_ADDSTRING, 0, LPARAM(s));
    S.p_apply = make(L"BUTTON", L"Übernehmen", BS_PUSHBUTTON | WS_TABSTOP, P_APPLY);
    S.p_photo = make(L"BUTTON", L"Spielerfoto ändern…", BS_PUSHBUTTON | WS_TABSTOP, P_PHOTO);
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
    {
        ExtraHost xh;
        xh.inst = inst;
        xh.main = S.main;
        xh.font = S.font;
        xh.folder = folder;
        xh.status = [](const std::string& s) { set_status(s); };
        xh.changed = [] { update_title(); };
        xh.save_doc = []() -> Bm98SaveDoc* { return sv_loaded() ? S.sv.get() : nullptr; };
        extra_init(xh);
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
    // savegame
    S.v_open = make(L"BUTTON", L"Spielstand öffnen…", BS_PUSHBUTTON | WS_TABSTOP, V_OPEN);
    S.v_path = make(L"STATIC", L"", SS_LEFT | SS_PATHELLIPSIS, V_PATH);
    S.v_info = make(L"STATIC", L"", SS_LEFT | SS_ENDELLIPSIS, V_INFO);
    S.v_l[0] = make(L"STATIC", L"Manager", SS_LEFT, V_L1);
    S.v_mgr = make(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_TABSTOP, V_MGR);
    for (int i = 1; i <= 4; ++i) SendMessageW(S.v_mgr, CB_ADDSTRING, 0, LPARAM((L"Manager " + std::to_wstring(i)).c_str()));
    SendMessageW(S.v_mgr, CB_ADDSTRING, 0, LPARAM(L"Hilfskontext"));
    SendMessageW(S.v_mgr, CB_SETCURSEL, 0, 0);
    S.v_l[1] = make(L"STATIC", L"Kasse", SS_LEFT, V_L2);
    S.v_cash = make(L"EDIT", L"", WS_BORDER | ES_AUTOHSCROLL | WS_TABSTOP, V_CASH);
    S.v_l[2] = make(L"STATIC", L"Kreditlimit", SS_LEFT, V_L3);
    S.v_limit = make(L"EDIT", L"", WS_BORDER | ES_AUTOHSCROLL | WS_TABSTOP, V_LIMIT);
    S.v_l[3] = make(L"STATIC", L"Tageszähler", SS_LEFT, V_L4);
    S.v_day = make(L"EDIT", L"", WS_BORDER | ES_AUTOHSCROLL | WS_TABSTOP, V_DAY);
    S.v_apply = make(L"BUTTON", L"Werte übernehmen", BS_PUSHBUTTON | WS_TABSTOP, V_APPLY);
    S.v_pool = make(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, V_POOL);
    for (const wchar_t* t : {L"Vereine", L"Spieler", L"Schiedsrichter", L"Stadien"}) SendMessageW(S.v_pool, CB_ADDSTRING, 0, LPARAM(t));
    SendMessageW(S.v_pool, CB_SETCURSEL, 0, 0);
    S.v_list = make_list(V_LIST, {{L"Nr", 60}, {L"Name", 500}});
    S.v_l[4] = make(L"STATIC", L"Name", SS_LEFT, V_L5);
    S.v_name = make(L"EDIT", L"", WS_BORDER | ES_AUTOHSCROLL | WS_TABSTOP, V_NAME);
    S.v_nameapply = make(L"BUTTON", L"Übernehmen", BS_PUSHBUTTON | WS_TABSTOP, V_NAMEAPPLY);
    sv_refresh_info();
    sv_enable(false);
    // sounds
    S.w_folder = make(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_TABSTOP, W_FOLDER);
    for (const wchar_t* t : {L"SOUNDS (Effekte)", L"KOMMENT (Kommentator)", L"CDSOUND (Stimmung)"}) SendMessageW(S.w_folder, CB_ADDSTRING, 0, LPARAM(t));
    SendMessageW(S.w_folder, CB_SETCURSEL, 0, 0);
    S.w_list = make_list(W_LIST, {{L"Datei", 160}, {L"Größe", 90}, {L"Format", 220}, {L"Dauer", 80}});
    S.w_play = make(L"BUTTON", L"Abspielen", BS_PUSHBUTTON | WS_TABSTOP, W_PLAY);
    S.w_stop = make(L"BUTTON", L"Stopp", BS_PUSHBUTTON | WS_TABSTOP, W_STOP);
    S.w_export = make(L"BUTTON", L"Als WAV speichern…", BS_PUSHBUTTON | WS_TABSTOP, W_EXPORT);
    S.w_replace = make(L"BUTTON", L"Durch WAV ersetzen…", BS_PUSHBUTTON | WS_TABSTOP, W_REPLACE);
    S.w_info = make(L"STATIC", L"", SS_LEFT | SS_ENDELLIPSIS, W_INFO);
    wav_enable();
    // manager photos
    S.x_list = make_list(X_LIST, {{L"Datei", 90}, {L"Größe", 90}});
    S.x_pic = make(L"EddiBm98Pic", L"", WS_BORDER, X_PIC);
    S.x_export = make(L"BUTTON", L"Als PNG speichern…", BS_PUSHBUTTON | WS_TABSTOP, X_EXPORT);
    S.x_import = make(L"BUTTON", L"Aus PNG ersetzen…", BS_PUSHBUTTON | WS_TABSTOP, X_IMPORT);
    S.x_reset = make(L"BUTTON", L"Auf Original", BS_PUSHBUTTON | WS_TABSTOP, X_RESET);
    S.x_wiz = make(L"BUTTON", L"Porträt-Assistent…", BS_PUSHBUTTON | WS_TABSTOP, X_WIZARD);
    S.x_info = make(L"STATIC", L"", SS_LEFT, X_INFO);
    S.pcx = std::make_unique<Bm98PcxDoc>(folder);
    S.pcx->load();
    ListView_SetItemCountEx(S.x_list, int(S.pcx->count()), 0);
    if (S.pcx->count()) ListView_SetItemState(S.x_list, 0, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
    pcx_preview();
    // icon sheets
    S.y_folder = make(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_TABSTOP, Y_FOLDER);
    for (const wchar_t* t : {L"WAPPEN (Vereinswappen)", L"FASTGFX (Symbole)", L"GRAFIK (Bilder)", L"GRAFIK (ALPHA-Überlagerungen)", L"GRAFIK (Rohbilder)", L"SPBILDER (Spielerbilder)", L"GRAFIK (Kacheln ALPHA0, 50, 51)"}) SendMessageW(S.y_folder, CB_ADDSTRING, 0, LPARAM(t));
    SendMessageW(S.y_folder, CB_SETCURSEL, 0, 0);
    S.y_list = make_list(Y_LIST, {{L"Datei", 120}, {L"Größe", 100}});
    S.y_pic = make(L"EddiBm98Pic2", L"", WS_BORDER, Y_PIC);
    S.y_export = make(L"BUTTON", L"Als PNG speichern…", BS_PUSHBUTTON | WS_TABSTOP, Y_EXPORT);
    S.y_import = make(L"BUTTON", L"Aus PNG ersetzen…", BS_PUSHBUTTON | WS_TABSTOP, Y_IMPORT);
    S.y_reset = make(L"BUTTON", L"Datei auf Original", BS_PUSHBUTTON | WS_TABSTOP, Y_RESET);
    S.y_crest = make(L"BUTTON", L"Wappen-Assistent…", BS_PUSHBUTTON | WS_TABSTOP, Y_CREST);
    S.y_info = make(L"STATIC", L"", SS_LEFT | SS_ENDELLIPSIS, Y_INFO);
    S.all = std::make_unique<Bm98AllDoc>(folder);
    all_rebuild();
    // fonts
    S.fnt = std::make_unique<Bm98FontDoc>(folder);
    S.fnt->load();
    S.z_file = make(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, Z_FILE);
    for (size_t i = 0; i < S.fnt->count(); ++i) SendMessageW(S.z_file, CB_ADDSTRING, 0, LPARAM(widen(S.fnt->name(i)).c_str()));
    SendMessageW(S.z_file, CB_SETCURSEL, 0, 0);
    S.z_list = make_list(Z_LIST, {{L"Zeichen", 90}, {L"Code", 50}, {L"Breite", 50}});
    S.z_canvas = make(L"EddiBm98Glyph", L"", WS_BORDER, Z_CANVAS);
    S.z_sample = make(L"EddiBm98Sample", L"", WS_BORDER, Z_SAMPLE);
    S.z_color = make(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, Z_COLOR);
    S.z_export = make(L"BUTTON", L"Streifen als PNG…", BS_PUSHBUTTON | WS_TABSTOP, Z_EXPORT);
    S.z_import = make(L"BUTTON", L"Streifen aus PNG…", BS_PUSHBUTTON | WS_TABSTOP, Z_IMPORT);
    S.z_reset = make(L"BUTTON", L"Auf Original", BS_PUSHBUTTON | WS_TABSTOP, Z_RESET);
    S.z_info = make(L"STATIC", L"", SS_LEFT | SS_ENDELLIPSIS, Z_INFO);
    fnt_select_file();
    if (S.gfx_ok) ListView_SetItemCountEx(S.g_list, int(S.gfx->count()), 0);
    refresh_gfx();
    rebuild_names();
    rebuild_players();

    {   // test aid: EDDIS_SAVE opens a savegame at start (used for screenshots)
        wchar_t sp[MAX_PATH * 2];
        if (GetEnvironmentVariableW(L"EDDIS_SAVE", sp, MAX_PATH * 2)) sv_load(fs::path(sp));
    }
    layout();
    update_title();
    set_status(S.db_ok ? S.db->status() : "M3D.MAN konnte nicht gelesen werden: " + S.db->status());
    return G.run(show_cmd);
}

} // namespace eddi::ui
