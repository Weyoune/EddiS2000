// SPDX-License-Identifier: GPL-3.0-only
#define NOMINMAX
#include "editor/eddi_fonts.hpp"

#include <windowsx.h>

#include <algorithm>
#include <memory>
#include <vector>

#include "editor/font_doc.hpp"

namespace fs = std::filesystem;

namespace eddi::ui {
namespace {

enum {
    F_FACE = 3500, F_GRID, F_EDIT, F_PREV, F_UNDO, F_REDO, F_CLEAR, F_COPY, F_PASTE, F_ADV, F_ADVBTN, F_TEXT, F_INFO, F_SAVE, F_ADVLABEL,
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

struct State {
    FontsHost host;
    std::unique_ptr<FontDoc> doc;
    HWND face{}, grid{}, edit{}, prev{}, undo{}, redo{}, clear{}, copy{}, paste{}, adv{}, advbtn{}, text{}, info{}, save{}, advlabel{};
    size_t fi = 0, gi = 0;
    FontGlyph clip;
    bool have_clip = false;
    bool drawing = false, draw_value = true;
    bool initialised = false;
    // geometry of the current face
    int gz = 2, gcw = 24, gch = 24, ez = 12, gmaxw = 1;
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

const FontFace& face() { return S.doc->faces().at(S.fi); }

void compute_geometry() {
    const FontFace& f = face();
    int maxw = 1;
    for (const auto& g : f.glyphs) maxw = std::max({maxw, g.width, g.advance});
    S.gmaxw = maxw;
    S.gz = std::max(1, std::min({3, 26 / maxw, 30 / std::max(1, f.height)}));
    S.gcw = maxw * S.gz + 8;
    S.gch = f.height * S.gz + 8;
    int m = std::max(maxw, f.height);
    S.ez = std::clamp(300 / std::max(1, m), 4, 20);
}

void refresh() {
    if (!S.initialised) return;
    compute_geometry();
    const FontFace& f = face();
    const FontGlyph& g = f.glyphs.at(S.gi);
    EnableWindow(S.undo, S.doc->can_undo());
    EnableWindow(S.redo, S.doc->can_redo());
    EnableWindow(S.paste, S.have_clip);
    EnableWindow(S.adv, f.advance_editable);
    EnableWindow(S.advbtn, f.advance_editable);
    SetWindowTextW(S.adv, std::to_wstring(g.advance).c_str());
    std::wstring t = widen(f.name + ": Zeichen " + S.doc->glyph_label(S.fi, S.gi) + ", " + std::to_string(g.width) + " x " + std::to_string(f.height) + " Pixel" +
                           (f.advance_editable ? ", Vorschub " + std::to_string(g.advance) : ""));
    SetWindowTextW(S.info, t.c_str());
    InvalidateRect(S.grid, nullptr, FALSE);
    InvalidateRect(S.edit, nullptr, FALSE);
    InvalidateRect(S.prev, nullptr, FALSE);
}

std::string current_text() {
    int n = GetWindowTextLengthW(S.text);
    std::wstring s(size_t(n) + 1, 0);
    GetWindowTextW(S.text, s.data(), n + 1);
    s.resize(size_t(n));
    return narrow(s);
}

void blit(HWND h, const std::vector<uint32_t>& px, int W, int H) {
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(h, &ps);
    BITMAPINFO bi{};
    bi.bmiHeader = {sizeof(BITMAPINFOHEADER), W, -H, 1, 32, BI_RGB};
    StretchDIBits(dc, 0, 0, W, H, 0, 0, W, H, px.data(), &bi, DIB_RGB_COLORS, SRCCOPY);
    EndPaint(h, &ps);
}

void fill_rect(std::vector<uint32_t>& px, int W, int x0, int y0, int w, int h, uint32_t c) {
    for (int y = y0; y < y0 + h; ++y)
        for (int x = x0; x < x0 + w; ++x)
            if (x >= 0 && x < W && y >= 0 && size_t(y) * size_t(W) + size_t(x) < px.size()) px[size_t(y) * size_t(W) + size_t(x)] = c;
}

// ---- glyph grid ----------------------------------------------------------------------------------------

constexpr int kCols = 16;

LRESULT CALLBACK grid_proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (!S.initialised) return DefWindowProcW(h, m, w, l);
    switch (m) {
    case WM_PAINT: {
        const FontFace& f = face();
        int rows = (int(f.glyphs.size()) + kCols - 1) / kCols, W = kCols * S.gcw, H = rows * S.gch;
        std::vector<uint32_t> px(size_t(W) * size_t(H), 0xFFE8E8E8);
        for (size_t i = 0; i < f.glyphs.size(); ++i) {
            int cx = int(i % kCols) * S.gcw, cy = int(i / kCols) * S.gch;
            fill_rect(px, W, cx + 1, cy + 1, S.gcw - 2, S.gch - 2, i == S.gi ? 0xFFFFE680 : 0xFFFFFFFF);
            const FontGlyph& g = f.glyphs[i];
            for (int y = 0; y < f.height; ++y)
                for (int x = 0; x < g.width; ++x)
                    if (g.px[size_t(y) * size_t(g.width) + size_t(x)]) fill_rect(px, W, cx + 4 + x * S.gz, cy + 4 + y * S.gz, S.gz, S.gz, 0xFF000000);
        }
        blit(h, px, W, H);
        return 0;
    }
    case WM_LBUTTONDOWN: {
        size_t i = size_t(GET_Y_LPARAM(l) / S.gch) * kCols + size_t(GET_X_LPARAM(l) / S.gcw);
        if (i < face().glyphs.size()) {
            S.gi = i;
            refresh();
        }
        return 0;
    }
    case WM_ERASEBKGND: return 1;
    }
    return DefWindowProcW(h, m, w, l);
}

// ---- magnified glyph ----------------------------------------------------------------------------------------

LRESULT CALLBACK edit_proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (!S.initialised) return DefWindowProcW(h, m, w, l);
    switch (m) {
    case WM_PAINT: {
        const FontFace& f = face();
        const FontGlyph& g = f.glyphs.at(S.gi);
        int W = S.gmaxw * S.ez, H = f.height * S.ez;
        std::vector<uint32_t> px(size_t(W) * size_t(H), 0xFFC8C8C8);  // grey: beyond the width of this glyph
        for (int y = 0; y < f.height; ++y)
            for (int x = 0; x < g.width; ++x)
                fill_rect(px, W, x * S.ez + 1, y * S.ez + 1, S.ez - 1, S.ez - 1, g.px[size_t(y) * size_t(g.width) + size_t(x)] ? 0xFF000000 : 0xFFF4F4F4);
        // the baseline
        fill_rect(px, W, 0, (f.baseline + 1) * S.ez - 1, W, 1, 0xFFE04040);
        blit(h, px, W, H);
        return 0;
    }
    case WM_LBUTTONDOWN:
    case WM_RBUTTONDOWN: {
        const FontGlyph& g = face().glyphs.at(S.gi);
        int x = GET_X_LPARAM(l) / S.ez, y = GET_Y_LPARAM(l) / S.ez;
        if (x < 0 || y < 0 || x >= g.width || y >= face().height) return 0;
        SetFocus(h);
        // pressing on a set pixel erases while dragging, on an empty pixel it draws (right button always erases)
        bool cur = g.px[size_t(y) * size_t(g.width) + size_t(x)] != 0;
        S.draw_value = m == WM_RBUTTONDOWN ? false : !cur;
        S.doc->begin_stroke(S.fi, S.gi);
        S.doc->set_pixel(S.fi, S.gi, x, y, S.draw_value);
        S.drawing = true;
        SetCapture(h);
        refresh();
        changed();
        return 0;
    }
    case WM_MOUSEMOVE:
        if (S.drawing) {
            int x = GET_X_LPARAM(l) / S.ez, y = GET_Y_LPARAM(l) / S.ez;
            if (S.doc->set_pixel(S.fi, S.gi, x, y, S.draw_value)) refresh();
        }
        return 0;
    case WM_LBUTTONUP:
    case WM_RBUTTONUP:
        if (S.drawing) {
            S.drawing = false;
            ReleaseCapture();
            changed();
        }
        return 0;
    case WM_ERASEBKGND: return 1;
    }
    return DefWindowProcW(h, m, w, l);
}

// ---- preview --------------------------------------------------------------------------------------------------

LRESULT CALLBACK prev_proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (!S.initialised) return DefWindowProcW(h, m, w, l);
    if (m == WM_PAINT) {
        RECT rc;
        GetClientRect(h, &rc);
        int W = std::max<int>(1, rc.right), H = std::max<int>(1, rc.bottom);
        std::vector<uint32_t> px(size_t(W) * size_t(H), 0xFF202030);
        FontBitmap b = S.doc->render(S.fi, current_text());
        int z = std::max(1, std::min(3, H / std::max(1, b.h)));
        for (int y = 0; y < b.h; ++y)
            for (int x = 0; x < b.w; ++x)
                if (b.px[size_t(y) * size_t(b.w) + size_t(x)]) fill_rect(px, W, 8 + x * z, 6 + y * z, z, z, 0xFFFFFFFF);
        blit(h, px, W, H);
        return 0;
    }
    if (m == WM_ERASEBKGND) return 1;
    return DefWindowProcW(h, m, w, l);
}

void fill_faces() {
    SendMessageW(S.face, CB_RESETCONTENT, 0, 0);
    for (const auto& f : S.doc->faces()) SendMessageW(S.face, CB_ADDSTRING, 0, LPARAM(widen(f.name).c_str()));
    if (S.fi >= S.doc->faces().size()) S.fi = 0;
    SendMessageW(S.face, CB_SETCURSEL, WPARAM(S.fi), 0);
}

} // namespace

bool fonts_init(const FontsHost& host) {
    fonts_shutdown();
    S.host = host;
    if (host.em) S.doc = std::make_unique<EmFontDoc>(host.folder);
    else S.doc = std::make_unique<BmhFontDoc>(host.folder);
    bool ok = host.em ? static_cast<EmFontDoc*>(S.doc.get())->load() : static_cast<BmhFontDoc*>(S.doc.get())->load();
    if (!ok) {
        say(S.doc->status());
        S.doc.reset();
        return false;
    }
    static bool registered = false;
    if (!registered) {
        WNDCLASSEXW wc{sizeof wc};
        wc.hInstance = host.inst;
        wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
        wc.lpfnWndProc = grid_proc;
        wc.lpszClassName = L"EddiFontGrid";
        RegisterClassExW(&wc);
        wc.hCursor = LoadCursor(nullptr, IDC_CROSS);
        wc.lpfnWndProc = edit_proc;
        wc.lpszClassName = L"EddiFontEdit";
        RegisterClassExW(&wc);
        wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
        wc.lpfnWndProc = prev_proc;
        wc.lpszClassName = L"EddiFontPrev";
        RegisterClassExW(&wc);
        registered = true;
    }
    S.fi = S.gi = 0;
    S.have_clip = false;
    S.face = make(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, F_FACE);
    S.grid = make(L"EddiFontGrid", L"", WS_BORDER, F_GRID);
    S.edit = make(L"EddiFontEdit", L"", WS_BORDER | WS_TABSTOP, F_EDIT);
    S.prev = make(L"EddiFontPrev", L"", WS_BORDER, F_PREV);
    S.undo = make(L"BUTTON", L"Rückgängig", BS_PUSHBUTTON | WS_TABSTOP, F_UNDO);
    S.redo = make(L"BUTTON", L"Wiederholen", BS_PUSHBUTTON | WS_TABSTOP, F_REDO);
    S.clear = make(L"BUTTON", L"Zeichen leeren", BS_PUSHBUTTON | WS_TABSTOP, F_CLEAR);
    S.copy = make(L"BUTTON", L"Kopieren", BS_PUSHBUTTON | WS_TABSTOP, F_COPY);
    S.paste = make(L"BUTTON", L"Einfügen", BS_PUSHBUTTON | WS_TABSTOP, F_PASTE);
    S.advlabel = make(L"STATIC", L"Vorschub", SS_LEFT, F_ADVLABEL);
    S.adv = make(L"EDIT", L"", WS_BORDER | ES_NUMBER | WS_TABSTOP, F_ADV);
    S.advbtn = make(L"BUTTON", L"Setzen", BS_PUSHBUTTON | WS_TABSTOP, F_ADVBTN);
    S.text = make(L"EDIT", L"Bundesliga Manager Hattrick 0123456789 ÄÖÜäöüß", WS_BORDER | ES_AUTOHSCROLL | WS_TABSTOP, F_TEXT);
    S.info = make(L"STATIC", L"", SS_LEFT | SS_ENDELLIPSIS, F_INFO);
    S.save = make(L"BUTTON", L"Speichern", BS_PUSHBUTTON | WS_TABSTOP, F_SAVE);
    S.initialised = true;
    fill_faces();
    refresh();
    return true;
}

void fonts_show(bool on) {
    if (!S.initialised) return;
    for (HWND h : {S.face, S.grid, S.edit, S.prev, S.undo, S.redo, S.clear, S.copy, S.paste, S.adv, S.advbtn, S.text, S.info, S.save, S.advlabel})
        ShowWindow(h, on ? SW_SHOW : SW_HIDE);
}

void fonts_layout(int x, int y, int w, int h) {
    if (!S.initialised) return;
    compute_geometry();
    const FontFace& f = face();
    int rows = (int(f.glyphs.size()) + kCols - 1) / kCols, gw = kCols * S.gcw, gh = rows * S.gch;
    MoveWindow(S.face, x, y, 220, 300, TRUE);
    MoveWindow(S.save, x + 230, y - 1, 110, 26, TRUE);
    MoveWindow(S.info, x + 350, y + 3, std::max(100, w - 350), 20, TRUE);
    MoveWindow(S.grid, x, y + 32, gw + 2, gh + 2, TRUE);
    int by = y + 32 + gh + 10;
    MoveWindow(S.undo, x, by, 100, 26, TRUE);
    MoveWindow(S.redo, x + 106, by, 100, 26, TRUE);
    MoveWindow(S.clear, x + 212, by, 120, 26, TRUE);
    MoveWindow(S.copy, x + 338, by, 90, 26, TRUE);
    MoveWindow(S.paste, x + 434, by, 90, 26, TRUE);
    MoveWindow(S.advlabel, x, by + 38, 70, 18, TRUE);
    MoveWindow(S.adv, x + 74, by + 35, 50, 22, TRUE);
    MoveWindow(S.advbtn, x + 130, by + 33, 80, 26, TRUE);
    int ex = x + gw + 24, gwid = S.gmaxw * S.ez, ghei = f.height * S.ez;
    MoveWindow(S.edit, ex, y + 32, gwid + 2, ghei + 2, TRUE);
    int py = std::max(by + 70, y + 32 + ghei + 20);
    MoveWindow(S.text, x, py, std::max(200, w), 22, TRUE);
    MoveWindow(S.prev, x, py + 28, std::max(200, w), std::max(40, std::min(90, y + h - py - 32)), TRUE);
}

bool fonts_command(int id, int code) {
    if (!S.initialised || id < kFontIdFirst || id > kFontIdLast) return false;
    if (id == F_FACE && code == CBN_SELCHANGE) {
        S.fi = size_t(std::max<LRESULT>(0, SendMessageW(S.face, CB_GETCURSEL, 0, 0)));
        S.gi = 0;
        SendMessageW(S.host.main, WM_SIZE, 0, 0);  // the grid has another size
        refresh();
    } else if (id == F_UNDO) {
        S.doc->undo();
        refresh();
        changed();
    } else if (id == F_REDO) {
        S.doc->redo();
        refresh();
        changed();
    } else if (id == F_CLEAR) {
        S.doc->clear_glyph(S.fi, S.gi);
        refresh();
        changed();
    } else if (id == F_COPY) {
        S.clip = face().glyphs.at(S.gi);
        S.have_clip = true;
        say("Zeichen kopiert");
        refresh();
    } else if (id == F_PASTE && S.have_clip) {
        S.doc->paste_glyph(S.fi, S.gi, S.clip);
        refresh();
        changed();
    } else if (id == F_ADVBTN) {
        wchar_t b[16];
        GetWindowTextW(S.adv, b, 16);
        bool ok = S.doc->set_advance(S.fi, S.gi, _wtoi(b));
        say(ok ? "Vorschub gesetzt" : S.doc->status());
        refresh();
        changed();
    } else if (id == F_TEXT && code == EN_CHANGE) {
        InvalidateRect(S.prev, nullptr, FALSE);
    } else if (id == F_SAVE) {
        std::string msg;
        bool ok = fonts_save(msg);
        say(msg);
        (void)ok;
        changed();
    }
    return true;
}

bool fonts_dirty() { return S.initialised && S.doc && S.doc->dirty(); }

bool fonts_save(std::string& message) {
    if (!S.initialised || !S.doc->dirty()) return true;
    bool ok = S.doc->save();
    message += S.doc->status() + "  ";
    refresh();
    return ok;
}

void fonts_revert() {
    if (!S.initialised) return;
    bool ok = S.host.em ? static_cast<EmFontDoc*>(S.doc.get())->load() : static_cast<BmhFontDoc*>(S.doc.get())->load();
    (void)ok;
    S.gi = 0;
    fill_faces();
    refresh();
}

void fonts_shutdown() {
    if (!S.initialised) return;
    for (HWND h : {S.face, S.grid, S.edit, S.prev, S.undo, S.redo, S.clear, S.copy, S.paste, S.adv, S.advbtn, S.text, S.info, S.save, S.advlabel})
        if (h) DestroyWindow(h);
    S = State{};
}

// ---- stand-alone window (Eishockey Manager) ------------------------------------------------------------------------

namespace {

HWND g_window = nullptr;

LRESULT CALLBACK window_proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_SIZE: {
        RECT rc;
        GetClientRect(h, &rc);
        fonts_layout(10, 10, rc.right - 20, rc.bottom - 20);
        return 0;
    }
    case WM_COMMAND:
        fonts_command(LOWORD(w), HIWORD(w));
        return 0;
    case WM_CLOSE:
        if (fonts_dirty()) {
            int r = MessageBoxW(h, L"Die Schriften haben ungespeicherte Änderungen. Speichern?", L"Schriften", MB_YESNOCANCEL | MB_ICONQUESTION);
            if (r == IDCANCEL) return 0;
            if (r == IDYES) {
                std::string msg;
                if (!fonts_save(msg)) {
                    MessageBoxW(h, widen(msg).c_str(), L"Schriften", MB_OK | MB_ICONERROR);
                    return 0;
                }
            }
        }
        DestroyWindow(h);
        return 0;
    case WM_DESTROY:
        fonts_shutdown();
        g_window = nullptr;
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

} // namespace

void fonts_open_window(HWND parent, const fs::path& em_folder) {
    if (g_window) {
        SetForegroundWindow(g_window);
        return;
    }
    HINSTANCE inst = GetModuleHandleW(nullptr);
    static bool registered = false;
    if (!registered) {
        WNDCLASSEXW wc{sizeof wc};
        wc.hInstance = inst;
        wc.lpfnWndProc = window_proc;
        wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
        wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
        wc.lpszClassName = L"EddiFontWindow";
        RegisterClassExW(&wc);
        registered = true;
    }
    g_window = CreateWindowExW(0, L"EddiFontWindow", L"Schriften des Eishockey Managers (EM.EXE)", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, CW_USEDEFAULT, CW_USEDEFAULT, 980, 720, parent,
                               nullptr, inst, nullptr);
    FontsHost host;
    host.inst = inst;
    host.main = g_window;
    host.font = CreateFontW(-15, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
    host.folder = em_folder;
    host.em = true;
    host.status = [](const std::string& s) {
        if (g_window) SetWindowTextW(g_window, widen("Schriften des Eishockey Managers - " + s).c_str());
    };
    host.changed = [] {
        if (g_window) SetWindowTextW(g_window, fonts_dirty() ? L"Schriften des Eishockey Managers (EM.EXE) *" : L"Schriften des Eishockey Managers (EM.EXE)");
    };
    if (!fonts_init(host)) {
        MessageBoxW(parent, L"Die Schriften in EM.EXE konnten nicht gelesen werden.", L"Schriften", MB_OK | MB_ICONERROR);
        DestroyWindow(g_window);
        g_window = nullptr;
        return;
    }
    fonts_show(true);
    ShowWindow(g_window, SW_SHOW);
    SendMessageW(g_window, WM_SIZE, 0, 0);
}

} // namespace eddi::ui
