// SPDX-License-Identifier: GPL-3.0-only
#define NOMINMAX
#include "editor/eddi_texts.hpp"

#include <commdlg.h>

#include <algorithm>
#include <cctype>
#include <memory>
#include <vector>

#include "editor/bmh_text_doc.hpp"
#include "editor/text_hints.hpp"
#include "formats/bmh_font.hpp"

namespace fs = std::filesystem;

namespace eddi::ui {
namespace {

enum {
    T_SEARCH = 3600, T_ONLYCHG, T_LIST, T_EDIT, T_ORIG, T_APPLY, T_RESET, T_UNDO, T_REDO, T_INFO, T_SEARCHLABEL, T_ORIGLABEL, T_EDITLABEL,
    T_GROUP, T_REFBTN, T_REF, T_REFLABEL, T_DETAIL,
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
std::string lower(std::string s) {
    for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

struct State {
    TextsHost host;
    std::unique_ptr<BmhTextDoc> doc;
    bmh::Font font_s, font_m;
    bool have_fonts = false;
    HWND search{}, only{}, list{}, edit{}, orig{}, apply{}, reset{}, undo{}, redo{}, info{}, labels[4]{}, group{}, refbtn{}, ref{}, detail{};
    std::vector<size_t> shown;
    long sel = -1;
    bool edit_dirty = false;  // the edit box was typed in and not applied yet
    bool filling = false;
    bool hints = true;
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

// German title of the group a text belongs to ("" without hint table)
std::string group_of(size_t i) {
    if (!S.hints) return std::string();
    std::string k = hint_group_key(i);
    return k.empty() ? std::string() : group_title(k);
}

void rebuild() {
    S.shown.clear();
    S.sel = -1;
    if (S.ok) {
        std::string q = lower(narrow(get_text(S.search)));
        bool only = SendMessageW(S.only, BM_GETCHECK, 0, 0) == BST_CHECKED;
        int gsel = int(SendMessageW(S.group, CB_GETCURSEL, 0, 0));  // 0 = all groups
        std::string gkey = gsel > 0 && size_t(gsel) <= hint_groups().size() ? hint_groups()[size_t(gsel) - 1].key : std::string();
        for (size_t i = 0; i < S.doc->count(); ++i) {
            if (only && !S.doc->changed(i)) continue;
            if (!gkey.empty() && (hint_group_key(i).empty() ? std::string("?") : hint_group_key(i)) != gkey) continue;
            if (!q.empty() && lower(S.doc->display(i)).find(q) == std::string::npos && std::to_string(i) != q && (!S.hints || lower(text_hint(i).name).find(q) == std::string::npos) &&
                lower(group_of(i)).find(q) == std::string::npos)
                continue;
            S.shown.push_back(i);
        }
    }
    ListView_SetItemCountEx(S.list, int(S.shown.size()), 0);
    InvalidateRect(S.list, nullptr, TRUE);
    S.filling = true;
    SetWindowTextW(S.edit, L"");
    SetWindowTextW(S.orig, L"");
    SetWindowTextW(S.ref, L"");
    SetWindowTextW(S.detail, L"");
    S.filling = false;
    S.edit_dirty = false;
    for (HWND h : {S.edit, S.apply, S.reset}) EnableWindow(h, false);
}

void update_info() {
    if (!S.ok) return;
    std::wstring t = widen(S.doc->file_name() + ": " + std::to_string(S.doc->count()) + " Texte, " + std::to_string(S.doc->changed_count()) + " geändert; Platz im Puffer: " +
                           std::to_string(S.doc->data_size()) + " von " + std::to_string(S.doc->buffer_size()) + " Bytes" +
                           (S.doc->data_size() > S.doc->buffer_size() ? " (der Puffer wächst beim Speichern mit)" : "") + "; " + std::to_string(S.shown.size()) + " in der Liste");
    if (S.sel >= 0 && size_t(S.sel) < S.shown.size()) {
        size_t i = S.shown[size_t(S.sel)];
        std::string b = S.doc->bytes(i);
        t += widen("   |   Text " + std::to_string(i) + ": " + std::to_string(b.size()) + " Bytes");
        if (S.have_fonts) t += widen(", Breite " + std::to_string(pixel_width(S.font_s, b)) + " Pixel (klein) / " + std::to_string(pixel_width(S.font_m, b)) + " (mittel)");
    }
    SetWindowTextW(S.info, t.c_str());
}

void refresh_buttons() {
    EnableWindow(S.undo, S.ok && S.doc->can_undo());
    EnableWindow(S.redo, S.ok && S.doc->can_redo());
}

// The help text of the selected entry
std::wstring detail_text(size_t i) {
    if (!S.hints) return L"Für BM97/BM98 gibt es noch keine Hilfe zu den Texten: die Hilfe gilt für Bundesliga Manager Hattrick.";
    const TextHint& h = text_hint(i);
    if (!h.name[0]) return L"Zu diesem Text gibt es keine Hilfe.";
    std::string t = "Bereich: " + group_of(i) + "   |   Vorgeschlagener Name: " + h.name + " (" + name_words(h.name) + ")\r\nArt: " + kind_title(h.kind);
    if (h.usage[0]) t += "\r\nVerwendung (englisch, aus OpenBMH): " + std::string(h.usage);
    return widen(t);
}

void fill_edit() {
    bool ok = S.ok && S.sel >= 0 && size_t(S.sel) < S.shown.size();
    S.filling = true;
    if (ok) {
        size_t i = S.shown[size_t(S.sel)];
        SetWindowTextW(S.edit, widen(S.doc->display(i)).c_str());
        SetWindowTextW(S.orig, widen(S.doc->original_display(i)).c_str());
        SetWindowTextW(S.ref, widen(S.doc->has_reference() ? S.doc->reference_display(i) : std::string()).c_str());
        SetWindowTextW(S.detail, detail_text(i).c_str());
    } else {
        SetWindowTextW(S.edit, L"");
        SetWindowTextW(S.orig, L"");
        SetWindowTextW(S.ref, L"");
        SetWindowTextW(S.detail, L"");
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

void fill_groups() {
    SendMessageW(S.group, CB_RESETCONTENT, 0, 0);
    SendMessageW(S.group, CB_ADDSTRING, 0, LPARAM(L"Alle Bereiche"));
    if (S.hints)
        for (const HintGroup& g : hint_groups()) SendMessageW(S.group, CB_ADDSTRING, 0, LPARAM(widen(g.title + " (" + std::to_string(g.count) + ")").c_str()));
    SendMessageW(S.group, CB_SETCURSEL, 0, 0);
}

void update_reference_label() {
    std::wstring t = S.doc && S.doc->has_reference() ? widen("Vergleich: " + S.doc->reference_name()) : L"Vergleich";
    SetWindowTextW(S.labels[3], t.c_str());
}

} // namespace

void texts_init(const TextsHost& host) {
    S.host = host;
    S.hints = !host.bm98;
    S.doc = std::make_unique<BmhTextDoc>(host.folder, host.bm98 ? TextCodec::Cp437 : TextCodec::Iso646De);
    S.ok = S.doc->load();
    if (S.ok && !host.bm98) text_hint_layout(S.doc->count());
    // an English TEXTE.BLK next to the German file serves as comparison automatically
    if (S.ok && S.doc->file_name() != "TEXTE.BLK") {
        std::error_code ec;
        if (fs::is_regular_file(host.folder / "TEXTE.BLK", ec)) S.doc->load_reference(host.folder / "TEXTE.BLK");
    }
    try {
        S.font_s = bmh::load_font(host.folder / "F" / "BMH3.FNT");
        S.font_m = bmh::load_font(host.folder / "F" / "BMH2.FNT");
        S.have_fonts = true;
    } catch (const std::exception&) {
    }
    S.search = make(L"EDIT", L"", WS_BORDER | ES_AUTOHSCROLL | WS_TABSTOP, T_SEARCH);
    S.labels[0] = make(L"STATIC", L"Suchen", SS_LEFT, T_SEARCHLABEL);
    S.only = make(L"BUTTON", L"nur geänderte", BS_AUTOCHECKBOX | WS_TABSTOP, T_ONLYCHG);
    S.group = make(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, T_GROUP);
    S.list = make(WC_LISTVIEWW, L"", LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS | LVS_OWNERDATA | WS_BORDER | WS_TABSTOP, T_LIST);
    ListView_SetExtendedListViewStyle(S.list, LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES | LVS_EX_DOUBLEBUFFER);
    int ci = 0;
    for (auto [t, w] : std::initializer_list<std::pair<const wchar_t*, int>>{{L"Nr", 50}, {L"Bereich", 140}, {L"Text", 520}, {L"Bytes", 55}, {L"Br. klein", 70}, {L"Br. mittel", 75}, {L"", 24}}) {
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
    S.labels[3] = make(L"STATIC", L"Vergleich", SS_LEFT, T_REFLABEL);
    S.ref = make(L"EDIT", L"", WS_BORDER | ES_AUTOHSCROLL | ES_READONLY, T_REF);
    S.refbtn = make(L"BUTTON", L"Vergleichsdatei laden…", BS_PUSHBUTTON | WS_TABSTOP, T_REFBTN);
    S.detail = make(L"EDIT", L"", WS_BORDER | ES_MULTILINE | ES_READONLY, T_DETAIL);
    S.apply = make(L"BUTTON", L"Übernehmen", BS_PUSHBUTTON | WS_TABSTOP, T_APPLY);
    S.reset = make(L"BUTTON", L"Auf Original", BS_PUSHBUTTON | WS_TABSTOP, T_RESET);
    S.undo = make(L"BUTTON", L"Rückgängig", BS_PUSHBUTTON | WS_TABSTOP, T_UNDO);
    S.redo = make(L"BUTTON", L"Wiederholen", BS_PUSHBUTTON | WS_TABSTOP, T_REDO);
    S.info = make(L"STATIC", L"", SS_LEFT | SS_ENDELLIPSIS, T_INFO);
    if (!S.ok) SetWindowTextW(S.info, widen("Texte nicht verfügbar: " + S.doc->status()).c_str());
    fill_groups();
    update_reference_label();
    rebuild();
    refresh_buttons();
    update_info();
}

void texts_show(bool on) {
    for (HWND h : {S.search, S.only, S.group, S.list, S.edit, S.orig, S.ref, S.refbtn, S.detail, S.apply, S.reset, S.undo, S.redo, S.info, S.labels[0], S.labels[1], S.labels[2], S.labels[3]})
        ShowWindow(h, on ? SW_SHOW : SW_HIDE);
}

void texts_layout(int x, int y, int w, int h) {
    MoveWindow(S.labels[0], x, y + 3, 55, 18, TRUE);
    MoveWindow(S.search, x + 60, y, 260, 22, TRUE);
    MoveWindow(S.only, x + 330, y + 1, 130, 22, TRUE);
    MoveWindow(S.group, x + 470, y, 300, 400, TRUE);
    int bottom = 235;
    MoveWindow(S.list, x, y + 30, w, std::max(100, h - 30 - bottom), TRUE);
    int ey = y + h - bottom + 8;
    MoveWindow(S.labels[1], x, ey + 3, 95, 18, TRUE);
    MoveWindow(S.edit, x + 100, ey, w - 100, 22, TRUE);
    MoveWindow(S.labels[2], x, ey + 33, 95, 18, TRUE);
    MoveWindow(S.orig, x + 100, ey + 30, w - 100, 22, TRUE);
    MoveWindow(S.labels[3], x, ey + 63, 98, 18, TRUE);
    MoveWindow(S.ref, x + 100, ey + 60, std::max(100, w - 100 - 190), 22, TRUE);
    MoveWindow(S.refbtn, x + w - 184, ey + 58, 184, 26, TRUE);
    MoveWindow(S.apply, x + 100, ey + 92, 110, 26, TRUE);
    MoveWindow(S.reset, x + 216, ey + 92, 110, 26, TRUE);
    MoveWindow(S.undo, x + 332, ey + 92, 100, 26, TRUE);
    MoveWindow(S.redo, x + 438, ey + 92, 100, 26, TRUE);
    MoveWindow(S.detail, x, ey + 124, w, 52, TRUE);
    MoveWindow(S.info, x, ey + 182, w, 20, TRUE);
}

bool texts_command(int id, int code) {
    if (id < kTextIdFirst || id > kTextIdLast) return false;
    if (!S.ok) return true;
    if (id == T_SEARCH && code == EN_CHANGE) {
        apply_edit(true);
        rebuild();
        update_info();
    } else if (id == T_ONLYCHG || (id == T_GROUP && code == CBN_SELCHANGE)) {
        apply_edit(true);
        rebuild();
        update_info();
    } else if (id == T_EDIT && code == EN_CHANGE && !S.filling) {
        S.edit_dirty = true;
    } else if (id == T_REFBTN) {
        wchar_t file[MAX_PATH] = L"";
        OPENFILENAMEW o{sizeof o};
        o.hwndOwner = S.host.main;
        o.lpstrFilter = L"Textdatei (*.BLK)\0*.BLK\0Alle Dateien\0*.*\0";
        o.lpstrFile = file;
        o.nMaxFile = MAX_PATH;
        std::wstring dir = S.host.folder.wstring();
        o.lpstrInitialDir = dir.c_str();
        o.Flags = OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR;
        if (GetOpenFileNameW(&o)) {
            bool done = S.doc->load_reference(file);
            say(done ? "Vergleichsdatei geladen: " + S.doc->reference_name() : S.doc->status());
            update_reference_label();
            fill_edit();
        }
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
            case 1: s = widen(group_of(i)); break;
            case 2: s = widen(S.doc->display(i)); break;
            case 3: s = std::to_wstring(S.doc->bytes(i).size()); break;
            case 4: s = S.have_fonts ? std::to_wstring(pixel_width(S.font_s, S.doc->bytes(i))) : L""; break;
            case 5: s = S.have_fonts ? std::to_wstring(pixel_width(S.font_m, S.doc->bytes(i))) : L""; break;
            case 6: s = S.doc->changed(i) ? L"*" : L""; break;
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
