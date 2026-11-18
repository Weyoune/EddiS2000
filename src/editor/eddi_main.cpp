// SPDX-License-Identifier: GPL-3.0-only
// EddiS2000 front end (Win32, Common Controls 6). Detects the game folder and shows the pages of
// the matching game module. BMH: Vereine and Spieler (M3D.MAN). EM: starts the existing em_editor.
#define NOMINMAX
#include <windows.h>
#include <commctrl.h>
#include <shlobj.h>
#include <uxtheme.h>

#include <algorithm>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "core/game_module.hpp"
#include "editor/bmh_db_doc.hpp"

#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "uxtheme.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "ole32.lib")

namespace fs = std::filesystem;
using eddi::BmhDbDoc;
using eddi::PlayerValues;

namespace {

enum {
    IDC_TAB = 100, IDC_CLUBS, IDC_PLAYERS, IDC_FILTER, IDC_APPLY_CLUB, IDC_APPLY_PLAYER, IDC_STATUS,
    IDC_C_NAME, IDC_C_KIT, IDC_C_SS, IDC_C_SL,
    IDC_P_NAME, IDC_P_POS, IDC_P_NAT, IDC_P_AGE, IDC_P_FO, IDC_P_TE, IDC_P_KO, IDC_P_BONUS, IDC_P_SKILL0 /* +7 */,
    IDM_SAVE = 200, IDM_OPEN, IDM_EXIT, IDM_REVERT,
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

struct App {
    HINSTANCE inst{};
    HWND main{}, tab{}, status{}, clubs{}, players{}, filter{};
    HWND c_name{}, c_kit{}, c_ss{}, c_sl{}, c_apply{}, c_labels[4]{};
    HWND p_name{}, p_pos{}, p_nat{}, p_age{}, p_fo{}, p_te{}, p_ko{}, p_bonus{}, p_skill[7]{}, p_apply{};
    std::vector<HWND> p_labels;
    HFONT font{};
    eddi::GameInfo game;
    std::unique_ptr<BmhDbDoc> doc;
    std::vector<size_t> shown;  // player ids in the list (after the club filter)
    int sel_club = -1;
    long sel_player = -1;
    bool filling = false;
    std::wstring cache[4];  // storage for LVN_GETDISPINFO text
};
App A;

const wchar_t* kPos[] = {L"Torwart", L"Abwehr", L"Mittelfeld", L"Sturm"};
const wchar_t* kSkill[] = {L"Teamplay", L"Tempo", L"Schuss", L"Pass", L"Zweikampf", L"Freistoß", L"Ecke"};

void set_status(const std::string& s) { SetWindowTextW(A.status, widen(s).c_str()); }

HWND make(const wchar_t* cls, const wchar_t* text, DWORD style, int id, DWORD ex = 0) {
    HWND h = CreateWindowExW(ex, cls, text, WS_CHILD | style, 0, 0, 10, 10, A.main, HMENU(INT_PTR(id)), A.inst, nullptr);
    SendMessageW(h, WM_SETFONT, WPARAM(A.font), TRUE);
    return h;
}
HWND label(const wchar_t* t) {
    HWND h = make(L"STATIC", t, SS_LEFT | WS_VISIBLE, 0);
    A.p_labels.push_back(h);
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

void update_title() {
    std::wstring t = L"EddiS2000 - " + widen(A.game.name);
    if (A.doc && A.doc->dirty()) t += L" *";
    SetWindowTextW(A.main, t.c_str());
}

// ---- Vereine ----------------------------------------------------------------------------------
void fill_club_edit() {
    A.filling = true;
    bool ok = A.sel_club >= 0;
    for (HWND h : {A.c_name, A.c_kit, A.c_ss, A.c_sl, A.c_apply}) EnableWindow(h, ok);
    if (ok) {
        size_t i = size_t(A.sel_club);
        SetWindowTextW(A.c_name, widen(A.doc->club_name(i)).c_str());
        set_int(A.c_kit, A.doc->club_kit(i));
        auto [s, l] = A.doc->club_short_range(i);
        set_int(A.c_ss, s);
        set_int(A.c_sl, l);
        EnableWindow(A.c_ss, A.doc->has_short_name(i));
        EnableWindow(A.c_sl, A.doc->has_short_name(i));
    }
    A.filling = false;
}

void apply_club() {
    if (A.sel_club < 0) return;
    size_t i = size_t(A.sel_club);
    bool ok = A.doc->set_club(i, narrow(get_text(A.c_name)), get_int(A.c_kit), get_int(A.c_ss), std::max(1, get_int(A.c_sl, 1)));
    set_status(ok ? "Verein übernommen" : A.doc->status());
    ListView_RedrawItems(A.clubs, int(i), int(i));
    update_title();
}

// ---- Spieler ----------------------------------------------------------------------------------
void rebuild_players() {
    A.shown.clear();
    int f = int(SendMessageW(A.filter, CB_GETCURSEL, 0, 0));  // 0 = all, 1 = without club, 2.. = club f-2
    for (size_t id = 0; id < A.doc->player_count(); ++id) {
        int c = A.doc->club_of(id);
        if (f <= 0 || (f == 1 && c < 0) || (f >= 2 && c == f - 2)) A.shown.push_back(id);
    }
    ListView_SetItemCountEx(A.players, int(A.shown.size()), LVSICF_NOINVALIDATEALL);
    ListView_SetItemState(A.players, -1, 0, LVIS_SELECTED);
    InvalidateRect(A.players, nullptr, TRUE);
    A.sel_player = -1;
}

void fill_player_edit() {
    A.filling = true;
    bool ok = A.sel_player >= 0 && size_t(A.sel_player) < A.shown.size();
    for (HWND h : {A.p_name, A.p_pos, A.p_nat, A.p_age, A.p_fo, A.p_te, A.p_ko, A.p_bonus, A.p_apply}) EnableWindow(h, ok);
    for (HWND h : A.p_skill) EnableWindow(h, ok);
    if (ok) {
        PlayerValues v = A.doc->player(A.shown[size_t(A.sel_player)]);
        SetWindowTextW(A.p_name, widen(v.name).c_str());
        SendMessageW(A.p_pos, CB_SETCURSEL, size_t(v.position), 0);
        set_int(A.p_nat, v.nation);
        set_int(A.p_age, v.age);
        set_int(A.p_fo, v.form);
        set_int(A.p_te, v.technique);
        set_int(A.p_ko, v.condition);
        set_int(A.p_bonus, v.bonus);
        for (int s = 0; s < 7; ++s) set_int(A.p_skill[s], v.skills[size_t(s)]);
    }
    A.filling = false;
}

void apply_player() {
    if (A.sel_player < 0) return;
    size_t id = A.shown[size_t(A.sel_player)];
    PlayerValues v;
    v.name = narrow(get_text(A.p_name));
    v.position = int(SendMessageW(A.p_pos, CB_GETCURSEL, 0, 0));
    v.nation = get_int(A.p_nat);
    v.age = get_int(A.p_age);
    v.form = get_int(A.p_fo);
    v.technique = get_int(A.p_te);
    v.condition = get_int(A.p_ko);
    v.bonus = get_int(A.p_bonus);
    for (int s = 0; s < 7; ++s) v.skills[size_t(s)] = get_int(A.p_skill[s]);
    bool ok = A.doc->set_player(id, v);
    set_status(ok ? "Spieler übernommen" : A.doc->status());
    ListView_RedrawItems(A.players, int(A.sel_player), int(A.sel_player));
    update_title();
}

// ---- Layout -----------------------------------------------------------------------------------
void show_page(int page) {
    for (HWND h : {A.clubs, A.c_name, A.c_kit, A.c_ss, A.c_sl, A.c_apply}) ShowWindow(h, page == 0 ? SW_SHOW : SW_HIDE);
    for (HWND h : A.p_labels) ShowWindow(h, SW_SHOW);
    for (HWND h : {A.players, A.filter, A.p_name, A.p_pos, A.p_nat, A.p_age, A.p_fo, A.p_te, A.p_ko, A.p_bonus, A.p_apply}) ShowWindow(h, page == 1 ? SW_SHOW : SW_HIDE);
    for (HWND h : A.p_skill) ShowWindow(h, page == 1 ? SW_SHOW : SW_HIDE);
    for (HWND h : A.p_labels) ShowWindow(h, SW_HIDE);
    // The labels belong to the pages; they are positioned and shown by layout().
}

void layout() {
    RECT rc;
    GetClientRect(A.main, &rc);
    int W = rc.right, H = rc.bottom;
    int sh = 22;
    MoveWindow(A.status, 0, H - sh, W, sh, TRUE);
    MoveWindow(A.tab, 0, 0, W, 26, TRUE);
    int page = TabCtrl_GetCurSel(A.tab);
    int top = 30, editH = 150;
    int listH = std::max(100, H - sh - top - editH - 8);
    for (HWND h : A.p_labels) ShowWindow(h, SW_HIDE);
    int y = top + listH + 8;
    size_t li = 0;
    auto place = [&](HWND lab, HWND ctl, int x, int yy, int lw, int cw) {
        MoveWindow(lab, x, yy + 3, lw, 18, TRUE);
        ShowWindow(lab, SW_SHOW);
        MoveWindow(ctl, x + lw, yy, cw, 22, TRUE);
    };
    if (page == 0) {
        MoveWindow(A.clubs, 4, top, W - 8, listH, TRUE);
        place(A.p_labels[li++], A.c_name, 8, y, 60, 280);
        place(A.p_labels[li++], A.c_kit, 8, y + 28, 60, 60);
        place(A.p_labels[li++], A.c_ss, 8 + 150, y + 28, 90, 50);
        place(A.p_labels[li++], A.c_sl, 8 + 310, y + 28, 70, 50);
        MoveWindow(A.c_apply, 8, y + 62, 120, 26, TRUE);
    } else {
        li = 4;
        MoveWindow(A.filter, 4, top, 300, 300, TRUE);
        MoveWindow(A.players, 4, top + 26, W - 8, listH - 26, TRUE);
        place(A.p_labels[li++], A.p_name, 8, y, 50, 200);
        place(A.p_labels[li++], A.p_pos, 8 + 270, y, 60, 110);
        place(A.p_labels[li++], A.p_nat, 8 + 460, y, 70, 40);
        place(A.p_labels[li++], A.p_age, 8 + 590, y, 45, 40);
        int y2 = y + 28;
        place(A.p_labels[li++], A.p_fo, 8, y2, 50, 40);
        place(A.p_labels[li++], A.p_te, 8 + 110, y2, 70, 40);
        place(A.p_labels[li++], A.p_ko, 8 + 250, y2, 70, 40);
        place(A.p_labels[li++], A.p_bonus, 8 + 390, y2, 55, 40);
        int y3 = y + 56;
        for (int s = 0; s < 7; ++s) place(A.p_labels[li++], A.p_skill[s], 8 + s * 130, y3, 96, 28);
        MoveWindow(A.p_apply, 8, y + 90, 120, 26, TRUE);
    }
}

void switch_page() {
    int page = TabCtrl_GetCurSel(A.tab);
    show_page(page);
    layout();
    if (page == 1) rebuild_players();
}

// ---- Setup ------------------------------------------------------------------------------------
void make_list(HWND& lv, int id, std::initializer_list<std::pair<const wchar_t*, int>> cols) {
    lv = make(WC_LISTVIEWW, L"", LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS | LVS_OWNERDATA | WS_BORDER | WS_TABSTOP, id);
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
}

void create_controls() {
    A.font = CreateFontW(-15, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
    A.tab = CreateWindowExW(0, WC_TABCONTROLW, L"", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS, 0, 0, 10, 10, A.main, HMENU(INT_PTR(IDC_TAB)), A.inst, nullptr);
    SendMessageW(A.tab, WM_SETFONT, WPARAM(A.font), TRUE);
    int n = 0;
    for (auto& p : A.game.pages) {
        std::wstring t = widen(p.title);
        TCITEMW it{};
        it.mask = TCIF_TEXT;
        it.pszText = t.data();
        TabCtrl_InsertItem(A.tab, n++, &it);
    }
    A.status = CreateWindowExW(0, STATUSCLASSNAMEW, L"", WS_CHILD | WS_VISIBLE, 0, 0, 0, 0, A.main, HMENU(INT_PTR(IDC_STATUS)), A.inst, nullptr);

    make_list(A.clubs, IDC_CLUBS, {{L"Nr", 50}, {L"Verein", 280}, {L"Kurzname", 120}, {L"Trikot", 60}, {L"Spieler", 60}});
    A.c_name = make(L"EDIT", L"", WS_BORDER | ES_AUTOHSCROLL | WS_TABSTOP, IDC_C_NAME);
    A.c_kit = make(L"EDIT", L"", WS_BORDER | ES_NUMBER | WS_TABSTOP, IDC_C_KIT);
    A.c_ss = make(L"EDIT", L"", WS_BORDER | ES_NUMBER | WS_TABSTOP, IDC_C_SS);
    A.c_sl = make(L"EDIT", L"", WS_BORDER | ES_NUMBER | WS_TABSTOP, IDC_C_SL);
    A.c_apply = make(L"BUTTON", L"Übernehmen", BS_PUSHBUTTON | WS_TABSTOP, IDC_APPLY_CLUB);
    // labels 0-3: club page
    label(L"Name"); label(L"Trikot"); label(L"Kurzname ab"); label(L"Länge");
    // labels 4..: player page
    A.p_name = A.p_pos = nullptr;
    make_list(A.players, IDC_PLAYERS, {{L"Nr", 50}, {L"Name", 200}, {L"Pos", 90}, {L"Alter", 50}, {L"Nat", 45}, {L"FO", 40}, {L"TE", 40}, {L"KO", 40}, {L"STÄ", 45}, {L"Verein", 240}});
    A.filter = make(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, IDC_FILTER);
    A.p_name = make(L"EDIT", L"", WS_BORDER | ES_AUTOHSCROLL | WS_TABSTOP, IDC_P_NAME);
    A.p_pos = make(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_TABSTOP, IDC_P_POS);
    for (auto p : kPos) SendMessageW(A.p_pos, CB_ADDSTRING, 0, LPARAM(p));
    A.p_nat = make(L"EDIT", L"", WS_BORDER | ES_NUMBER | WS_TABSTOP, IDC_P_NAT);
    A.p_age = make(L"EDIT", L"", WS_BORDER | ES_NUMBER | WS_TABSTOP, IDC_P_AGE);
    A.p_fo = make(L"EDIT", L"", WS_BORDER | ES_NUMBER | WS_TABSTOP, IDC_P_FO);
    A.p_te = make(L"EDIT", L"", WS_BORDER | ES_NUMBER | WS_TABSTOP, IDC_P_TE);
    A.p_ko = make(L"EDIT", L"", WS_BORDER | ES_NUMBER | WS_TABSTOP, IDC_P_KO);
    A.p_bonus = make(L"EDIT", L"", WS_BORDER | ES_NUMBER | WS_TABSTOP, IDC_P_BONUS);
    for (int s = 0; s < 7; ++s) A.p_skill[s] = make(L"EDIT", L"", WS_BORDER | ES_NUMBER | WS_TABSTOP, IDC_P_SKILL0 + s);
    A.p_apply = make(L"BUTTON", L"Übernehmen", BS_PUSHBUTTON | WS_TABSTOP, IDC_APPLY_PLAYER);
    label(L"Name"); label(L"Position"); label(L"Nation"); label(L"Alter");
    label(L"Form"); label(L"Technik"); label(L"Kondition"); label(L"Bonus");
    for (auto s : kSkill) label(s);

    SendMessageW(A.filter, CB_ADDSTRING, 0, LPARAM(L"Alle Spieler"));
    SendMessageW(A.filter, CB_ADDSTRING, 0, LPARAM(L"Ohne Verein"));
    for (uint32_t c = 0; c < A.doc->database().counts.league_teams; ++c)
        SendMessageW(A.filter, CB_ADDSTRING, 0, LPARAM(widen(A.doc->club_name(c)).c_str()));
    SendMessageW(A.filter, CB_SETCURSEL, 0, 0);
    ListView_SetItemCountEx(A.clubs, int(A.doc->club_count()), 0);
    fill_club_edit();
    fill_player_edit();
}

std::wstring dispinfo_text(HWND from, int row, int col) {
    if (from == A.clubs) {
        size_t i = size_t(row);
        switch (col) {
        case 0: return std::to_wstring(i);
        case 1: return widen(A.doc->club_name(i));
        case 2: return widen(A.doc->club_short_name(i));
        case 3: return std::to_wstring(A.doc->club_kit(i));
        case 4: return i < A.doc->database().counts.league_teams ? std::to_wstring(A.doc->players_of(int(i)).size()) : L"";
        }
    } else if (size_t(row) < A.shown.size()) {
        size_t id = A.shown[size_t(row)];
        PlayerValues v = A.doc->player(id);
        switch (col) {
        case 0: return std::to_wstring(id);
        case 1: return widen(v.name);
        case 2: return kPos[v.position];
        case 3: return std::to_wstring(v.age);
        case 4: return std::to_wstring(v.nation);
        case 5: return std::to_wstring(v.form);
        case 6: return std::to_wstring(v.technique);
        case 7: return std::to_wstring(v.condition);
        case 8: return std::to_wstring(A.doc->strength(id));
        case 9: {
            int c = A.doc->club_of(id);
            return c < 0 ? L"-" : widen(A.doc->club_name(size_t(c)));
        }
        }
    }
    return L"";
}

bool save_now() {
    bool ok = A.doc->save();
    set_status(A.doc->status());
    update_title();
    if (!ok) MessageBoxW(A.main, widen(A.doc->status()).c_str(), L"EddiS2000", MB_OK | MB_ICONERROR);
    return ok;
}

bool confirm_discard() {
    if (!A.doc || !A.doc->dirty()) return true;
    int r = MessageBoxW(A.main, L"Es gibt ungespeicherte Änderungen. Speichern?", L"EddiS2000", MB_YESNOCANCEL | MB_ICONQUESTION);
    if (r == IDCANCEL) return false;
    if (r == IDYES) return save_now();
    return true;
}

LRESULT CALLBACK wndproc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_SIZE: if (A.tab) layout(); return 0;
    case WM_COMMAND: {
        int id = LOWORD(w), code = HIWORD(w);
        if (id == IDM_SAVE) save_now();
        else if (id == IDM_REVERT) {
            if (A.doc->dirty() && MessageBoxW(h, L"Änderungen verwerfen?", L"EddiS2000", MB_YESNO) != IDYES) return 0;
            A.doc->revert();
            ListView_SetItemCountEx(A.clubs, int(A.doc->club_count()), 0);
            rebuild_players();
            fill_club_edit();
            fill_player_edit();
            set_status(A.doc->status());
            update_title();
        } else if (id == IDM_EXIT) SendMessageW(h, WM_CLOSE, 0, 0);
        else if (id == IDC_APPLY_CLUB) apply_club();
        else if (id == IDC_APPLY_PLAYER) apply_player();
        else if (id == IDC_FILTER && code == CBN_SELCHANGE) { rebuild_players(); fill_player_edit(); }
        return 0;
    }
    case WM_NOTIFY: {
        auto* nm = reinterpret_cast<NMHDR*>(l);
        if (nm->idFrom == IDC_TAB && nm->code == TCN_SELCHANGE) { switch_page(); return 0; }
        if (nm->code == LVN_GETDISPINFOW) {
            auto* di = reinterpret_cast<NMLVDISPINFOW*>(l);
            if (di->item.mask & LVIF_TEXT) {
                static std::wstring buf;
                buf = dispinfo_text(nm->hwndFrom, di->item.iItem, di->item.iSubItem);
                di->item.pszText = buf.data();
            }
            return 0;
        }
        if (nm->code == LVN_ITEMCHANGED && !A.filling) {
            auto* lv = reinterpret_cast<NMLISTVIEW*>(l);
            if ((lv->uChanged & LVIF_STATE) && (lv->uNewState & LVIS_SELECTED)) {
                if (nm->hwndFrom == A.clubs) { A.sel_club = lv->iItem; fill_club_edit(); }
                else if (nm->hwndFrom == A.players) { A.sel_player = lv->iItem; fill_player_edit(); }
            }
        }
        return 0;
    }
    case WM_CLOSE:
        if (!confirm_discard()) return 0;
        DestroyWindow(h);
        return 0;
    case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(h, m, w, l);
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

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int show) {
    A.inst = inst;
    CoInitialize(nullptr);
    INITCOMMONCONTROLSEX icc{sizeof icc, ICC_TAB_CLASSES | ICC_LISTVIEW_CLASSES | ICC_BAR_CLASSES};
    InitCommonControlsEx(&icc);

    fs::path folder;
    int argc;
    wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    for (int i = 1; i + 1 < argc; ++i)
        if (std::wstring(argv[i]) == L"--data") folder = argv[i + 1];
    int start_page = 0;
    for (int i = 1; i + 1 < argc; ++i)
        if (std::wstring(argv[i]) == L"--page") start_page = _wtoi(argv[i + 1]);
    LocalFree(argv);
    if (folder.empty()) {
        wchar_t exe[MAX_PATH];
        GetModuleFileNameW(nullptr, exe, MAX_PATH);
        A.game = eddi::find_game(fs::path(exe).parent_path());
    } else {
        A.game = eddi::find_game(folder);
    }
    while (A.game.id == eddi::GameId::None) {
        MessageBoxW(nullptr, L"EddiS2000 braucht den Ordner eines unterstützten Spiels (BMH: BMH.exe und M3D.MAN, Eishockey Manager: EM.EXE und KB).", L"EddiS2000", MB_OK | MB_ICONINFORMATION);
        fs::path p = pick_folder();
        if (p.empty()) return 1;
        A.game = eddi::find_game(p);
    }
    if (A.game.id == eddi::GameId::EishockeyManager) {
        // The EM pages still live in em_editor.exe; start it for this folder.
        wchar_t exe[MAX_PATH];
        GetModuleFileNameW(nullptr, exe, MAX_PATH);
        fs::path em = fs::path(exe).parent_path() / "em_editor.exe";
        std::wstring cmd = L"\"" + em.wstring() + L"\" --data \"" + A.game.folder.wstring() + L"\"";
        STARTUPINFOW si{sizeof si};
        PROCESS_INFORMATION pi{};
        if (fs::exists(em) && CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
            CloseHandle(pi.hProcess);
            CloseHandle(pi.hThread);
        } else {
            MessageBoxW(nullptr, L"em_editor.exe wurde neben EddiS2000 nicht gefunden.", L"EddiS2000", MB_OK | MB_ICONERROR);
        }
        return 0;
    }

    A.doc = std::make_unique<BmhDbDoc>(A.game.folder);
    if (!A.doc->load()) {
        MessageBoxW(nullptr, widen(A.doc->status()).c_str(), L"EddiS2000", MB_OK | MB_ICONERROR);
        return 1;
    }

    WNDCLASSEXW wc{sizeof wc};
    wc.hInstance = inst;
    wc.lpfnWndProc = wndproc;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    wc.lpszClassName = L"EddiS2000Main";
    RegisterClassExW(&wc);

    HMENU bar = CreateMenu(), file = CreatePopupMenu();
    AppendMenuW(file, MF_STRING, IDM_SAVE, L"&Speichern\tCtrl+S");
    AppendMenuW(file, MF_STRING, IDM_REVERT, L"Änderungen &verwerfen");
    AppendMenuW(file, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(file, MF_STRING, IDM_EXIT, L"&Beenden");
    AppendMenuW(bar, MF_POPUP, UINT_PTR(file), L"&Datei");

    A.main = CreateWindowExW(0, wc.lpszClassName, L"EddiS2000", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, CW_USEDEFAULT, CW_USEDEFAULT, 1100, 720, nullptr, bar, inst, nullptr);
    create_controls();
    ACCEL acc[] = {{FVIRTKEY | FCONTROL, 'S', IDM_SAVE}};
    HACCEL accel = CreateAcceleratorTableW(acc, 1);
    if (start_page > 0 && start_page < TabCtrl_GetItemCount(A.tab)) TabCtrl_SetCurSel(A.tab, start_page);
    switch_page();
    set_status(A.doc->status());
    update_title();
    ShowWindow(A.main, show);

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (TranslateAcceleratorW(A.main, accel, &msg)) continue;
        if (!IsDialogMessageW(A.main, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    return int(msg.wParam);
}
