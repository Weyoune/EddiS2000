// SPDX-License-Identifier: GPL-3.0-only
// EddiS2000 front end (Win32, Common Controls 6). Detects the game folder and shows the pages of
// the matching game module. BMH: Vereine and Spieler (M3D.MAN) and Savegame (.FBM: managers,
// money, players). EM: starts the existing em_editor.
#define NOMINMAX
#include <windows.h>
#include <commctrl.h>
#include <commdlg.h>
#include <shlobj.h>
#include <uxtheme.h>

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "core/game_module.hpp"
#include "core/leagues.hpp"
#include "editor/bmh_db_doc.hpp"
#include "editor/bmh_save_doc.hpp"
#include "editor/eddi_assets.hpp"
#include "editor/eddi_savepages.hpp"
#include "editor/eddi_bm98.hpp"
#include "editor/eddi_bmp.hpp"
#include "editor/eddi_crest.hpp"
#include "editor/eddi_desktop.hpp"
#include "editor/eddi_fonts.hpp"
#include "editor/eddi_portrait_wizard.hpp"
#include "editor/em_portrait_hook.hpp"
#include "editor/eddi_texts.hpp"
#include "editor/ui_shell.hpp"

#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "uxtheme.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "comdlg32.lib")

// Eishockey Manager pages: win_main.cpp compiled with its wWinMain renamed.
extern "C" int WINAPI em_editor_main(HINSTANCE, HINSTANCE, PWSTR, int);  // MSVC gives wWinMain C linkage

namespace fs = std::filesystem;
using eddi::BmhDbDoc;
using eddi::BmhSaveDoc;
using eddi::PlayerValues;
namespace ui = eddi::ui;

namespace {

enum {
    IDC_TAB = 100, IDC_STATUS, IDC_CLUBS, IDC_APPLY_CLUB, IDC_C_NAME, IDC_C_KIT, IDC_C_SS, IDC_C_SL,
    IDC_SG_OPEN, IDC_SG_MGR, IDC_SG_MNAME, IDC_SG_BAL, IDC_SG_APPLY,
    IDC_N_SRC, IDC_N_KIND, IDC_N_LIST, IDC_N_NAME, IDC_N_APPLY, IDC_C_LEAGUE,
    IDM_SAVE = 200, IDM_REVERT, IDM_EXIT, IDM_OPENSAVE,
    // Player pages: id = kPlayerBase + page * 32 + control
    kPlayerBase = 1000,
};
enum PCtl { P_LIST, P_FILTER, P_NAME, P_POS, P_NAT, P_AGE, P_FO, P_TE, P_KO, P_BONUS, P_SKILL0, P_APPLY = P_SKILL0 + 7, P_MOVE, P_MOVEBTN, P_SWAPNO, P_SWAPBTN };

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

const wchar_t* kPos[] = {L"Torwart", L"Abwehr", L"Mittelfeld", L"Sturm"};
const wchar_t* kSkill[] = {L"Teamplay", L"Tempo", L"Schuss", L"Pass", L"Zweikampf", L"Freistoß", L"Ecke"};

struct App;
App* g = nullptr;

// Where a player list gets its data from: the database (M3D.MAN) or a savegame (.FBM).
struct PlayerSource {
    std::function<bool()> available;
    std::function<size_t()> count;
    std::function<PlayerValues(size_t)> get;
    std::function<bool(size_t, const PlayerValues&)> set;
    std::function<int(size_t)> club_of;
    std::function<std::string(size_t)> club_name;
    std::function<size_t()> club_total;  // clubs offered in the filter (league clubs)
    std::function<int(size_t)> strength;
    // Move a player to club `to` (swap < 0) or exchange him with player `swap`; false = refused (status says why)
    std::function<bool(size_t id, int to, long swap)> exchange;
    std::function<const std::string&()> status;
};

struct PlayerPage {
    int page_id = 0;  // number used in the control ids
    PlayerSource src;
    HWND ctl[P_SWAPBTN + 1]{};
    std::vector<HWND> labels;
    std::vector<size_t> shown;
    long sel = -1;
    bool filling = false;
};

struct App {
    HINSTANCE inst{};
    HWND main{}, tab{}, status{};
    HFONT font{};
    eddi::GameInfo game;
    std::unique_ptr<BmhDbDoc> db;
    std::unique_ptr<BmhSaveDoc> save;
    // Vereine page
    HWND clubs{}, c_name{}, c_kit{}, c_ss{}, c_sl{}, c_apply{}, c_league{};
    std::vector<size_t> club_rows;  // clubs shown in the list (league filter): row -> club id
    std::vector<HWND> c_labels;
    int sel_club = -1;
    bool filling_club = false;
    // Savegame page extras
    HWND sg_open{}, sg_file{}, sg_mgr{}, sg_name{}, sg_bal{}, sg_fixed{}, sg_stock{}, sg_apply{};
    std::vector<HWND> sg_labels;
    // Names page (referees, stadiums) of the database or the open savegame
    HWND n_src{}, n_kind{}, n_list{}, n_name{}, n_apply{};
    std::vector<HWND> n_labels;
    int sel_name = -1;
    PlayerPage pp[2];  // 0 = database players, 1 = savegame players
    std::wstring buf;
};

ui::Shell G;   // the common window frame (menu, toolbar, tabs, status bar)

void set_status(const std::string& s) { G.set_status(s); }

HWND make(const wchar_t* cls, const wchar_t* text, DWORD style, int id) {
    HWND h = CreateWindowExW(0, cls, text, WS_CHILD | style, 0, 0, 10, 10, g->main, HMENU(INT_PTR(id)), g->inst, nullptr);
    SendMessageW(h, WM_SETFONT, WPARAM(g->font), TRUE);
    return h;
}
HWND label(std::vector<HWND>& v, const wchar_t* t) {
    HWND h = make(L"STATIC", t, SS_LEFT, 0);
    v.push_back(h);
    return h;
}
int get_int(HWND e, int fallback = 0) {
    wchar_t b[32];
    GetWindowTextW(e, b, 32);
    wchar_t* end;
    long v = wcstol(b, &end, 10);
    return end == b ? fallback : int(v);
}
void set_int(HWND e, int v) { SetWindowTextW(e, std::to_wstring(v).c_str()); }
std::wstring get_text(HWND e) {
    int n = GetWindowTextLengthW(e);
    std::wstring s(size_t(n) + 1, 0);
    GetWindowTextW(e, s.data(), n + 1);
    s.resize(size_t(n));
    return s;
}

bool any_dirty() { return (g->db && g->db->dirty()) || (g->save && g->save->dirty()) || ui::assets_dirty() || ui::desktop_dirty() || ui::crest_dirty() || ui::fonts_dirty() || ui::texts_dirty(); }

void update_title() { G.refresh(); }

void show(const std::vector<HWND>& v, bool on) {
    for (HWND h : v) ShowWindow(h, on ? SW_SHOW : SW_HIDE);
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

// ---- Vereine page -------------------------------------------------------------------------------
void fill_club_edit();
// Which clubs the list shows: all, one league, or the clubs outside league play.
void rebuild_clubs() {
    const size_t total = g->db->club_count();
    const LRESULT sel = SendMessageW(g->c_league, CB_GETCURSEL, 0, 0);
    const size_t nl = eddi::leagues(g->game.english).size();
    g->club_rows.clear();
    for (size_t c = 0; c < total; ++c) {
        const int l = eddi::league_of(c, g->game.english);
        if (sel <= 0 || (sel <= LRESULT(nl) && l == int(sel) - 1) || (sel == LRESULT(nl) + 1 && l < 0)) g->club_rows.push_back(c);
    }
    g->sel_club = -1;
    ListView_SetItemCountEx(g->clubs, int(g->club_rows.size()), 0);
    InvalidateRect(g->clubs, nullptr, TRUE);
    fill_club_edit();
}

void fill_club_edit() {
    g->filling_club = true;
    bool ok = g->sel_club >= 0;
    for (HWND h : {g->c_name, g->c_kit, g->c_ss, g->c_sl, g->c_apply}) EnableWindow(h, ok);
    if (ok) {
        size_t i = size_t(g->sel_club);
        SetWindowTextW(g->c_name, widen(g->db->club_name(i)).c_str());
        set_int(g->c_kit, g->db->club_kit(i));
        auto [s, l] = g->db->club_short_range(i);
        set_int(g->c_ss, s);
        set_int(g->c_sl, l);
        EnableWindow(g->c_ss, g->db->has_short_name(i));
        EnableWindow(g->c_sl, g->db->has_short_name(i));
    }
    g->filling_club = false;
}

void apply_club() {
    if (g->sel_club < 0) return;
    size_t i = size_t(g->sel_club);
    bool ok = g->db->set_club(i, narrow(get_text(g->c_name)), get_int(g->c_kit), get_int(g->c_ss), std::max(1, get_int(g->c_sl, 1)));
    set_status(ok ? "Verein übernommen" : g->db->status());
    for (size_t r = 0; r < g->club_rows.size(); ++r)
        if (g->club_rows[r] == i) ListView_RedrawItems(g->clubs, int(r), int(r));
    update_title();
}

// ---- Player pages (database and savegame) -----------------------------------------------------
int pid(PlayerPage& p, int c) { return kPlayerBase + p.page_id * 32 + c; }

void create_player_page(PlayerPage& p) {
    p.ctl[P_LIST] = make_list(pid(p, P_LIST), {{L"Nr", 50}, {L"Name", 200}, {L"Pos", 90}, {L"Alter", 50}, {L"Nat", 45}, {L"FO", 40}, {L"TE", 40}, {L"KO", 40}, {L"STÄ", 45}, {L"Verein", 240}});
    p.ctl[P_FILTER] = make(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, pid(p, P_FILTER));
    p.ctl[P_NAME] = make(L"EDIT", L"", WS_BORDER | ES_AUTOHSCROLL | WS_TABSTOP, pid(p, P_NAME));
    p.ctl[P_POS] = make(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_TABSTOP, pid(p, P_POS));
    for (auto s : kPos) SendMessageW(p.ctl[P_POS], CB_ADDSTRING, 0, LPARAM(s));
    for (int c : {P_NAT, P_AGE, P_FO, P_TE, P_KO, P_BONUS}) p.ctl[c] = make(L"EDIT", L"", WS_BORDER | ES_NUMBER | WS_TABSTOP, pid(p, c));
    for (int s = 0; s < 7; ++s) p.ctl[P_SKILL0 + s] = make(L"EDIT", L"", WS_BORDER | ES_NUMBER | WS_TABSTOP, pid(p, P_SKILL0 + s));
    p.ctl[P_APPLY] = make(L"BUTTON", L"Übernehmen", BS_PUSHBUTTON | WS_TABSTOP, pid(p, P_APPLY));
    p.ctl[P_MOVE] = make(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, pid(p, P_MOVE));
    p.ctl[P_MOVEBTN] = make(L"BUTTON", L"Verein wechseln", BS_PUSHBUTTON | WS_TABSTOP, pid(p, P_MOVEBTN));
    p.ctl[P_SWAPNO] = make(L"EDIT", L"", WS_BORDER | ES_NUMBER | WS_TABSTOP, pid(p, P_SWAPNO));
    p.ctl[P_SWAPBTN] = make(L"BUTTON", L"Tauschen", BS_PUSHBUTTON | WS_TABSTOP, pid(p, P_SWAPBTN));
    for (auto t : {L"Name", L"Position", L"Nation", L"Alter", L"Form", L"Technik", L"Kondition", L"Bonus"}) label(p.labels, t);
    for (auto s : kSkill) label(p.labels, s);
    label(p.labels, L"Zu Verein"); label(p.labels, L"oder Tausch mit Nr");
    SendMessageW(p.ctl[P_FILTER], CB_ADDSTRING, 0, LPARAM(L"Alle Spieler"));
    SendMessageW(p.ctl[P_FILTER], CB_ADDSTRING, 0, LPARAM(L"Ohne Verein"));
    SendMessageW(p.ctl[P_FILTER], CB_SETCURSEL, 0, 0);
}

void fill_filter(PlayerPage& p) {
    HWND f = p.ctl[P_FILTER];
    while (SendMessageW(f, CB_GETCOUNT, 0, 0) > 2) SendMessageW(f, CB_DELETESTRING, 2, 0);
    SendMessageW(p.ctl[P_MOVE], CB_RESETCONTENT, 0, 0);
    if (p.src.available()) {
        size_t n = p.src.club_total();
        for (size_t c = 0; c < n; ++c) {
            std::string ln = eddi::league_name_of(c, g->game.english);
            std::wstring nm = widen((ln.empty() ? std::string() : ln + " – ") + p.src.club_name(c));  // league prefix keeps the list sortable by eye
            SendMessageW(f, CB_ADDSTRING, 0, LPARAM(nm.c_str()));
            SendMessageW(p.ctl[P_MOVE], CB_ADDSTRING, 0, LPARAM(nm.c_str()));
        }
        SendMessageW(p.ctl[P_MOVE], CB_SETCURSEL, 0, 0);
    }
    SendMessageW(f, CB_SETCURSEL, 0, 0);
}

void fill_player_edit(PlayerPage& p) {
    p.filling = true;
    bool ok = p.sel >= 0 && size_t(p.sel) < p.shown.size();
    for (int c = P_NAME; c <= P_APPLY; ++c) EnableWindow(p.ctl[c], ok);
    for (int c : {P_MOVE, P_MOVEBTN, P_SWAPNO, P_SWAPBTN}) EnableWindow(p.ctl[c], ok);
    if (ok) {
        PlayerValues v = p.src.get(p.shown[size_t(p.sel)]);
        SetWindowTextW(p.ctl[P_NAME], widen(v.name).c_str());
        SendMessageW(p.ctl[P_POS], CB_SETCURSEL, size_t(v.position), 0);
        set_int(p.ctl[P_NAT], v.nation);
        set_int(p.ctl[P_AGE], v.age);
        set_int(p.ctl[P_FO], v.form);
        set_int(p.ctl[P_TE], v.technique);
        set_int(p.ctl[P_KO], v.condition);
        set_int(p.ctl[P_BONUS], v.bonus);
        for (int s = 0; s < 7; ++s) set_int(p.ctl[P_SKILL0 + s], v.skills[size_t(s)]);
    }
    p.filling = false;
}

void rebuild_players(PlayerPage& p) {
    p.shown.clear();
    p.sel = -1;
    if (p.src.available()) {
        int f = int(SendMessageW(p.ctl[P_FILTER], CB_GETCURSEL, 0, 0));  // 0 all, 1 without club, 2.. club f-2
        for (size_t id = 0; id < p.src.count(); ++id) {
            int c = p.src.club_of(id);
            if (f <= 0 || (f == 1 && c < 0) || (f >= 2 && c == f - 2)) p.shown.push_back(id);
        }
    }
    ListView_SetItemCountEx(p.ctl[P_LIST], int(p.shown.size()), 0);
    InvalidateRect(p.ctl[P_LIST], nullptr, TRUE);
    fill_player_edit(p);
}

void apply_player(PlayerPage& p) {
    if (p.sel < 0) return;
    size_t id = p.shown[size_t(p.sel)];
    PlayerValues v;
    v.name = narrow(get_text(p.ctl[P_NAME]));
    v.position = int(SendMessageW(p.ctl[P_POS], CB_GETCURSEL, 0, 0));
    v.nation = get_int(p.ctl[P_NAT]);
    v.age = get_int(p.ctl[P_AGE]);
    v.form = get_int(p.ctl[P_FO]);
    v.technique = get_int(p.ctl[P_TE]);
    v.condition = get_int(p.ctl[P_KO]);
    v.bonus = get_int(p.ctl[P_BONUS]);
    for (int s = 0; s < 7; ++s) v.skills[size_t(s)] = get_int(p.ctl[P_SKILL0 + s]);
    bool ok = p.src.set(id, v);
    set_status(ok ? "Spieler übernommen" : p.src.status());
    ListView_RedrawItems(p.ctl[P_LIST], int(p.sel), int(p.sel));
    update_title();
}

// ---- Savegame manager row -----------------------------------------------------------------------
void fill_manager_edit() {
    bool ok = g->save != nullptr;
    for (HWND h : {g->sg_mgr, g->sg_name, g->sg_bal, g->sg_fixed, g->sg_stock, g->sg_apply}) EnableWindow(h, ok);
    if (!ok) return;
    int slot = int(SendMessageW(g->sg_mgr, CB_GETCURSEL, 0, 0));
    if (slot < 0) return;
    SetWindowTextW(g->sg_name, widen(g->save->manager_name(slot)).c_str());
    set_int(g->sg_bal, g->save->balance(slot));
    set_int(g->sg_fixed, g->save->fixed_deposit(slot));
    set_int(g->sg_stock, g->save->stocks(slot));
}

void reload_save_ui() {
    SendMessageW(g->sg_mgr, CB_RESETCONTENT, 0, 0);
    if (g->save) {
        for (int i = 0; i < g->save->manager_count(); ++i) {
            std::string label = std::to_string(i + 1) + ": " + g->save->manager_name(i);
            int club = g->save->manager_club(i);
            if (club >= 0) label += " (" + g->save->club_name(size_t(club)) + ")";
            SendMessageW(g->sg_mgr, CB_ADDSTRING, 0, LPARAM(widen(label).c_str()));
        }
        SendMessageW(g->sg_mgr, CB_SETCURSEL, 0, 0);
        SetWindowTextW(g->sg_file, g->save->file().filename().c_str());
    } else {
        SetWindowTextW(g->sg_file, L"(kein Savegame geöffnet)");
    }
    ui::savepages_reload();
    ui::crest_refresh_all();
    ui::desktop_reload();
    fill_manager_edit();
    fill_filter(g->pp[1]);
    rebuild_players(g->pp[1]);
}

constexpr int kPortraitCmd = 9190;   // menu Bearbeiten: portrait wizard
void portrait_wizard();
bool em_portrait(HWND parent, const wchar_t* folder);
bool confirm_discard();

void open_save(const fs::path& path) {
    auto doc = std::make_unique<BmhSaveDoc>(path);
    if (!doc->load()) {
        MessageBoxW(g->main, widen(doc->status()).c_str(), L"EddiS2000", MB_OK | MB_ICONERROR);
        return;
    }
    g->save = std::move(doc);
    reload_save_ui();
    set_status(g->save->status());
    update_title();
}

void choose_save() {
    if (g->save && g->save->dirty() && !confirm_discard()) return;
    wchar_t file[MAX_PATH] = L"";
    OPENFILENAMEW o{sizeof o};
    o.hwndOwner = g->main;
    o.lpstrFilter = L"BMH-Savegames (*.FBM)\0*.FBM\0Alle Dateien\0*.*\0";
    o.lpstrFile = file;
    o.nMaxFile = MAX_PATH;
    std::wstring dir = g->game.folder.wstring();
    o.lpstrInitialDir = dir.c_str();
    o.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (GetOpenFileNameW(&o)) open_save(file);
}

void apply_manager() {
    if (!g->save) return;
    int slot = int(SendMessageW(g->sg_mgr, CB_GETCURSEL, 0, 0));
    if (slot < 0) return;
    bool ok = g->save->set_manager_name(slot, narrow(get_text(g->sg_name))) && g->save->set_balance(slot, get_int(g->sg_bal)) &&
              g->save->set_fixed_deposit(slot, get_int(g->sg_fixed)) && g->save->set_stocks(slot, get_int(g->sg_stock));
    set_status(ok ? "Manager übernommen" : g->save->status());
    update_title();
}

// ---- Names page: referees and stadiums of the database or the open savegame -----------------------
bool names_use_save() { return SendMessageW(g->n_src, CB_GETCURSEL, 0, 0) == 1; }
eddi::NameKind names_kind() { return SendMessageW(g->n_kind, CB_GETCURSEL, 0, 0) == 0 ? eddi::NameKind::Referee : eddi::NameKind::Stadium; }
size_t names_count() {
    if (names_use_save()) return g->save ? g->save->name_count(names_kind()) : 0;
    return g->db->name_count(names_kind());
}
std::string names_get(size_t i) { return names_use_save() ? g->save->name(names_kind(), i) : g->db->name(names_kind(), i); }

void fill_names_edit() {
    bool ok = g->sel_name >= 0 && size_t(g->sel_name) < names_count();
    EnableWindow(g->n_name, ok);
    EnableWindow(g->n_apply, ok);
    SetWindowTextW(g->n_name, ok ? widen(names_get(size_t(g->sel_name))).c_str() : L"");
}

void rebuild_names() {
    g->sel_name = -1;
    ListView_SetItemCountEx(g->n_list, int(names_count()), 0);
    InvalidateRect(g->n_list, nullptr, TRUE);
    fill_names_edit();
}

void apply_name() {
    if (g->sel_name < 0) return;
    std::string v = narrow(get_text(g->n_name));
    size_t i = size_t(g->sel_name);
    bool ok = names_use_save() ? g->save->set_name(names_kind(), i, v) : g->db->set_name(names_kind(), i, v);
    set_status(ok ? "Name übernommen" : (names_use_save() ? g->save->status() : g->db->status()));
    ListView_RedrawItems(g->n_list, int(i), int(i));
    update_title();
}

// ---- Layout -------------------------------------------------------------------------------------
void place_player_page(PlayerPage& p, int W, int H, int top) {
    int sh = 22, editH = 150;
    int listH = std::max(100, H - sh - top - editH - 8);
    int y = top + listH + 8;
    MoveWindow(p.ctl[P_FILTER], 4, top, 300, 300, TRUE);
    MoveWindow(p.ctl[P_LIST], 4, top + 26, W - 8, listH - 26, TRUE);
    size_t li = 0;
    auto put = [&](HWND ctl, int x, int yy, int lw, int cw) {
        MoveWindow(p.labels[li], x, yy + 3, lw, 18, TRUE);
        li++;
        MoveWindow(ctl, x + lw, yy, cw, 22, TRUE);
    };
    put(p.ctl[P_NAME], 8, y, 50, 200);
    put(p.ctl[P_POS], 8 + 270, y, 60, 110);
    put(p.ctl[P_NAT], 8 + 460, y, 70, 40);
    put(p.ctl[P_AGE], 8 + 590, y, 45, 40);
    int y2 = y + 28;
    put(p.ctl[P_FO], 8, y2, 50, 40);
    put(p.ctl[P_TE], 8 + 110, y2, 70, 40);
    put(p.ctl[P_KO], 8 + 250, y2, 70, 40);
    put(p.ctl[P_BONUS], 8 + 390, y2, 55, 40);
    int y3 = y + 56;
    for (int s = 0; s < 7; ++s) put(p.ctl[P_SKILL0 + s], 8 + s * 130, y3, 96, 28);
    MoveWindow(p.ctl[P_APPLY], 8, y + 90, 120, 26, TRUE);
    MoveWindow(p.labels[li], 160, y + 93, 70, 18, TRUE);
    MoveWindow(p.ctl[P_MOVE], 232, y + 90, 230, 300, TRUE);
    MoveWindow(p.ctl[P_MOVEBTN], 470, y + 90, 130, 26, TRUE);
    MoveWindow(p.labels[li + 1], 620, y + 93, 130, 18, TRUE);
    MoveWindow(p.ctl[P_SWAPNO], 755, y + 90, 60, 22, TRUE);
    MoveWindow(p.ctl[P_SWAPBTN], 825, y + 90, 100, 26, TRUE);
}

const std::string& page_id(int page) { return g->game.pages.at(size_t(page)).id; }

void show_page_controls(int page) {
    const std::string& id = page_id(page);
    show({g->clubs, g->c_league, g->c_name, g->c_kit, g->c_ss, g->c_sl, g->c_apply}, id == "clubs");
    show(g->c_labels, id == "clubs");
    for (int i = 0; i < 2; ++i) {
        PlayerPage& p = g->pp[i];
        bool on = id == (i == 0 ? "players" : "savegame");
        for (HWND h : p.ctl) ShowWindow(h, on ? SW_SHOW : SW_HIDE);
        show(p.labels, on);
    }
    show({g->sg_open, g->sg_file, g->sg_mgr, g->sg_name, g->sg_bal, g->sg_fixed, g->sg_stock, g->sg_apply}, id == "savegame");
    show(g->sg_labels, id == "savegame");
    show({g->n_src, g->n_kind, g->n_list, g->n_name, g->n_apply}, id == "names");
    show(g->n_labels, id == "names");
    ui::assets_show(id == "images" ? 0 : id == "palette" ? 1 : id == "sounds" ? 2 : -1);
    ui::savepages_show(id);
    ui::desktop_show(id == "desktop");
    ui::crest_show(0, id == "clubs");
    ui::fonts_show(id == "fonts");
    ui::texts_show(id == "texts");
    ui::crest_show(1, id == "table");
}

void layout() {
    const RECT rc = G.content();   // below the toolbar and tabs, above the status bar
    const int sh = 22;             // the page code below measures from the bottom edge of the window: H - sh is the bottom of the page area
    int W = rc.right, H = rc.bottom + sh, top = rc.top + 4;
    int page = TabCtrl_GetCurSel(g->tab);
    show_page_controls(page);
    const std::string& pid_ = page_id(page);
    if (pid_ == "clubs") {
        int editH = 215, listH = std::max(100, H - sh - top - editH - 8), y = top + listH + 8;
        ui::crest_layout(0, 470, y);
        MoveWindow(g->c_league, 4, top, 260, 300, TRUE);
        MoveWindow(g->clubs, 4, top + 28, W - 8, listH - 28, TRUE);
        auto put = [&](size_t li, HWND ctl, int x, int yy, int lw, int cw) {
            MoveWindow(g->c_labels[li], x, yy + 3, lw, 18, TRUE);
            MoveWindow(ctl, x + lw, yy, cw, 22, TRUE);
        };
        put(0, g->c_name, 8, y, 60, 280);
        put(1, g->c_kit, 8, y + 28, 60, 60);
        put(2, g->c_ss, 8 + 150, y + 28, 90, 50);
        put(3, g->c_sl, 8 + 310, y + 28, 70, 50);
        MoveWindow(g->c_apply, 8, y + 62, 120, 26, TRUE);
    } else if (pid_ == "players") {
        place_player_page(g->pp[0], W, H, top);
    } else if (pid_ == "savegame") {
        MoveWindow(g->sg_open, 8, top, 170, 26, TRUE);
        MoveWindow(g->sg_file, 190, top + 4, W - 200, 20, TRUE);
        int y = top + 34;
        MoveWindow(g->sg_mgr, 8, y, 300, 300, TRUE);
        MoveWindow(g->sg_labels[0], 320, y + 3, 50, 18, TRUE);
        MoveWindow(g->sg_name, 370, y, 180, 22, TRUE);
        MoveWindow(g->sg_labels[1], 565, y + 3, 70, 18, TRUE);
        MoveWindow(g->sg_bal, 635, y, 110, 22, TRUE);
        MoveWindow(g->sg_labels[2], 8, y + 33, 70, 18, TRUE);
        MoveWindow(g->sg_fixed, 80, y + 30, 110, 22, TRUE);
        MoveWindow(g->sg_labels[3], 205, y + 33, 60, 18, TRUE);
        MoveWindow(g->sg_stock, 270, y + 30, 110, 22, TRUE);
        MoveWindow(g->sg_apply, 760, y - 2, 110, 26, TRUE);
        place_player_page(g->pp[1], W, H, top + 98);
    } else if (pid_ == "names") {
        MoveWindow(g->n_src, 8, top, 220, 200, TRUE);
        MoveWindow(g->n_kind, 240, top, 220, 200, TRUE);
        MoveWindow(g->n_list, 4, top + 34, W - 8, std::max(100, H - 22 - top - 34 - 70), TRUE);
        int y = H - 22 - 60;
        MoveWindow(g->n_labels[0], 8, y + 3, 50, 18, TRUE);
        MoveWindow(g->n_name, 60, y, 300, 22, TRUE);
        MoveWindow(g->n_apply, 380, y - 2, 110, 26, TRUE);
    } else if (pid_ == "images" || pid_ == "palette" || pid_ == "sounds") {
        ui::assets_layout(pid_ == "images" ? ui::AssetPage::Images : pid_ == "palette" ? ui::AssetPage::Palette : ui::AssetPage::Sounds, 4, top, W - 8, H - sh - top - 4);
    } else if (pid_ == "desktop") {
        ui::desktop_layout(4, top, W - 8, H - sh - top - 4);
    } else {
        if (pid_ == "texts") {
            ui::texts_layout(4, top, W - 8, H - sh - top - 4);
        } else if (pid_ == "fonts") {
            ui::fonts_layout(4, top, W - 8, H - sh - top - 4);
        } else if (pid_ == "table") {
            ui::savepages_layout(pid_, 4, top, W - 8, H - sh - top - 4 - 235);
            ui::crest_layout(1, 8, H - sh - 4 - 225);
        } else {
            ui::savepages_layout(pid_, 4, top, W - 8, H - sh - top - 4);
        }
    }
}

void switch_page() {
    layout();
    int page = TabCtrl_GetCurSel(g->tab);
    if (page_id(page) == "players") rebuild_players(g->pp[0]);
    if (page_id(page) == "names") rebuild_names();
}

// ---- Setup --------------------------------------------------------------------------------------
void create_controls() {
    g->font = G.font;   // the frame (window, toolbar, tabs, status bar) already exists
    g->tab = G.tab;
    g->status = G.status;

    // Vereine
    g->clubs = make_list(IDC_CLUBS, {{L"Nr", 50}, {L"Verein", 280}, {L"Kurzname", 120}, {L"Trikot", 60}, {L"Spieler", 60}, {L"Liga", 140}});
    g->c_league = make(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, IDC_C_LEAGUE);
    SendMessageW(g->c_league, CB_ADDSTRING, 0, LPARAM(L"Alle Vereine"));
    for (const auto& lg : eddi::leagues(g->game.english)) SendMessageW(g->c_league, CB_ADDSTRING, 0, LPARAM(widen(lg.name + " (" + std::to_string(lg.count) + ")").c_str()));
    SendMessageW(g->c_league, CB_ADDSTRING, 0, LPARAM(L"Ohne Liga (Pokal, Nationalmannschaften ...)"));
    SendMessageW(g->c_league, CB_SETCURSEL, 0, 0);
    g->c_name = make(L"EDIT", L"", WS_BORDER | ES_AUTOHSCROLL | WS_TABSTOP, IDC_C_NAME);
    g->c_kit = make(L"EDIT", L"", WS_BORDER | ES_NUMBER | WS_TABSTOP, IDC_C_KIT);
    g->c_ss = make(L"EDIT", L"", WS_BORDER | ES_NUMBER | WS_TABSTOP, IDC_C_SS);
    g->c_sl = make(L"EDIT", L"", WS_BORDER | ES_NUMBER | WS_TABSTOP, IDC_C_SL);
    g->c_apply = make(L"BUTTON", L"Übernehmen", BS_PUSHBUTTON | WS_TABSTOP, IDC_APPLY_CLUB);
    for (auto t : {L"Name", L"Trikot", L"Kurzname ab", L"Länge"}) label(g->c_labels, t);

    // Spieler (database)
    g->pp[0].page_id = 0;
    g->pp[0].src = {
        [] { return g->db != nullptr; },
        [] { return g->db->player_count(); },
        [](size_t id) { return g->db->player(id); },
        [](size_t id, const PlayerValues& v) { return g->db->set_player(id, v); },
        [](size_t id) { return g->db->club_of(id); },
        [](size_t c) { return g->db->club_name(c); },
        [] { return size_t(g->db->database().counts.league_teams); },
        [](size_t id) { return g->db->strength(id); },
        [](size_t id, int to, long swap) { return g->db->move_player(id, to, int(swap)); },
        []() -> const std::string& { return g->db->status(); },
    };
    create_player_page(g->pp[0]);

    // Savegame: file row, manager row, players
    g->sg_open = make(L"BUTTON", L"Savegame öffnen…", BS_PUSHBUTTON | WS_TABSTOP, IDC_SG_OPEN);
    g->sg_file = make(L"STATIC", L"", SS_LEFT | SS_ENDELLIPSIS, 0);
    g->sg_mgr = make(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, IDC_SG_MGR);
    g->sg_name = make(L"EDIT", L"", WS_BORDER | ES_AUTOHSCROLL | WS_TABSTOP, IDC_SG_MNAME);
    g->sg_bal = make(L"EDIT", L"", WS_BORDER | WS_TABSTOP, IDC_SG_BAL);
    g->sg_fixed = make(L"EDIT", L"", WS_BORDER | WS_TABSTOP, IDC_SG_BAL + 100);
    g->sg_stock = make(L"EDIT", L"", WS_BORDER | WS_TABSTOP, IDC_SG_BAL + 101);
    g->sg_apply = make(L"BUTTON", L"Übernehmen", BS_PUSHBUTTON | WS_TABSTOP, IDC_SG_APPLY);
    for (auto t : {L"Name", L"Guthaben", L"Festgeld", L"Aktien"}) label(g->sg_labels, t);
    g->pp[1].page_id = 1;
    g->pp[1].src = {
        [] { return g->save != nullptr; },
        [] { return g->save->player_count(); },
        [](size_t id) { return g->save->player(id); },
        [](size_t id, const PlayerValues& v) { return g->save->set_player(id, v); },
        [](size_t id) { return g->save->club_of(id); },
        [](size_t c) { return g->save->club_name(c); },
        [] { return size_t(138); },
        [](size_t id) { return g->save->strength(id); },
        [](size_t id, int, long swap) { return g->save->exchange(id, swap); },
        []() -> const std::string& { return g->save->status(); },
    };
    create_player_page(g->pp[1]);

    g->n_src = make(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_TABSTOP, IDC_N_SRC);
    SendMessageW(g->n_src, CB_ADDSTRING, 0, LPARAM(L"Datenbank (M3D.MAN)"));
    SendMessageW(g->n_src, CB_ADDSTRING, 0, LPARAM(L"Geöffnetes Savegame"));
    SendMessageW(g->n_src, CB_SETCURSEL, 0, 0);
    g->n_kind = make(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_TABSTOP, IDC_N_KIND);
    SendMessageW(g->n_kind, CB_ADDSTRING, 0, LPARAM(L"Schiedsrichter"));
    SendMessageW(g->n_kind, CB_ADDSTRING, 0, LPARAM(L"Stadien"));
    SendMessageW(g->n_kind, CB_SETCURSEL, 0, 0);
    g->n_list = make_list(IDC_N_LIST, {{L"Nr", 60}, {L"Name", 400}});
    g->n_name = make(L"EDIT", L"", WS_BORDER | ES_AUTOHSCROLL | WS_TABSTOP, IDC_N_NAME);
    g->n_apply = make(L"BUTTON", L"Übernehmen", BS_PUSHBUTTON | WS_TABSTOP, IDC_N_APPLY);
    label(g->n_labels, L"Name");
    fill_filter(g->pp[0]);
    rebuild_clubs();
    reload_save_ui();
    fill_player_edit(g->pp[0]);
}

std::wstring dispinfo_text(HWND from, int row, int col) {
    if (from == g->clubs) {
        if (size_t(row) >= g->club_rows.size()) return L"";
        size_t i = g->club_rows[size_t(row)];
        switch (col) {
        case 0: return std::to_wstring(i);
        case 1: return widen(g->db->club_name(i));
        case 2: return widen(g->db->club_short_name(i));
        case 3: return std::to_wstring(g->db->club_kit(i));
        case 4: return i < g->db->database().counts.league_teams ? std::to_wstring(g->db->players_of(int(i)).size()) : L"";
        case 5: return widen(eddi::league_name_of(i, g->game.english));
        }
        return L"";
    }
    if (from == g->n_list) {
        if (col == 0) return std::to_wstring(row);
        return size_t(row) < names_count() ? widen(names_get(size_t(row))) : L"";
    }
    for (PlayerPage& p : g->pp) {
        if (from != p.ctl[P_LIST] || size_t(row) >= p.shown.size()) continue;
        size_t id = p.shown[size_t(row)];
        PlayerValues v = p.src.get(id);
        switch (col) {
        case 0: return std::to_wstring(id);
        case 1: return widen(v.name);
        case 2: return kPos[v.position];
        case 3: return std::to_wstring(v.age);
        case 4: return std::to_wstring(v.nation);
        case 5: return std::to_wstring(v.form);
        case 6: return std::to_wstring(v.technique);
        case 7: return std::to_wstring(v.condition);
        case 8: return std::to_wstring(p.src.strength(id));
        case 9: {
            int c = p.src.club_of(id);
            return c < 0 ? L"-" : widen(p.src.club_name(size_t(c)));
        }
        }
    }
    return L"";
}

bool save_now() {
    std::string msg;
    bool ok = true;
    if (ui::crest_dirty()) ok = ui::crest_save(msg) && ok;
    if (ui::fonts_dirty()) ok = ui::fonts_save(msg) && ok;
    if (ui::texts_dirty() || true) ok = ui::texts_save(msg) && ok;
    if (ui::desktop_dirty()) ok = ui::desktop_save(msg) && ok;  // before the savegame: a slot is written into it
    if (ui::assets_dirty()) ok = ui::assets_save(msg) && ok;
    if (g->db && g->db->dirty()) {
        auto dup = g->db->duplicate_player_names();
        if (!dup.empty()) {
            std::string list;
            for (size_t i = 0; i < dup.size() && i < 8; ++i) list += "\n  " + dup[i];
            std::wstring q = L"Diese Spielernamen kommen mehrfach vor (das Original hat sie teils selbst doppelt):" + widen(list) + L"\n\nTrotzdem speichern?";
            if (MessageBoxW(g->main, q.c_str(), L"EddiS2000", MB_YESNO | MB_ICONQUESTION) != IDYES) return false;
        }
        ok = g->db->save() && ok;
        msg += g->db->status() + "  ";
    }
    if (g->save && g->save->dirty()) {
        ok = g->save->save() && ok;
        msg += g->save->status();
    }
    set_status(msg.empty() ? "Nichts zu speichern" : msg);
    update_title();
    if (!ok) MessageBoxW(g->main, widen(msg).c_str(), L"EddiS2000", MB_OK | MB_ICONERROR);
    return ok;
}

bool confirm_discard() {
    if (!any_dirty()) return true;
    int r = MessageBoxW(g->main, L"Es gibt ungespeicherte Änderungen. Speichern?", L"EddiS2000", MB_YESNOCANCEL | MB_ICONQUESTION);
    if (r == IDCANCEL) return false;
    if (r == IDYES) return save_now();
    return true;
}

// the portrait wizard writes KB\26.VGA; the picture pages read their files again afterwards
void portrait_wizard() {
    if (ui::assets_dirty()) {
        MessageBoxW(g->main, L"Die Bilder haben noch nicht gespeicherte Änderungen. Bitte erst speichern (Strg+S), damit der Assistent nicht dagegen arbeitet.", L"Porträt-Assistent", MB_ICONINFORMATION);
        return;
    }
    std::string why;
    auto t = eddi::open_portraits(eddi::PortraitGame::BMH, g->game.folder, &why);
    if (!t) {
        MessageBoxW(g->main, widen("Die Manager-Bilder lassen sich nicht öffnen: " + why).c_str(), L"Porträt-Assistent", MB_ICONWARNING);
        return;
    }
    if (ui::run_portrait_wizard(g->main, std::move(t))) {
        ui::assets_revert();
        set_status("Manager-Porträt geschrieben (KB\\26.VGA)");
    }
}

// Eishockey Manager: the window of the original em_editor code asks for the wizard through a hook
bool em_portrait(HWND parent, const wchar_t* folder) {
    std::string why;
    auto t = eddi::open_portraits(eddi::PortraitGame::EM, folder, &why);
    if (!t) {
        MessageBoxW(parent, widen("Die Manager-Bilder lassen sich nicht öffnen: " + why).c_str(), L"Porträt-Assistent", MB_ICONWARNING);
        return false;
    }
    return ui::run_portrait_wizard(parent, std::move(t));
}

void revert_all() {
    if (any_dirty() && MessageBoxW(g->main, L"Änderungen verwerfen?", L"EddiS2000", MB_YESNO) != IDYES) return;
    g->db->revert();
    rebuild_clubs();
    rebuild_players(g->pp[0]);
    if (g->save) g->save->revert();
    reload_save_ui();
    ui::assets_revert();
    ui::desktop_revert();
    ui::crest_revert();
    ui::fonts_revert();
    ui::texts_revert();
    ui::crest_select(0, g->sel_club);
    update_title();
    set_status("Änderungen verworfen");
}

LRESULT wndproc_impl(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_COMMAND: {
        int id = LOWORD(w), code = HIWORD(w);
        if (ui::assets_command(id, code)) return 0;
        if (ui::savepages_command(id, code)) return 0;
        if (ui::desktop_command(id, code)) return 0;
        if (ui::crest_command(id, code)) return 0;
        if (ui::fonts_command(id, code)) return 0;
        if (ui::texts_command(id, code)) return 0;
        if (id == kPortraitCmd) { portrait_wizard(); return 0; }
        if (id == IDM_OPENSAVE || id == IDC_SG_OPEN) choose_save();
        else if (id == IDC_APPLY_CLUB) apply_club();
        else if (id == IDC_SG_APPLY) apply_manager();
        else if (id == IDC_N_APPLY) apply_name();
        else if (id == IDC_C_LEAGUE && code == CBN_SELCHANGE) rebuild_clubs();
        else if ((id == IDC_N_SRC || id == IDC_N_KIND) && code == CBN_SELCHANGE) rebuild_names();
        else if (id == IDC_SG_MGR && code == CBN_SELCHANGE) fill_manager_edit();
        else if (id >= kPlayerBase && id < kPlayerBase + 64) {
            PlayerPage& p = g->pp[(id - kPlayerBase) / 32];
            int c = (id - kPlayerBase) % 32;
            if (c == P_APPLY) apply_player(p);
            else if ((c == P_MOVEBTN || c == P_SWAPBTN) && p.sel >= 0) {
                size_t id = p.shown[size_t(p.sel)];
                bool swap = c == P_SWAPBTN;
                int to = int(SendMessageW(p.ctl[P_MOVE], CB_GETCURSEL, 0, 0));
                long other = swap ? long(get_int(p.ctl[P_SWAPNO], -1)) : -1;
                bool ok = p.src.exchange(id, to, other);
                set_status(ok ? "Wechsel ausgeführt" : p.src.status());
                rebuild_players(p);
                update_title();
            }
            else if (c == P_FILTER && code == CBN_SELCHANGE) rebuild_players(p);
        }
        return 0;
    }
    case WM_NOTIFY: {
        auto* nm = reinterpret_cast<NMHDR*>(l);
        { LRESULT res = 0; if (ui::assets_notify(nm, l, res)) return res; }
        { LRESULT res = 0; if (ui::savepages_notify(nm, l, res)) return res; }
        { LRESULT res = 0; if (ui::desktop_notify(nm, l, res)) return res; }
        { LRESULT res = 0; if (ui::texts_notify(nm, l, res)) return res; }
        if (nm->code == LVN_GETDISPINFOW) {
            auto* di = reinterpret_cast<NMLVDISPINFOW*>(l);
            if (di->item.mask & LVIF_TEXT) {
                g->buf = dispinfo_text(nm->hwndFrom, di->item.iItem, di->item.iSubItem);
                di->item.pszText = g->buf.data();
            }
            return 0;
        }
        if (nm->code == LVN_ITEMCHANGED) {
            auto* lv = reinterpret_cast<NMLISTVIEW*>(l);
            if ((lv->uChanged & LVIF_STATE) && (lv->uNewState & LVIS_SELECTED)) {
                if (nm->hwndFrom == g->clubs && size_t(lv->iItem) < g->club_rows.size()) { g->sel_club = int(g->club_rows[size_t(lv->iItem)]); fill_club_edit(); ui::crest_select(0, g->sel_club); }
                if (nm->hwndFrom == g->n_list) { g->sel_name = lv->iItem; fill_names_edit(); }
                for (PlayerPage& p : g->pp)
                    if (nm->hwndFrom == p.ctl[P_LIST]) { p.sel = lv->iItem; fill_player_edit(p); }
            }
        }
        return 0;
    }
    }
    return DefWindowProcW(h, m, w, l);
}

// The shell handles menu, toolbar, tabs and closing; every other message comes here.
// Exceptions must never leave a window procedure (Windows would kill the program): show them in the status line.
bool on_message(HWND h, UINT m, WPARAM w, LPARAM l, LRESULT& result) {
    if (m != WM_COMMAND && m != WM_NOTIFY && m != WM_HSCROLL && m != WM_VSCROLL && m != WM_TIMER && m != WM_DRAWITEM) return false;
    try {
        result = wndproc_impl(h, m, w, l);
    } catch (const std::exception& e) {
        if (g && g->status) set_status(std::string("Fehler: ") + e.what());
        if (const wchar_t* t = _wgetenv(L"EDDI_LOG")) {
            if (FILE* f = _wfopen(t, L"a")) { fprintf(f, "%s\n", e.what()); fclose(f); }
        }
        result = 0;
    }
    return true;
}

fs::path pick_folder() {
    BROWSEINFOW bi{};
    bi.lpszTitle = L"Ordner eines Software-2000-Spiels wählen (BMH oder Eishockey Manager)";
    bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
    PIDLIST_ABSOLUTE pidl = SHBrowseForFolderW(&bi);
    if (!pidl) return {};
    wchar_t buf[MAX_PATH];
    fs::path p;
    if (SHGetPathFromIDListW(pidl, buf)) p = buf;
    CoTaskMemFree(pidl);
    return p;
}

} // namespace

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int show_cmd) {
    static App app;
    g = &app;
    g->inst = inst;
    CoInitialize(nullptr);
    INITCOMMONCONTROLSEX icc{sizeof icc, ICC_TAB_CLASSES | ICC_LISTVIEW_CLASSES | ICC_BAR_CLASSES};
    InitCommonControlsEx(&icc);

    fs::path folder, save_arg;
    int start_page = 0, argc;
    wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    for (int i = 1; i + 1 < argc; ++i) {
        std::wstring o = argv[i];
        if (o == L"--data") folder = argv[i + 1];
        else if (o == L"--page") start_page = _wtoi(argv[i + 1]);
        else if (o == L"--save") save_arg = argv[i + 1];
    }
    LocalFree(argv);
    if (folder.empty()) {
        wchar_t exe[MAX_PATH];
        GetModuleFileNameW(nullptr, exe, MAX_PATH);
        g->game = eddi::find_game(fs::path(exe).parent_path());
    } else {
        g->game = eddi::find_game(folder);
    }
    while (g->game.id == eddi::GameId::None) {
        MessageBoxW(nullptr, L"EddiS2000 braucht den Ordner eines unterstützten Spiels (BMH: BMH.exe und M3D.MAN, BMP: BMP.EXE und MANA.DAT, Eishockey Manager: EM.EXE und KB).", L"EddiS2000", MB_OK | MB_ICONINFORMATION);
        fs::path p = pick_folder();
        if (p.empty()) return 1;
        g->game = eddi::find_game(p);
    }
    if (g->game.id == eddi::GameId::EishockeyManager) {
        // The EM pages are the original em_editor code, started in this process for the found folder.
        SetEnvironmentVariableW(L"OPENEM_DATA", g->game.folder.wstring().c_str());
        em_ed::portrait_hook = em_portrait;
        return em_editor_main(inst, nullptr, nullptr, show_cmd);
    }

    if (g->game.id == eddi::GameId::BundesligaManager98 || g->game.id == eddi::GameId::BundesligaManager97)
        return ui::bm98_run(inst, g->game.folder, g->game.id == eddi::GameId::BundesligaManager97, show_cmd);
    if (g->game.id == eddi::GameId::BundesligaManagerProfessional) return ui::bmp_run(inst, g->game.folder, show_cmd);

    g->db = std::make_unique<BmhDbDoc>(g->game.folder);
    if (!g->db->load()) {
        MessageBoxW(nullptr, widen(g->db->status()).c_str(), L"EddiS2000", MB_OK | MB_ICONERROR);
        return 1;
    }

    // the common frame: menu, toolbar, tabs and status bar are the same in every EddiS2000 window
    ui::Options opt;
    opt.window_class = L"EddiS2000Main";
    opt.title = L"EddiS2000";
    opt.game = widen(g->game.name);
    for (auto& p : g->game.pages) opt.pages.push_back(widen(p.title));
    opt.menu_items.push_back({IDM_OPENSAVE, L"&Savegame öffnen…", 0});
    opt.menu_items.push_back({kPortraitCmd, L"Manager-&Porträt-Assistent…", 1});
    opt.width = 1180;
    opt.height = 780;
    ui::Hooks hk;
    hk.layout = [] { layout(); };
    hk.page_changed = [](int) {
        const int page = TabCtrl_GetCurSel(g->tab);
        if (page_id(page) == "players") rebuild_players(g->pp[0]);
        if (page_id(page) == "names") rebuild_names();
    };
    hk.message = on_message;
    hk.dirty = [] { return any_dirty(); };
    hk.save = [] { return save_now(); };
    hk.discard = [] { revert_all(); };
    if (!G.create(inst, opt, hk)) return 1;
    g->main = G.main;
    create_controls();
    {
        ui::AssetHost host;
        host.inst = inst;
        host.main = g->main;
        host.font = g->font;
        host.folder = g->game.folder;
        host.status = [](const std::string& s) { set_status(s); };
        host.changed = [] { update_title(); };
        ui::assets_init(host);
        ui::SavePagesHost sp;
        sp.inst = inst;
        sp.main = g->main;
        sp.font = g->font;
        sp.doc = [] { return g->save.get(); };
        sp.status = [](const std::string& s) { set_status(s); };
        sp.changed = [] { update_title(); };
        sp.table_selected = [](int team) { ui::crest_select(1, team); };
        ui::savepages_init(sp);
        ui::DesktopHost dh;
        dh.inst = inst;
        dh.main = g->main;
        dh.font = g->font;
        dh.folder = g->game.folder;
        dh.save = [] { return g->save.get(); };
        dh.status = [](const std::string& s) { set_status(s); };
        dh.changed = [] { update_title(); };
        ui::desktop_init(dh);
        ui::CrestHost ch;
        ch.inst = inst;
        ch.main = g->main;
        ch.font = g->font;
        ch.folder = g->game.folder;
        ch.status = [](const std::string& s) { set_status(s); };
        ch.changed = [] { update_title(); };
        ui::crest_init(ch);
        {
            ui::FontsHost fh;
            fh.inst = inst;
            fh.main = g->main;
            fh.font = g->font;
            fh.folder = g->game.folder;
            fh.status = [](const std::string& s) { set_status(s); };
            fh.changed = [] { update_title(); };
            ui::fonts_init(fh);
        }
        {
            ui::TextsHost th;
            th.inst = inst;
            th.main = g->main;
            th.font = g->font;
            th.folder = g->game.folder;
            th.status = [](const std::string& s) { set_status(s); };
            th.changed = [] { update_title(); };
            ui::texts_init(th);
        }
        ui::CrestSource db_crests;
        db_crests.available = [] { return g->db != nullptr; };
        db_crests.badge = [](int c) { return g->db->club_badge(size_t(c)); };
        db_crests.set_badge = [](int c, int cell) { return g->db->set_club_badge(size_t(c), cell); };
        db_crests.all_cells = [] { return g->db->badge_cells(); };
        db_crests.list_changed = [] { InvalidateRect(g->clubs, nullptr, TRUE); };
        ui::crest_add_panel(db_crests);
        ui::CrestSource save_crests;
        save_crests.available = [] { return g->save != nullptr; };
        save_crests.badge = [](int c) { return g->save->club_badge(c); };
        save_crests.set_badge = [](int c, int cell) { return g->save->set_club_badge(c, cell); };
        save_crests.all_cells = [] { return g->save->badge_cells(); };
        ui::crest_add_panel(save_crests);
    }
    if (!save_arg.empty()) open_save(save_arg);
    if (start_page > 0 && start_page < TabCtrl_GetItemCount(g->tab)) TabCtrl_SetCurSel(g->tab, start_page);
    switch_page();
    set_status(g->db->status());
    update_title();
    return G.run(show_cmd);
}
