// SPDX-License-Identifier: GPL-3.0-only
#define NOMINMAX
#include "editor/eddi_texts.hpp"

#include <algorithm>
#include <cctype>
#include <memory>
#include <vector>

#include "editor/bmh_text_doc.hpp"
#include "formats/bmh_font.hpp"

namespace fs = std::filesystem;

namespace eddi::ui {
namespace {

enum { T_SEARCH = 3600, T_ONLYCHG, T_LIST, T_EDIT, T_ORIG, T_APPLY, T_RESET, T_UNDO, T_REDO, T_INFO, T_SEARCHLABEL, T_ORIGLABEL, T_EDITLABEL };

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
std::string lower(std::string s) {
    for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

struct State {
    TextsHost host;
    std::unique_ptr<BmhTextDoc> doc;
    bmh::Font font_s, font_m;
    bool have_fonts = false;
    HWND search{}, only{}, list{}, edit{}, orig{}, apply{}, reset{}, undo{}, redo{}, info{}, labels[3]{};
    std::vector<size_t> shown;
    long sel = -1;
    bool edit_dirty = false;  // the edit box was typed in and not applied yet
    bool filling = false;
    bool ok = false;
    std::wstring buf;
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

std::wstring get_text(HWND e) {
    int n = GetWindowTextLengthW(e);
    std::wstring s(size_t(n) + 1, 0);
    GetWindowTextW(e, s.data(), n + 1);
    s.resize(size_t(n));
    return s;
}

int pixel_width(const bmh::Font& f, const std::string& bytes) { return f.text_width(bytes); }

void rebuild() {
    S.shown.clear();
    S.sel = -1;
    if (S.ok) {
        std::string q = lower(narrow(get_text(S.search)));
        bool only = SendMessageW(S.only, BM_GETCHECK, 0, 0) == BST_CHECKED;
        for (size_t i = 0; i < S.doc->count(); ++i) {
            if (only && !S.doc->changed(i)) continue;
            if (!q.empty() && lower(S.doc->display(i)).find(q) == std::string::npos && std::to_string(i) != q) continue;
            S.shown.push_back(i);
        }
    }
    ListView_SetItemCountEx(S.list, int(S.shown.size()), 0);
    InvalidateRect(S.list, nullptr, TRUE);
    S.filling = true;
    SetWindowTextW(S.edit, L"");
    SetWindowTextW(S.orig, L"");
    S.filling = false;
    S.edit_dirty = false;
    for (HWND h : {S.edit, S.apply, S.reset}) EnableWindow(h, false);
}

void update_info() {
    if (!S.ok) return;
    std::wstring t = widen(S.doc->file_name() + ": " + std::to_string(S.doc->count()) + " Texte, " + std::to_string(S.doc->changed_count()) + " geändert; Platz im Puffer: " +
                           std::to_string(S.doc->data_size()) + " von " + std::to_string(S.doc->buffer_size()) + " Bytes" +
                           (S.doc->data_size() > S.doc->buffer_size() ? " (der Puffer wächst beim Speichern mit)" : ""));
    if (S.sel >= 0 && size_t(S.sel) < S.shown.size()) {
        size_t i = S.shown[size_t(S.sel)];
        std::string b = S.doc->bytes(i);
        t += widen("   |   Text " + std::to_string(i) + ": " + std::to_string(b.size()) + " Bytes");
        if (S.have_fonts) t += widen(", Breite " + std::to_string(pixel_width(S.font_s, b)) + " Pixel (kleine Schrift) / " + std::to_string(pixel_width(S.font_m, b)) + " (mittlere)");
    }
    SetWindowTextW(S.info, t.c_str());
}

void refresh_buttons() {
    EnableWindow(S.undo, S.ok && S.doc->can_undo());
    EnableWindow(S.redo, S.ok && S.doc->can_redo());
}

void fill_edit() {
    bool ok = S.ok && S.sel >= 0 && size_t(S.sel) < S.shown.size();
    S.filling = true;
    if (ok) {
        size_t i = S.shown[size_t(S.sel)];
        SetWindowTextW(S.edit, widen(S.doc->display(i)).c_str());
        SetWindowTextW(S.orig, widen(S.doc->original_display(i)).c_str());
    } else {
        SetWindowTextW(S.edit, L"");
        SetWindowTextW(S.orig, L"");
    }
    S.filling = false;
    S.edit_dirty = false;
    EnableWindow(S.edit, ok);
    EnableWindow(S.apply, ok);
    EnableWindow(S.reset, ok && S.doc->changed(S.shown[size_t(S.sel)]));
    update_info();
}

// Applies the typed text to the selected entry; false (and the message) if it is not valid
bool apply_edit(bool quiet) {
    if (!S.ok || S.sel < 0 || size_t(S.sel) >= S.shown.size() || !S.edit_dirty) return true;
    size_t i = S.shown[size_t(S.sel)];
    if (!S.doc->set_text(i, narrow(get_text(S.edit)))) {
        say(S.doc->status());
        if (!quiet) MessageBoxW(S.host.main, widen(S.doc->status()).c_str(), L"EddiS2000", MB_OK | MB_ICONWARNING);
        return false;
    }
    S.edit_dirty = false;
    ListView_RedrawItems(S.list, int(S.sel), int(S.sel));
    refresh_buttons();
    update_info();
    changed();
    return true;
}

} // namespace

void texts_init(const TextsHost& host) {
    S.host = host;
    S.doc = std::make_unique<BmhTextDoc>(host.folder);
    S.ok = S.doc->load();
    try {
        S.font_s = bmh::load_font(host.folder / "F" / "BMH3.FNT");
        S.font_m = bmh::load_font(host.folder / "F" / "BMH2.FNT");
        S.have_fonts = true;
    } catch (const std::exception&) {
    }
    S.search = make(L"EDIT", L"", WS_BORDER | ES_AUTOHSCROLL | WS_TABSTOP, T_SEARCH);
    S.labels[0] = make(L"STATIC", L"Suchen", SS_LEFT, T_SEARCHLABEL);
    S.only = make(L"BUTTON", L"nur geänderte", BS_AUTOCHECKBOX | WS_TABSTOP, T_ONLYCHG);
    S.list = make(WC_LISTVIEWW, L"", LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS | LVS_OWNERDATA | WS_BORDER | WS_TABSTOP, T_LIST);
    ListView_SetExtendedListViewStyle(S.list, LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES | LVS_EX_DOUBLEBUFFER);
    int ci = 0;
    for (auto [t, w] : std::initializer_list<std::pair<const wchar_t*, int>>{{L"Nr", 50}, {L"Text", 640}, {L"Bytes", 55}, {L"Breite (klein)", 100}, {L"Breite (mittel)", 100}, {L"", 24}}) {
        LVCOLUMNW c{};
        c.mask = LVCF_TEXT | LVCF_WIDTH;
        c.pszText = const_cast<wchar_t*>(t);
        c.cx = w;
        ListView_InsertColumn(S.list, ci++, &c);
    }
    S.labels[1] = make(L"STATIC", L"Text", SS_LEFT, T_EDITLABEL);
    S.edit = make(L"EDIT", L"", WS_BORDER | ES_AUTOHSCROLL | WS_TABSTOP, T_EDIT);
    S.labels[2] = make(L"STATIC", L"Original", SS_LEFT, T_ORIGLABEL);
    S.orig = make(L"EDIT", L"", WS_BORDER | ES_AUTOHSCROLL | ES_READONLY, T_ORIG);
    S.apply = make(L"BUTTON", L"Übernehmen", BS_PUSHBUTTON | WS_TABSTOP, T_APPLY);
    S.reset = make(L"BUTTON", L"Auf Original", BS_PUSHBUTTON | WS_TABSTOP, T_RESET);
    S.undo = make(L"BUTTON", L"Rückgängig", BS_PUSHBUTTON | WS_TABSTOP, T_UNDO);
    S.redo = make(L"BUTTON", L"Wiederholen", BS_PUSHBUTTON | WS_TABSTOP, T_REDO);
    S.info = make(L"STATIC", L"", SS_LEFT | SS_ENDELLIPSIS, T_INFO);
    if (!S.ok) {
        SetWindowTextW(S.info, widen("Texte nicht verfügbar: " + S.doc->status()).c_str());
    }
    rebuild();
    refresh_buttons();
    update_info();
}

void texts_show(bool on) {
    for (HWND h : {S.search, S.only, S.list, S.edit, S.orig, S.apply, S.reset, S.undo, S.redo, S.info, S.labels[0], S.labels[1], S.labels[2]}) ShowWindow(h, on ? SW_SHOW : SW_HIDE);
}

void texts_layout(int x, int y, int w, int h) {
    MoveWindow(S.labels[0], x, y + 3, 55, 18, TRUE);
    MoveWindow(S.search, x + 60, y, 300, 22, TRUE);
    MoveWindow(S.only, x + 372, y + 1, 140, 22, TRUE);
    int bottom = 150;
    MoveWindow(S.list, x, y + 30, w, std::max(100, h - 30 - bottom), TRUE);
    int ey = y + h - bottom + 8;
    MoveWindow(S.labels[1], x, ey + 3, 55, 18, TRUE);
    MoveWindow(S.edit, x + 60, ey, w - 60, 22, TRUE);
    MoveWindow(S.labels[2], x, ey + 33, 55, 18, TRUE);
    MoveWindow(S.orig, x + 60, ey + 30, w - 60, 22, TRUE);
    MoveWindow(S.apply, x + 60, ey + 62, 110, 26, TRUE);
    MoveWindow(S.reset, x + 176, ey + 62, 110, 26, TRUE);
    MoveWindow(S.undo, x + 292, ey + 62, 100, 26, TRUE);
    MoveWindow(S.redo, x + 398, ey + 62, 100, 26, TRUE);
    MoveWindow(S.info, x, ey + 96, w, 20, TRUE);
}

bool texts_command(int id, int code) {
    if (id < kTextIdFirst || id > kTextIdLast) return false;
    if (!S.ok) return true;
    if (id == T_SEARCH && code == EN_CHANGE) {
        apply_edit(true);
        rebuild();
        update_info();
    } else if (id == T_ONLYCHG) {
        apply_edit(true);
        rebuild();
        update_info();
    } else if (id == T_EDIT && code == EN_CHANGE && !S.filling) {
        S.edit_dirty = true;
    } else if (id == T_APPLY) {
        apply_edit(false);
        if (S.sel >= 0) EnableWindow(S.reset, S.doc->changed(S.shown[size_t(S.sel)]));
    } else if (id == T_RESET && S.sel >= 0) {
        if (S.doc->reset(S.shown[size_t(S.sel)])) {
            fill_edit();
            ListView_RedrawItems(S.list, int(S.sel), int(S.sel));
            refresh_buttons();
            changed();
        }
    } else if (id == T_UNDO || id == T_REDO) {
        apply_edit(true);
        bool ok = id == T_UNDO ? S.doc->undo() : S.doc->redo();
        if (ok) {
            fill_edit();
            InvalidateRect(S.list, nullptr, TRUE);
            refresh_buttons();
            changed();
        }
    }
    return true;
}

bool texts_notify(NMHDR* nm, LPARAM l, LRESULT& result) {
    result = 0;
    if (nm->hwndFrom != S.list || !S.ok) return false;
    if (nm->code == LVN_GETDISPINFOW) {
        auto* di = reinterpret_cast<NMLVDISPINFOW*>(l);
        if ((di->item.mask & LVIF_TEXT) && size_t(di->item.iItem) < S.shown.size()) {
            size_t i = S.shown[size_t(di->item.iItem)];
            std::wstring s;
            switch (di->item.iSubItem) {
            case 0: s = std::to_wstring(i); break;
            case 1: s = widen(S.doc->display(i)); break;
            case 2: s = std::to_wstring(S.doc->bytes(i).size()); break;
            case 3: s = S.have_fonts ? std::to_wstring(pixel_width(S.font_s, S.doc->bytes(i))) : L""; break;
            case 4: s = S.have_fonts ? std::to_wstring(pixel_width(S.font_m, S.doc->bytes(i))) : L""; break;
            case 5: s = S.doc->changed(i) ? L"*" : L""; break;
            }
            S.buf = s;
            di->item.pszText = S.buf.data();
        }
        return true;
    }
    if (nm->code == LVN_ITEMCHANGED) {
        auto* lv = reinterpret_cast<NMLISTVIEW*>(l);
        if ((lv->uChanged & LVIF_STATE) && (lv->uNewState & LVIS_SELECTED)) {
            // the text typed for the previous entry is applied first
            long next = lv->iItem;
            if (!apply_edit(true)) {
                // invalid: stay on the entry (the status line says why)
                ListView_SetItemState(S.list, int(next), 0, LVIS_SELECTED);
                ListView_SetItemState(S.list, int(S.sel), LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
                return true;
            }
            S.sel = next;
            fill_edit();
        }
        return true;
    }
    return false;
}

bool texts_dirty() { return S.ok && S.doc && S.doc->dirty(); }

bool texts_save(std::string& message) {
    if (!S.ok) return true;
    if (!apply_edit(false)) {
        message += "Der Text im Eingabefeld ist ungültig  ";
        return false;
    }
    if (!S.doc->dirty()) return true;
    bool ok = S.doc->save();
    message += S.doc->status() + "  ";
    update_info();
    return ok;
}

void texts_revert() {
    if (!S.ok) return;
    S.doc->revert();
    rebuild();
    refresh_buttons();
    update_info();
}

} // namespace eddi::ui
