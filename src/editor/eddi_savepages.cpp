// SPDX-License-Identifier: GPL-3.0-only
#define NOMINMAX
#include "editor/eddi_savepages.hpp"

#include <algorithm>
#include <cstdio>
#include <vector>

namespace eddi::ui {
namespace {

enum {
    ID_T_FILTER = 3200, ID_T_LIST, ID_T_PTS, ID_T_GF, ID_T_GA, ID_T_W, ID_T_D, ID_T_L, ID_T_APPLY, ID_T_INFO,
    ID_R_BLOCK = 3230, ID_R_DUMP, ID_R_OFFSET, ID_R_WIDTH, ID_R_VALUE, ID_R_READ, ID_R_SET, ID_R_INFO,
};

std::wstring widen(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
    std::wstring w(size_t(n), 0);
    MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), n);
    return w;
}

struct State {
    SavePagesHost host;
    // table page
    HWND t_filter{}, t_list{}, t_pts{}, t_gf{}, t_ga{}, t_w{}, t_d{}, t_l{}, t_apply{}, t_info{}, t_labels[6]{};
    std::vector<size_t> shown;  // team ids in the list
    long t_sel = -1;
    // raw page
    HWND r_block{}, r_dump{}, r_offset{}, r_width{}, r_value{}, r_read{}, r_set{}, r_info{}, r_labels[3]{};
    HFONT mono{};
    std::wstring buf;
    bool initialised = false;
};
State S;

BmhSaveDoc* doc() { return S.host.doc ? S.host.doc() : nullptr; }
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

std::wstring get_text(HWND e) {
    int n = GetWindowTextLengthW(e);
    std::wstring s(size_t(n) + 1, 0);
    GetWindowTextW(e, s.data(), n + 1);
    s.resize(size_t(n));
    return s;
}
int get_int(HWND e) { return _wtoi(get_text(e).c_str()); }
void set_int(HWND e, int v) { SetWindowTextW(e, std::to_wstring(v).c_str()); }

// ---- Table ---------------------------------------------------------------------------------------------

void rebuild_table() {
    S.shown.clear();
    S.t_sel = -1;
    BmhSaveDoc* d = doc();
    if (d && d->has_records()) {
        int f = int(SendMessageW(S.t_filter, CB_GETCURSEL, 0, 0));  // 0 all, 1..9 league, 10 cup clubs
        for (size_t t = 0; t < d->record_count(); ++t) {
            int l = BmhSaveDoc::league_of(t);
            if (f <= 0 || (f >= 1 && f <= 9 && l == f - 1) || (f == 10 && l < 0)) S.shown.push_back(t);
        }
    }
    ListView_SetItemCountEx(S.t_list, int(S.shown.size()), 0);
    InvalidateRect(S.t_list, nullptr, TRUE);
    if (S.host.table_selected) S.host.table_selected(-1);
    bool has = d && d->has_records();
    for (HWND h : {S.t_pts, S.t_gf, S.t_ga, S.t_w, S.t_d, S.t_l, S.t_apply}) EnableWindow(h, false);
    std::wstring info = !d ? L"Kein Savegame geöffnet (Datei › Savegame öffnen)"
                        : !has ? L"Dieses Savegame enthält keine Vereinsbilanz"
                               : L"Eine Zeile wählen und die Werte ändern. Die Spiele ergeben sich aus Siegen, Unentschieden und Niederlagen.";
    SetWindowTextW(S.t_info, info.c_str());
}

void fill_table_edit() {
    BmhSaveDoc* d = doc();
    bool ok = d && S.t_sel >= 0 && size_t(S.t_sel) < S.shown.size();
    for (HWND h : {S.t_pts, S.t_gf, S.t_ga, S.t_w, S.t_d, S.t_l, S.t_apply}) EnableWindow(h, ok);
    if (!ok) return;
    auto r = d->record(S.shown[size_t(S.t_sel)]);
    set_int(S.t_pts, r.points);
    set_int(S.t_gf, r.goals_for);
    set_int(S.t_ga, r.goals_against);
    set_int(S.t_w, r.wins);
    set_int(S.t_d, r.draws);
    set_int(S.t_l, r.defeats);
}

void apply_table() {
    BmhSaveDoc* d = doc();
    if (!d || S.t_sel < 0) return;
    BmhSaveDoc::ClubRecord r;
    r.points = get_int(S.t_pts);
    r.goals_for = get_int(S.t_gf);
    r.goals_against = get_int(S.t_ga);
    r.wins = get_int(S.t_w);
    r.draws = get_int(S.t_d);
    r.defeats = get_int(S.t_l);
    bool ok = d->set_record(S.shown[size_t(S.t_sel)], r);
    say(ok ? "Werte übernommen" : d->status());
    ListView_RedrawItems(S.t_list, int(S.t_sel), int(S.t_sel));
    changed();
}

// ---- Raw -------------------------------------------------------------------------------------------------

void refresh_dump() {
    BmhSaveDoc* d = doc();
    if (!d) {
        SetWindowTextW(S.r_dump, L"Kein Savegame geöffnet (Datei › Savegame öffnen)");
        return;
    }
    int sel = int(SendMessageW(S.r_block, CB_GETCURSEL, 0, 0));
    if (sel < 0) return;
    std::vector<uint8_t> bytes = d->block_bytes(size_t(sel));
    std::wstring out;
    wchar_t line[128];
    size_t limit = std::min<size_t>(bytes.size(), 0x4000);  // the dump shows the first 16 KB
    for (size_t o = 0; o < limit; o += 16) {
        int n = swprintf_s(line, L"%05zX  ", o);
        std::wstring asc;
        for (size_t i = 0; i < 16; ++i) {
            if (o + i < limit) {
                n += swprintf_s(line + n, 128 - size_t(n), L"%02X ", bytes[o + i]);
                asc += (bytes[o + i] >= 32 && bytes[o + i] < 127) ? wchar_t(bytes[o + i]) : L'.';
            } else {
                n += swprintf_s(line + n, 128 - size_t(n), L"   ");
            }
        }
        out += line;
        out += L" " + asc + L"\r\n";
    }
    if (bytes.size() > limit) out += L"... (weitere Bytes: Offset eintragen und lesen)\r\n";
    SetWindowTextW(S.r_dump, out.c_str());
}

void fill_blocks() {
    SendMessageW(S.r_block, CB_RESETCONTENT, 0, 0);
    BmhSaveDoc* d = doc();
    if (!d) return;
    auto list = d->block_list();
    for (size_t i = 0; i < list.size(); ++i) {
        wchar_t b[160];
        swprintf_s(b, L"%zu: %05X  %s%s  (%zu Bytes)", i, list[i].address, widen(list[i].label).c_str(), list[i].heap ? L" [Heap]" : L"", list[i].size);
        SendMessageW(S.r_block, CB_ADDSTRING, 0, LPARAM(b));
    }
    SendMessageW(S.r_block, CB_SETCURSEL, 0, 0);
    refresh_dump();
}

bool parse_number(const std::wstring& t, uint32_t& v) {
    wchar_t* end = nullptr;
    unsigned long long x = wcstoull(t.c_str(), &end, 0);  // decimal, 0x... hex
    if (t.empty() || *end != 0 || x > 0xFFFFFFFFull) return false;
    v = uint32_t(x);
    return true;
}

int width_of_selection() {
    int s = int(SendMessageW(S.r_width, CB_GETCURSEL, 0, 0));
    return s == 1 ? 2 : s == 2 ? 4 : 1;
}

void raw_read() {
    BmhSaveDoc* d = doc();
    if (!d) return;
    int sel = int(SendMessageW(S.r_block, CB_GETCURSEL, 0, 0));
    uint32_t off = 0;
    if (sel < 0 || !parse_number(get_text(S.r_offset), off)) {
        say("Offset: Zahl (dezimal oder 0x..) eintragen");
        return;
    }
    auto b = d->block_bytes(size_t(sel));
    int w = width_of_selection();
    if (size_t(off) + size_t(w) > b.size()) {
        say("Offset liegt außerhalb des Blocks");
        return;
    }
    uint32_t v = 0;
    for (int i = 0; i < w; ++i) v |= uint32_t(b[off + size_t(i)]) << (8 * i);
    SetWindowTextW(S.r_value, std::to_wstring(v).c_str());
    wchar_t m[100];
    swprintf_s(m, L"Offset 0x%X = %u (0x%X)", off, v, v);
    SetWindowTextW(S.r_info, m);
}

void raw_set() {
    BmhSaveDoc* d = doc();
    if (!d) return;
    int sel = int(SendMessageW(S.r_block, CB_GETCURSEL, 0, 0));
    uint32_t off = 0, v = 0;
    std::wstring vt = get_text(S.r_value);
    bool neg = !vt.empty() && vt[0] == L'-';
    if (sel < 0 || !parse_number(get_text(S.r_offset), off) || (!neg && !parse_number(vt, v))) {
        say("Offset und Wert: Zahlen eintragen (dezimal, 0x.. oder negativ)");
        return;
    }
    if (neg) v = uint32_t(int32_t(_wtoi(vt.c_str())));
    int w = width_of_selection();
    if (neg && w < 4) v &= (1u << (8 * w)) - 1;
    bool ok = d->write_raw(size_t(sel), off, w, v);
    say(ok ? "Wert gesetzt" : d->status());
    refresh_dump();
    changed();
}

} // namespace

void savepages_init(const SavePagesHost& host) {
    S.host = host;
    // table page
    S.t_filter = make(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, ID_T_FILTER);
    SendMessageW(S.t_filter, CB_ADDSTRING, 0, LPARAM(L"Alle Vereine"));
    for (int l = 1; l <= 9; ++l) SendMessageW(S.t_filter, CB_ADDSTRING, 0, LPARAM((L"Liga " + std::to_wstring(l)).c_str()));
    SendMessageW(S.t_filter, CB_ADDSTRING, 0, LPARAM(L"Pokal-Vereine ohne Liga"));
    SendMessageW(S.t_filter, CB_SETCURSEL, 0, 0);
    S.t_list = make(WC_LISTVIEWW, L"", LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS | LVS_OWNERDATA | WS_BORDER | WS_TABSTOP, ID_T_LIST);
    ListView_SetExtendedListViewStyle(S.t_list, LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES | LVS_EX_DOUBLEBUFFER);
    int ci = 0;
    for (auto [t, w] : std::initializer_list<std::pair<const wchar_t*, int>>{{L"Liga", 50}, {L"Nr", 50}, {L"Verein", 260}, {L"Spiele", 60}, {L"S", 45}, {L"U", 45},
                                                                             {L"N", 45}, {L"Tore", 90}, {L"Punkte", 70}}) {
        LVCOLUMNW c{};
        c.mask = LVCF_TEXT | LVCF_WIDTH;
        c.pszText = const_cast<wchar_t*>(t);
        c.cx = w;
        ListView_InsertColumn(S.t_list, ci++, &c);
    }
    HWND* ed[] = {&S.t_pts, &S.t_gf, &S.t_ga, &S.t_w, &S.t_d, &S.t_l};
    const wchar_t* lab[] = {L"Punkte", L"Tore +", L"Tore -", L"Siege", L"Unentsch.", L"Niederl."};
    for (int i = 0; i < 6; ++i) {
        S.t_labels[i] = make(L"STATIC", lab[i], SS_LEFT, 0);
        *ed[i] = make(L"EDIT", L"", WS_BORDER | ES_NUMBER | WS_TABSTOP, ID_T_PTS + i);
    }
    S.t_apply = make(L"BUTTON", L"Übernehmen", BS_PUSHBUTTON | WS_TABSTOP, ID_T_APPLY);
    S.t_info = make(L"STATIC", L"", SS_LEFT, ID_T_INFO);

    // raw page
    S.mono = CreateFontW(-14, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, FIXED_PITCH, L"Consolas");
    S.r_block = make(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, ID_R_BLOCK);
    S.r_dump = make(L"EDIT", L"", WS_BORDER | WS_VSCROLL | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL, ID_R_DUMP);
    SendMessageW(S.r_dump, WM_SETFONT, WPARAM(S.mono), TRUE);
    S.r_offset = make(L"EDIT", L"0", WS_BORDER | WS_TABSTOP, ID_R_OFFSET);
    S.r_width = make(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_TABSTOP, ID_R_WIDTH);
    for (auto t : {L"1 Byte", L"2 Bytes", L"4 Bytes"}) SendMessageW(S.r_width, CB_ADDSTRING, 0, LPARAM(t));
    SendMessageW(S.r_width, CB_SETCURSEL, 0, 0);
    S.r_value = make(L"EDIT", L"", WS_BORDER | WS_TABSTOP, ID_R_VALUE);
    S.r_read = make(L"BUTTON", L"Lesen", BS_PUSHBUTTON | WS_TABSTOP, ID_R_READ);
    S.r_set = make(L"BUTTON", L"Setzen", BS_PUSHBUTTON | WS_TABSTOP, ID_R_SET);
    S.r_info = make(L"STATIC",
                    L"Für Kenner: jeder Block des Savegames lässt sich ansehen und Zahlen (1, 2 oder 4 Bytes, kleinstes Byte zuerst) lassen sich setzen. "
                    L"Offsets sind relativ zum Blockanfang. Eine falsche Zahl kann ein Savegame unspielbar machen: vorher eine Kopie anlegen.",
                    SS_LEFT, ID_R_INFO);
    const wchar_t* rl[] = {L"Offset", L"Breite", L"Wert"};
    for (int i = 0; i < 3; ++i) S.r_labels[i] = make(L"STATIC", rl[i], SS_LEFT, 0);
    savepages_reload();
    S.initialised = true;
}

void savepages_show(const std::string& id) {
    bool t = id == "table", r = id == "raw";
    for (HWND h : {S.t_filter, S.t_list, S.t_pts, S.t_gf, S.t_ga, S.t_w, S.t_d, S.t_l, S.t_apply, S.t_info}) ShowWindow(h, t ? SW_SHOW : SW_HIDE);
    for (HWND h : S.t_labels) ShowWindow(h, t ? SW_SHOW : SW_HIDE);
    for (HWND h : {S.r_block, S.r_dump, S.r_offset, S.r_width, S.r_value, S.r_read, S.r_set, S.r_info}) ShowWindow(h, r ? SW_SHOW : SW_HIDE);
    for (HWND h : S.r_labels) ShowWindow(h, r ? SW_SHOW : SW_HIDE);
}

void savepages_layout(const std::string& id, int x, int y, int w, int h) {
    if (id == "table") {
        MoveWindow(S.t_filter, x, y, 260, 300, TRUE);
        MoveWindow(S.t_info, x + 280, y + 4, w - 280, 20, TRUE);
        int lh = std::max(100, h - 70);
        MoveWindow(S.t_list, x, y + 30, w, lh - 30, TRUE);
        int ey = y + lh + 10;
        int ex = x;
        HWND* ed[] = {&S.t_pts, &S.t_gf, &S.t_ga, &S.t_w, &S.t_d, &S.t_l};
        int lw[] = {55, 55, 55, 50, 75, 70};
        for (int i = 0; i < 6; ++i) {
            MoveWindow(S.t_labels[i], ex, ey + 3, lw[i], 18, TRUE);
            MoveWindow(*ed[i], ex + lw[i], ey, 55, 22, TRUE);
            ex += lw[i] + 65;
        }
        MoveWindow(S.t_apply, ex, ey - 2, 110, 26, TRUE);
    } else if (id == "raw") {
        MoveWindow(S.r_block, x, y, std::min(w, 620), 400, TRUE);
        int ey = y + 34;
        MoveWindow(S.r_labels[0], x, ey + 3, 50, 18, TRUE);
        MoveWindow(S.r_offset, x + 55, ey, 90, 22, TRUE);
        MoveWindow(S.r_labels[1], x + 160, ey + 3, 50, 18, TRUE);
        MoveWindow(S.r_width, x + 215, ey, 100, 200, TRUE);
        MoveWindow(S.r_labels[2], x + 330, ey + 3, 40, 18, TRUE);
        MoveWindow(S.r_value, x + 375, ey, 130, 22, TRUE);
        MoveWindow(S.r_read, x + 520, ey - 2, 80, 26, TRUE);
        MoveWindow(S.r_set, x + 606, ey - 2, 80, 26, TRUE);
        MoveWindow(S.r_dump, x, y + 66, w, std::max(100, h - 66 - 50), TRUE);
        MoveWindow(S.r_info, x, y + h - 44, w, 44, TRUE);
    }
}

void savepages_reload() {
    fill_blocks();
    rebuild_table();
    fill_table_edit();
}

bool savepages_command(int id, int code) {
    if (id < kSaveIdFirst || id > kSaveIdLast) return false;
    if (id == ID_T_FILTER && code == CBN_SELCHANGE) {
        rebuild_table();
        fill_table_edit();
    } else if (id == ID_T_APPLY) {
        apply_table();
    } else if (id == ID_R_BLOCK && code == CBN_SELCHANGE) {
        refresh_dump();
    } else if (id == ID_R_READ) {
        raw_read();
    } else if (id == ID_R_SET) {
        raw_set();
    } else {
        return true;  // edits and other controls of our range: nothing to do
    }
    return true;
}

bool savepages_notify(NMHDR* nm, LPARAM l, LRESULT& result) {
    result = 0;
    if (nm->hwndFrom != S.t_list) return false;
    if (nm->code == LVN_GETDISPINFOW) {
        auto* di = reinterpret_cast<NMLVDISPINFOW*>(l);
        BmhSaveDoc* d = doc();
        if ((di->item.mask & LVIF_TEXT) && d && size_t(di->item.iItem) < S.shown.size()) {
            size_t t = S.shown[size_t(di->item.iItem)];
            auto r = d->record(t);
            std::wstring s;
            switch (di->item.iSubItem) {
            case 0: s = BmhSaveDoc::league_of(t) < 0 ? L"Pokal" : std::to_wstring(BmhSaveDoc::league_of(t) + 1); break;
            case 1: s = std::to_wstring(t); break;
            case 2: s = widen(d->club_name(t)); break;
            case 3: s = std::to_wstring(r.games()); break;
            case 4: s = std::to_wstring(r.wins); break;
            case 5: s = std::to_wstring(r.draws); break;
            case 6: s = std::to_wstring(r.defeats); break;
            case 7: s = std::to_wstring(r.goals_for) + L":" + std::to_wstring(r.goals_against); break;
            case 8: s = std::to_wstring(r.points); break;
            }
            S.buf = s;
            di->item.pszText = S.buf.data();
        }
        return true;
    }
    if (nm->code == LVN_ITEMCHANGED) {
        auto* lv = reinterpret_cast<NMLISTVIEW*>(l);
        if ((lv->uChanged & LVIF_STATE) && (lv->uNewState & LVIS_SELECTED)) {
            S.t_sel = lv->iItem;
            fill_table_edit();
            if (S.host.table_selected) S.host.table_selected(S.t_sel >= 0 && size_t(S.t_sel) < S.shown.size() ? int(S.shown[size_t(S.t_sel)]) : -1);
        }
        return true;
    }
    return false;
}

} // namespace eddi::ui
