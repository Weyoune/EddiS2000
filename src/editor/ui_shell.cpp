// SPDX-License-Identifier: GPL-3.0-only
#define NOMINMAX
#include "editor/ui_shell.hpp"

#include <commctrl.h>
#include <commdlg.h>
#include <shellapi.h>
#include <windowsx.h>

#include <algorithm>
#include <filesystem>

#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "comdlg32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")

namespace eddi::ui {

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

int get_int(HWND e, int def) {
    std::wstring s = get_text(e);
    wchar_t* end = nullptr;
    long v = wcstol(s.c_str(), &end, 10);
    return s.empty() || *end ? def : int(v);
}

std::wstring file_dialog(HWND owner, bool save, const wchar_t* filter, const wchar_t* defext, const std::wstring& name, const std::wstring& dir) {
    wchar_t file[MAX_PATH];
    wcsncpy_s(file, name.c_str(), _TRUNCATE);
    OPENFILENAMEW o{sizeof o};
    o.hwndOwner = owner;
    o.lpstrFilter = filter;
    o.lpstrFile = file;
    o.nMaxFile = MAX_PATH;
    o.lpstrDefExt = defext;
    o.lpstrInitialDir = dir.empty() ? nullptr : dir.c_str();
    o.Flags = OFN_NOCHANGEDIR | (save ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST);
    return (save ? GetSaveFileNameW(&o) : GetOpenFileNameW(&o)) ? std::wstring(file) : std::wstring();
}

void paint_bgra(HDC dc, const std::vector<uint8_t>& px, int w, int h, int zoom) {
    if (px.empty() || w <= 0 || h <= 0) return;
    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof bi.bmiHeader;
    bi.bmiHeader.biWidth = w;
    bi.bmiHeader.biHeight = -h;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    StretchDIBits(dc, 0, 0, w * zoom, h * zoom, 0, 0, w, h, px.data(), &bi, DIB_RGB_COLORS, SRCCOPY);
}

int px(HWND window, int v) {
    static auto get_dpi = reinterpret_cast<UINT(WINAPI*)(HWND)>(GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDpiForWindow"));
    const UINT dpi = get_dpi && window ? get_dpi(window) : 96;
    return MulDiv(v, int(dpi), 96);
}

namespace {

struct Instance {
    Shell* shell = nullptr;
};
Instance g_instance;   // one shell per process (every editor is its own process)

void add(HMENU m, UINT id, const std::wstring& text) { AppendMenuW(m, MF_STRING, id, text.c_str()); }

HFONT make_font(HWND w) {
    NONCLIENTMETRICSW ncm{sizeof ncm};
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof ncm, &ncm, 0);
    LOGFONTW lf = ncm.lfMessageFont;
    lf.lfHeight = -px(w, 13);   // slightly larger than the 9 pt dialog font: easier to read in long lists
    wcscpy_s(lf.lfFaceName, L"Segoe UI");
    return CreateFontIndirectW(&lf);
}

void open_docs(HWND owner) {
    wchar_t exe[MAX_PATH];
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    std::filesystem::path p = std::filesystem::path(exe).parent_path();
    for (const char* name : {"EDDIS2000.md", "docs/EDDIS2000.md"})
        if (std::filesystem::exists(p / name)) {
            ShellExecuteW(owner, L"open", (p / name).wstring().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            return;
        }
    MessageBoxW(owner, L"Die Anleitung (EDDIS2000.md) liegt neben eddis2000.exe, wurde dort aber nicht gefunden.", L"EddiS2000", MB_OK | MB_ICONINFORMATION);
}

// Undo and redo: a window may give hooks; otherwise the visible, enabled page button "Rückgängig"/"Wiederholen" (pictures, desk, crests) is used.
HWND page_button(HWND main, const wchar_t* caption) {
    struct Find { const wchar_t* caption; HWND found; } f{caption, nullptr};
    EnumChildWindows(main, [](HWND c, LPARAM p) -> BOOL {
        auto* fd = reinterpret_cast<Find*>(p);
        wchar_t cls[16] = {}, text[32] = {};
        GetClassNameW(c, cls, 16);
        GetWindowTextW(c, text, 32);
        if (lstrcmpiW(cls, L"Button") == 0 && lstrcmpW(text, fd->caption) == 0 && IsWindowVisible(c)) {
            fd->found = c;
            return FALSE;
        }
        return TRUE;
    }, reinterpret_cast<LPARAM>(&f));
    return f.found;
}
bool can_step(const Shell& s, bool undo) {
    if (undo ? s.hooks.can_undo : s.hooks.can_redo) return (undo ? s.hooks.can_undo : s.hooks.can_redo)();
    HWND b = page_button(s.main, undo ? L"Rückgängig" : L"Wiederholen");
    return b && IsWindowEnabled(b);
}
void step(Shell& s, bool undo) {
    if (!can_step(s, undo)) return;
    if (undo ? s.hooks.undo : s.hooks.redo) {
        (undo ? s.hooks.undo : s.hooks.redo)();
        return;
    }
    SendMessageW(page_button(s.main, undo ? L"Rückgängig" : L"Wiederholen"), BM_CLICK, 0, 0);
}

LRESULT CALLBACK shell_proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    Shell* s = g_instance.shell;
    if (!s || !s->main) {
        if (m == WM_NCCREATE || m == WM_CREATE || !s) return DefWindowProcW(h, m, w, l);
    }
    try {
        switch (m) {
        case WM_SIZE:
            if (s && s->tab) {
                SendMessageW(s->toolbar, TB_AUTOSIZE, 0, 0);
                SendMessageW(s->status, WM_SIZE, 0, 0);
                RECT r, tr;
                GetClientRect(h, &r);
                GetWindowRect(s->toolbar, &tr);
                const int top = tr.bottom - tr.top;
                MoveWindow(s->tab, 0, top, r.right, px(h, 30), TRUE);
                const int n = std::max(1, TabCtrl_GetItemCount(s->tab));
                TabCtrl_SetItemSize(s->tab, std::max<int>(px(h, 70), std::min<int>(px(h, 120), (int(r.right) - px(h, 8)) / n)), px(h, 26));   // all tabs fit; 120 px like the OpenEM editor
                const int right = std::max<int>(px(h, 200), r.right - px(h, 160));
                int parts[2] = {right, -1};
                SendMessageW(s->status, SB_SETPARTS, 2, reinterpret_cast<LPARAM>(parts));
                if (s->hooks.layout) s->hooks.layout();
            }
            return 0;
        case WM_COMMAND: {
            const int id = LOWORD(w);
            switch (id) {
            case CMD_SAVE:
                if (s->hooks.save) s->hooks.save();
                s->refresh();
                return 0;
            case CMD_DISCARD:
                if (s->hooks.dirty && s->hooks.dirty() && MessageBoxW(h, L"Alle ungespeicherten Änderungen verwerfen?", L"EddiS2000", MB_YESNO | MB_ICONQUESTION) != IDYES) return 0;
                if (s->hooks.discard) s->hooks.discard();
                s->refresh();
                return 0;
            case CMD_EXIT: SendMessageW(h, WM_CLOSE, 0, 0); return 0;
            case CMD_UNDO:
                step(*s, true);
                s->refresh();
                return 0;
            case CMD_REDO:
                step(*s, false);
                s->refresh();
                return 0;
            case CMD_NEXT_TAB: case CMD_PREV_TAB: {
                const int n = TabCtrl_GetItemCount(s->tab);
                if (n > 0) s->set_page((s->page() + (id == CMD_NEXT_TAB ? 1 : n - 1)) % n);
                return 0;
            }
            case CMD_DOCS: open_docs(h); return 0;
            case CMD_ABOUT:
                MessageBoxW(h, L"EddiS2000 – ein Editor für die Software-2000-Managerspiele (BMH, BM97/98, BMP, Eishockey Manager).\n\nBearbeitet werden Originaldateien; vor dem ersten Speichern entsteht eine .bak-Sicherung.\n"
                               L"Die Anleitung (Hilfe → Anleitung) beschreibt jede Seite.",
                    L"Info", MB_OK | MB_ICONINFORMATION);
                return 0;
            default:
                if (s->hooks.command && s->hooks.command(id)) {
                    s->refresh();
                    return 0;
                }
                if (id == CMD_ZOOM_IN || id == CMD_ZOOM_OUT) {
                    // every page with a zoom has a visible drop-down whose items read "Zoom Nx": step it and tell the page as the user would
                    struct Find { HWND found = nullptr; } f;
                    EnumChildWindows(h, [](HWND c, LPARAM p) -> BOOL {
                        wchar_t cls[16] = {};
                        GetClassNameW(c, cls, 16);
                        if (lstrcmpiW(cls, L"ComboBox") != 0 || !IsWindowVisible(c)) return TRUE;
                        const int sel = int(SendMessageW(c, CB_GETCURSEL, 0, 0));
                        wchar_t t[32] = {};
                        if (sel >= 0 && SendMessageW(c, CB_GETLBTEXT, sel, reinterpret_cast<LPARAM>(t)) > 0 && wcsncmp(t, L"Zoom ", 5) == 0) {
                            reinterpret_cast<Find*>(p)->found = c;
                            return FALSE;
                        }
                        return TRUE;
                    }, reinterpret_cast<LPARAM>(&f));
                    if (f.found) {
                        const int sel = int(SendMessageW(f.found, CB_GETCURSEL, 0, 0)), n = int(SendMessageW(f.found, CB_GETCOUNT, 0, 0));
                        const int next = std::clamp(sel + (id == CMD_ZOOM_IN ? 1 : -1), 0, n - 1);
                        if (next != sel) {
                            SendMessageW(f.found, CB_SETCURSEL, next, 0);
                            SendMessageW(h, WM_COMMAND, MAKEWPARAM(GetDlgCtrlID(f.found), CBN_SELCHANGE), reinterpret_cast<LPARAM>(f.found));
                        }
                    }
                    return 0;
                }
                break;
            }
            break;
        }
        case WM_NOTIFY: {
            auto* nm = reinterpret_cast<NMHDR*>(l);
            if (nm->hwndFrom == s->tab && nm->code == TCN_SELCHANGE) {
                if (s->hooks.layout) s->hooks.layout();
                if (s->hooks.page_changed) s->hooks.page_changed(s->page());
                s->refresh();
                return 0;
            }
            break;
        }
        case WM_CLOSE:
            if (s->hooks.dirty && s->hooks.dirty()) {
                const int r = MessageBoxW(h, L"Es gibt ungespeicherte Änderungen. Speichern?", L"EddiS2000", MB_YESNOCANCEL | MB_ICONQUESTION);
                if (r == IDCANCEL) return 0;
                if (r == IDYES && s->hooks.save && !s->hooks.save()) return 0;
            }
            DestroyWindow(h);
            return 0;
        case WM_DESTROY: PostQuitMessage(0); return 0;
        default: break;
        }
        LRESULT res = 0;
        if (s && s->hooks.message && s->hooks.message(h, m, w, l, res)) {
            s->refresh();
            return res;
        }
    } catch (const std::exception& e) {
        if (s && s->status) s->set_status(std::string("Fehler: ") + e.what());
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

} // namespace

bool Shell::create(HINSTANCE instance, const Options& opt, Hooks h) {
    inst = instance;
    options = opt;
    hooks = std::move(h);
    g_instance.shell = this;
    INITCOMMONCONTROLSEX icc{sizeof icc, ICC_TAB_CLASSES | ICC_LISTVIEW_CLASSES | ICC_BAR_CLASSES | ICC_WIN95_CLASSES};
    InitCommonControlsEx(&icc);

    WNDCLASSEXW wc{sizeof wc};
    wc.hInstance = inst;
    wc.lpfnWndProc = shell_proc;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    wc.lpszClassName = options.window_class.c_str();
    RegisterClassExW(&wc);

    // menu: Datei, Bearbeiten, Ansicht, Hilfe (window specific items go in front of the common ones)
    menu = CreateMenu();
    HMENU file = CreatePopupMenu(), edit = CreatePopupMenu(), view = CreatePopupMenu(), help = CreatePopupMenu();
    bool own[3] = {false, false, false};
    HMENU parts[3] = {file, edit, view};
    for (const MenuItem& mi : options.menu_items) {
        if (mi.menu >= 0 && mi.menu < 3) {
            add(parts[mi.menu], UINT(mi.id), mi.text);
            own[mi.menu] = true;
        }
    }
    if (own[0]) AppendMenuW(file, MF_SEPARATOR, 0, nullptr);
    add(file, CMD_SAVE, L"&Speichern\tStrg+S");
    if (hooks.discard) add(file, CMD_DISCARD, L"Änderungen &verwerfen");
    AppendMenuW(file, MF_SEPARATOR, 0, nullptr);
    add(file, CMD_EXIT, L"&Beenden\tAlt+F4");
    if (own[1]) AppendMenuW(edit, MF_SEPARATOR, 0, nullptr);
    {
        add(edit, CMD_UNDO, L"&Rückgängig\tStrg+Z");
        add(edit, CMD_REDO, L"&Wiederholen\tStrg+Y");
    }
    if (own[2]) AppendMenuW(view, MF_SEPARATOR, 0, nullptr);
    add(view, CMD_ZOOM_IN, L"&Vergrößern\t+");
    add(view, CMD_ZOOM_OUT, L"&Verkleinern\t-");
    AppendMenuW(view, MF_SEPARATOR, 0, nullptr);
    add(view, CMD_NEXT_TAB, L"&Nächste Seite\tStrg+Tab");
    add(view, CMD_PREV_TAB, L"&Vorherige Seite\tStrg+Umschalt+Tab");
    add(help, CMD_DOCS, L"&Anleitung\tF1");
    add(help, CMD_ABOUT, L"&Info");
    AppendMenuW(menu, MF_POPUP, UINT_PTR(file), L"&Datei");
    AppendMenuW(menu, MF_POPUP, UINT_PTR(edit), L"&Bearbeiten");
    AppendMenuW(menu, MF_POPUP, UINT_PTR(view), L"&Ansicht");
    AppendMenuW(menu, MF_POPUP, UINT_PTR(help), L"&Hilfe");

    main = CreateWindowExW(0, options.window_class.c_str(), options.title.c_str(), WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, CW_USEDEFAULT, CW_USEDEFAULT,
        options.width, options.height, nullptr, menu, inst, nullptr);
    if (!main) return false;
    font = make_font(main);

    toolbar = CreateWindowExW(0, TOOLBARCLASSNAMEW, nullptr, WS_CHILD | WS_VISIBLE | TBSTYLE_FLAT | TBSTYLE_LIST | TBSTYLE_TOOLTIPS | CCS_TOP | CCS_NODIVIDER, 0, 0, 0, 0, main, nullptr, inst, nullptr);
    SendMessageW(toolbar, TB_BUTTONSTRUCTSIZE, sizeof(TBBUTTON), 0);
    SendMessageW(toolbar, TB_SETEXTENDEDSTYLE, 0, TBSTYLE_EX_MIXEDBUTTONS);
    auto btn = [](int id, const std::wstring& text, BYTE style) {
        TBBUTTON b{};
        b.iBitmap = I_IMAGENONE;
        b.idCommand = id;
        b.fsState = TBSTATE_ENABLED;
        b.fsStyle = BYTE(style | BTNS_SHOWTEXT | BTNS_AUTOSIZE);
        b.iString = reinterpret_cast<INT_PTR>(text.c_str());
        return b;
    };
    TBBUTTON sep{};
    sep.fsStyle = BTNS_SEP;
    std::vector<TBBUTTON> buttons;
    {
        buttons.push_back(btn(CMD_UNDO, L"Rückgängig", BTNS_BUTTON));
        buttons.push_back(btn(CMD_REDO, L"Wiederholen", BTNS_BUTTON));
        buttons.push_back(sep);
    }
    buttons.push_back(btn(CMD_SAVE, L"Speichern", BTNS_BUTTON));
    if (!options.tools.empty()) buttons.push_back(sep);
    for (const ToolItem& t : options.tools) buttons.push_back(btn(t.id, t.text, t.check ? BTNS_CHECK : BTNS_BUTTON));
    // the strings must stay alive until TB_ADDBUTTONS has copied them
    SendMessageW(toolbar, TB_ADDBUTTONS, UINT(buttons.size()), reinterpret_cast<LPARAM>(buttons.data()));

    tab = CreateWindowExW(0, WC_TABCONTROLW, nullptr, WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | TCS_FIXEDWIDTH, 0, 0, 0, 0, main, nullptr, inst, nullptr);
    int n = 0;
    for (const std::wstring& p : options.pages) {
        TCITEMW it{TCIF_TEXT};
        it.pszText = const_cast<wchar_t*>(p.c_str());
        TabCtrl_InsertItem(tab, n++, &it);
    }
    TabCtrl_SetItemSize(tab, px(main, std::max(100, std::min(150, 1000 / std::max(1, n) + 20))), px(main, 26));
    status = CreateWindowExW(0, STATUSCLASSNAMEW, nullptr, WS_CHILD | WS_VISIBLE | SBARS_SIZEGRIP, 0, 0, 0, 0, main, nullptr, inst, nullptr);
    for (HWND c : {toolbar, tab, status}) SendMessageW(c, WM_SETFONT, WPARAM(font), TRUE);
    SendMessageW(main, WM_SETFONT, WPARAM(font), TRUE);
    return true;
}

RECT Shell::content() const {
    RECT r, tr, sr;
    GetClientRect(main, &r);
    GetWindowRect(toolbar, &tr);
    GetWindowRect(status, &sr);
    RECT out{0, (tr.bottom - tr.top) + px(main, 30), r.right, r.bottom - (sr.bottom - sr.top)};
    return out;
}

int Shell::page() const { return std::max(0, TabCtrl_GetCurSel(tab)); }

void Shell::set_page(int i) {
    TabCtrl_SetCurSel(tab, i);
    if (hooks.layout) hooks.layout();
    if (hooks.page_changed) hooks.page_changed(i);
    refresh();
}

void Shell::set_status(const std::string& s) { SendMessageW(status, SB_SETTEXTW, 0, reinterpret_cast<LPARAM>(widen(s).c_str())); }
void Shell::set_info(const std::wstring& t) { SendMessageW(status, SB_SETTEXTW, 1, reinterpret_cast<LPARAM>(t.c_str())); }

void Shell::check_tool(int id, bool on) { SendMessageW(toolbar, TB_CHECKBUTTON, id, on); }
void Shell::enable_tool(int id, bool on) { SendMessageW(toolbar, TB_ENABLEBUTTON, id, on); }

void Shell::refresh() {
    const bool dirty = hooks.dirty && hooks.dirty();
    std::wstring t = options.title;
    if (!options.game.empty()) t += L" - " + options.game;
    if (dirty) t += L" *";
    SetWindowTextW(main, t.c_str());
    const bool cu = can_step(*this, true), cr = can_step(*this, false);
    enable_tool(CMD_SAVE, dirty);
    enable_tool(CMD_UNDO, cu);
    enable_tool(CMD_REDO, cr);
    EnableMenuItem(menu, CMD_SAVE, MF_BYCOMMAND | (dirty ? MF_ENABLED : MF_GRAYED));
    EnableMenuItem(menu, CMD_DISCARD, MF_BYCOMMAND | (dirty ? MF_ENABLED : MF_GRAYED));
    EnableMenuItem(menu, CMD_UNDO, MF_BYCOMMAND | (cu ? MF_ENABLED : MF_GRAYED));
    EnableMenuItem(menu, CMD_REDO, MF_BYCOMMAND | (cr ? MF_ENABLED : MF_GRAYED));
}

int Shell::run(int show_cmd) {
    ACCEL keys[] = {
        {FCONTROL | FVIRTKEY, 'S', CMD_SAVE},          {FCONTROL | FVIRTKEY, 'Z', CMD_UNDO},       {FCONTROL | FVIRTKEY, 'Y', CMD_REDO},        {FVIRTKEY, VK_F1, CMD_DOCS},
        {FVIRTKEY, VK_ADD, CMD_ZOOM_IN},               {FVIRTKEY, VK_OEM_PLUS, CMD_ZOOM_IN},       {FVIRTKEY, VK_SUBTRACT, CMD_ZOOM_OUT},       {FVIRTKEY, VK_OEM_MINUS, CMD_ZOOM_OUT},
        {FCONTROL | FVIRTKEY, VK_TAB, CMD_NEXT_TAB},   {FCONTROL | FSHIFT | FVIRTKEY, VK_TAB, CMD_PREV_TAB},
    };
    HACCEL accel = CreateAcceleratorTableW(keys, int(sizeof keys / sizeof keys[0]));
    SendMessageW(main, WM_SIZE, 0, 0);
    refresh();
    ShowWindow(main, show_cmd);
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        // plain accelerators (+, -) and the edit shortcuts must not swallow text typed into an edit field
        wchar_t cls[16] = {};
        GetClassNameW(GetFocus(), cls, 16);
        const bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
        const bool edit_keys = msg.message == WM_KEYDOWN && (msg.wParam == 'Z' || msg.wParam == 'Y');
        const bool typing = lstrcmpiW(cls, L"EDIT") == 0 && (!ctrl || edit_keys);
        if (typing || !TranslateAcceleratorW(main, accel, &msg)) {
            if (!IsDialogMessageW(main, &msg)) {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
        }
    }
    return int(msg.wParam);
}

} // namespace eddi::ui
