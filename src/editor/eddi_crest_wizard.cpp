// SPDX-License-Identifier: GPL-3.0-only
#define NOMINMAX
#include "editor/eddi_crest_wizard.hpp"

#include <commctrl.h>
#include <commdlg.h>
#include <shellapi.h>
#include <windowsx.h>

#include <algorithm>
#include <cstdlib>
#include <memory>
#include <string>
#include <vector>

#include "editor/bm98_crest_doc.hpp"
#include "editor/svg_util.hpp"

namespace fs = std::filesystem;

namespace eddi::ui {
namespace {

enum Id {
    ID_OPEN = 7001, ID_AUTO, ID_RESET, ID_UNDO, ID_TOOL_WAND, ID_TOOL_ERASE, ID_TOOL_RESTORE, ID_TOL, ID_BRUSH,
    ID_THICK, ID_PERSP, ID_SIZE, ID_GLOSS, ID_DIM, ID_MIRROR, ID_EDGE, ID_EDGE_PICK, ID_PLAY, ID_FRAME, ID_TARGET, ID_APPLY, ID_CLOSE,
    ID_CANVAS_CUT = 7100, ID_CANVAS_SPIN, ID_CANVAS_BIG, ID_CANVAS_ICON
};

struct Wiz {
    HWND hwnd{}, cut{}, spin{}, big{}, icon{};
    HWND tol{}, brush{}, thick{}, persp{}, size{}, gloss{}, dim{}, frame{}, mirror{}, edge{}, play{}, target{}, status{}, file{};
    HWND val_tol{}, val_brush{}, val_thick{}, val_persp{}, val_size{}, val_gloss{}, val_dim{};
    HFONT font{};
    int dpi = 96;
    fs::path game;
    Bm98CrestDoc doc;
    std::vector<bm98::Rgba> frames;
    bm98::Rgba big_img, icon_img;
    int cur_frame = 0;
    bool rebuild = false;
    DWORD rebuild_at = 0;
    int tool = ID_TOOL_WAND;
    bool dragging = false;
    bool wrote = false, done = false;
    COLORREF custom[16]{};
    std::vector<int> numbers;
    // geometry of the cut-out canvas
    double cz = 1;      // zoom
    int cox = 0, coy = 0;
};
Wiz* W = nullptr;

int S(int v) { return MulDiv(v, W->dpi, 96); }

std::wstring widen(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
    std::wstring w(size_t(n), 0);
    MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), n);
    return w;
}

HWND make(const wchar_t* cls, const wchar_t* text, DWORD style, int id, int x, int y, int w, int h) {
    HWND c = CreateWindowExW(0, cls, text, WS_CHILD | WS_VISIBLE | style, S(x), S(y), S(w), S(h), W->hwnd, HMENU(INT_PTR(id)), GetModuleHandleW(nullptr), nullptr);
    SendMessageW(c, WM_SETFONT, WPARAM(W->font), TRUE);
    return c;
}

HWND label(const wchar_t* text, int x, int y, int w, int h = 18) { return make(L"STATIC", text, SS_LEFT, -1, x, y, w, h); }

HWND slider(int id, int x, int y, int w, int lo, int hi, int pos, HWND* value) {
    HWND t = make(TRACKBAR_CLASSW, L"", TBS_HORZ | TBS_NOTICKS | WS_TABSTOP, id, x, y, w, 26);
    SendMessageW(t, TBM_SETRANGE, TRUE, MAKELPARAM(lo, hi));
    SendMessageW(t, TBM_SETPOS, TRUE, pos);
    if (value) *value = make(L"STATIC", L"", SS_LEFT, -1, x + w + 6, y + 4, 50, 18);
    return t;
}

int pos(HWND t) { return int(SendMessageW(t, TBM_GETPOS, 0, 0)); }

void set_text(HWND h, const std::wstring& s) { SetWindowTextW(h, s.c_str()); }

// reads all controls into the settings, updates the value labels and schedules a rebuild of the preview
void read_controls(bool schedule = true) {
    auto& s = W->doc.s;
    s.thickness = pos(W->thick);
    s.perspective = pos(W->persp);
    s.size = pos(W->size);
    s.gloss = pos(W->gloss) / 100.0;
    s.background_dim = pos(W->dim) / 100.0;
    s.mirror_back = SendMessageW(W->mirror, BM_GETCHECK, 0, 0) == BST_CHECKED;
    W->doc.auto_tolerance = pos(W->tol);
    set_text(W->val_tol, std::to_wstring(pos(W->tol)) + L" %");
    set_text(W->val_brush, std::to_wstring(pos(W->brush)) + L" px");
    set_text(W->val_thick, std::to_wstring(pos(W->thick)) + L" px");
    set_text(W->val_persp, std::to_wstring(pos(W->persp)));
    set_text(W->val_size, std::to_wstring(pos(W->size)) + L" px");
    set_text(W->val_gloss, std::to_wstring(pos(W->gloss)) + L" %");
    set_text(W->val_dim, std::to_wstring(pos(W->dim)) + L" %");
    if (schedule) {
        W->rebuild = true;
        W->rebuild_at = GetTickCount() + 120;
    }
}

void rebuild_now() {
    W->rebuild = false;
    if (!W->doc.has_source()) return;
    W->frames = W->doc.frames(2);
    W->big_img = W->doc.crest256();
    W->icon_img = W->doc.icon24();
    InvalidateRect(W->spin, nullptr, FALSE);
    InvalidateRect(W->big, nullptr, FALSE);
    InvalidateRect(W->icon, nullptr, FALSE);
    InvalidateRect(W->cut, nullptr, FALSE);
}

// ---- painting ------------------------------------------------------------------------------------------------------------------------
// draws a picture scaled (nearest neighbour) over a checkerboard into a DIB and blits it
void paint_rgba(HDC dc, const RECT& rc, const bm98::Rgba* im, double zoom, int ox, int oy, const bm98::Rgba* ghost = nullptr) {
    const int w = rc.right - rc.left, h = rc.bottom - rc.top;
    if (w <= 0 || h <= 0) return;
    std::vector<uint32_t> buf(size_t(w) * size_t(h));
    const int cell = std::max(4, S(8));
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const uint32_t chk = ((x / cell + y / cell) & 1) ? 0xC8C8C8 : 0xA0A0A0;
            uint32_t col = chk;
            if (im && im->w > 0) {
                const int sx = int(std::floor((x - ox) / zoom)), sy = int(std::floor((y - oy) / zoom));
                if (sx >= 0 && sy >= 0 && sx < im->w && sy < im->h) {
                    const uint8_t* p = im->at(sx, sy);
                    int a = p[3];
                    int r = p[2], g = p[1], b = p[0];
                    uint32_t bg = chk;
                    if (ghost && a < 255 && ghost->at(sx, sy)[3] >= 128) {   // removed parts are shown faintly so the user sees what was cut away
                        const uint8_t* q = ghost->at(sx, sy);
                        const int ga = (255 - a) * 70 / 255;
                        bg = uint32_t(((((chk >> 16) & 255) * (255 - ga) + q[2] * ga) / 255) << 16 | ((((chk >> 8) & 255) * (255 - ga) + q[1] * ga) / 255) << 8 | (((chk & 255) * (255 - ga) + q[0] * ga) / 255));
                    }
                    const int br = (bg >> 16) & 255, bgc = (bg >> 8) & 255, bb = bg & 255;
                    col = uint32_t(((r * a + br * (255 - a)) / 255) << 16 | ((g * a + bgc * (255 - a)) / 255) << 8 | ((b * a + bb * (255 - a)) / 255));
                }
            }
            buf[size_t(y) * size_t(w) + size_t(x)] = col;
        }
    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof bi.bmiHeader;
    bi.bmiHeader.biWidth = w;
    bi.bmiHeader.biHeight = -h;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    SetDIBitsToDevice(dc, rc.left, rc.top, UINT(w), UINT(h), 0, 0, 0, UINT(h), buf.data(), &bi, DIB_RGB_COLORS);
}

LRESULT CALLBACK canvas_proc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    const int id = GetDlgCtrlID(h);
    switch (m) {
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        RECT rc;
        GetClientRect(h, &rc);
        if (id == ID_CANVAS_CUT) {
            if (!W->doc.has_source()) {
                FillRect(dc, &rc, GetSysColorBrush(COLOR_WINDOW));
                SelectObject(dc, W->font);
                SetBkMode(dc, TRANSPARENT);
                RECT t = rc;
                InflateRect(&t, -S(20), -S(20));
                DrawTextW(dc, L"Logo öffnen oder eine Datei hierher ziehen (PNG, SVG, JPEG, BMP, GIF).\nBilder ohne Transparenz werden automatisch freigestellt.", -1, &t, DT_WORDBREAK | DT_CENTER | DT_VCENTER);
            } else {
                const auto& src = W->doc.source();
                const int cw = rc.right - rc.left, ch = rc.bottom - rc.top;
                W->cz = std::min(double(cw) / src.w, double(ch) / src.h);
                W->cox = int((cw - src.w * W->cz) / 2);
                W->coy = int((ch - src.h * W->cz) / 2);
                const bm98::Rgba cut = W->doc.cutout();
                paint_rgba(dc, rc, &cut, W->cz, W->cox, W->coy, &src);
            }
        } else if (id == ID_CANVAS_SPIN) {
            const bm98::Rgba* f = W->frames.empty() ? nullptr : &W->frames[size_t(W->cur_frame) % W->frames.size()];
            paint_rgba(dc, rc, f, double(rc.right - rc.left) / 56.0, 0, 0);
        } else if (id == ID_CANVAS_BIG) {
            paint_rgba(dc, rc, W->big_img.w ? &W->big_img : nullptr, double(rc.right - rc.left) / 256.0, 0, 0);
        } else {
            paint_rgba(dc, rc, W->icon_img.w ? &W->icon_img : nullptr, double(rc.right - rc.left) / 24.0, 0, 0);
        }
        EndPaint(h, &ps);
        return 0;
    }
    case WM_LBUTTONDOWN:
    case WM_MOUSEMOVE:
        if (id == ID_CANVAS_CUT && W->doc.has_source() && (m == WM_LBUTTONDOWN || (W->dragging && (wp & MK_LBUTTON)))) {
            const int x = int(std::floor((GET_X_LPARAM(lp) - W->cox) / W->cz)), y = int(std::floor((GET_Y_LPARAM(lp) - W->coy) / W->cz));
            if (m == WM_LBUTTONDOWN) {
                if (W->tool == ID_TOOL_WAND) {
                    W->doc.wand(x, y, pos(W->tol));
                } else {
                    SetCapture(h);
                    W->dragging = true;
                    W->doc.begin_stroke();
                    W->doc.brush(x, y, pos(W->brush), W->tool == ID_TOOL_ERASE);
                }
            } else {
                W->doc.brush(x, y, pos(W->brush), W->tool == ID_TOOL_ERASE);
            }
            InvalidateRect(h, nullptr, FALSE);
            W->rebuild = true;
            W->rebuild_at = GetTickCount() + 200;
        }
        return 0;
    case WM_LBUTTONUP:
        if (W->dragging) {
            W->dragging = false;
            ReleaseCapture();
        }
        return 0;
    case WM_SETCURSOR:
        if (id == ID_CANVAS_CUT && W->doc.has_source()) {
            SetCursor(LoadCursorW(nullptr, W->tool == ID_TOOL_WAND ? IDC_HAND : IDC_CROSS));
            return TRUE;
        }
        break;
    }
    return DefWindowProcW(h, m, wp, lp);
}

// ---- actions -------------------------------------------------------------------------------------------------------------------------
void load_file(const std::wstring& path) {
    bm98::Rgba img;
    std::string why;
    if (!load_logo_file(path, img, &why)) {
        MessageBoxW(W->hwnd, (L"Die Datei lässt sich nicht laden: " + widen(why)).c_str(), L"Wappen-Assistent", MB_ICONWARNING);
        return;
    }
    read_controls(false);
    W->doc.set_source(std::move(img));
    set_text(W->file, path + (W->doc.had_alpha() ? L"   (mit Transparenz)" : L"   (ohne Transparenz: automatisch freigestellt, bitte prüfen)"));
    rebuild_now();
}

void open_dialog() {
    wchar_t buf[MAX_PATH * 2] = L"";
    OPENFILENAMEW o{};
    o.lStructSize = sizeof o;
    o.hwndOwner = W->hwnd;
    o.lpstrFilter = L"Logo (PNG, SVG, JPEG, BMP, GIF)\0*.png;*.svg;*.jpg;*.jpeg;*.bmp;*.gif\0Alle Dateien\0*.*\0";
    o.lpstrFile = buf;
    o.nMaxFile = MAX_PATH * 2;
    o.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
    if (GetOpenFileNameW(&o)) load_file(buf);
}

void pick_edge_colour() {
    CHOOSECOLORW c{};
    c.lStructSize = sizeof c;
    c.hwndOwner = W->hwnd;
    const uint32_t v = W->doc.s.edge_rgb;
    c.rgbResult = RGB((v >> 16) & 255, (v >> 8) & 255, v & 255);
    c.lpCustColors = W->custom;
    c.Flags = CC_FULLOPEN | CC_RGBINIT;
    if (ChooseColorW(&c)) {
        W->doc.s.edge_rgb = uint32_t(GetRValue(c.rgbResult)) << 16 | uint32_t(GetGValue(c.rgbResult)) << 8 | GetBValue(c.rgbResult);
        rebuild_now();
    }
}

void edge_preset() {
    static const uint32_t presets[] = {0xF0F2F7, 0xD9B44A, 0xFFFFFF, 0x3C3C42, 0};
    const int i = int(SendMessageW(W->edge, CB_GETCURSEL, 0, 0));
    if (i >= 0 && i < 4) {
        W->doc.s.edge_rgb = presets[i];
        rebuild_now();
    } else if (i == 4) {
        pick_edge_colour();
    }
}

void apply() {
    if (!W->doc.has_source()) { MessageBoxW(W->hwnd, L"Bitte zuerst ein Logo öffnen.", L"Wappen-Assistent", MB_ICONINFORMATION); return; }
    const int sel = int(SendMessageW(W->target, CB_GETCURSEL, 0, 0));
    if (sel < 0 || size_t(sel) >= W->numbers.size()) { MessageBoxW(W->hwnd, L"Bitte das Wappen wählen, das ersetzt werden soll.", L"Wappen-Assistent", MB_ICONINFORMATION); return; }
    const int n = W->numbers[size_t(sel)];
    wchar_t cur[256];
    GetWindowTextW(W->target, cur, 256);
    const std::wstring q = L"Wappen " + std::wstring(cur) + L"\nwird in vier Dateien ersetzt (Wnn.ALL, nnnT.ALL, WAPICONS.ALL, WAPPEN.IMG).\nVon jeder Datei bleibt eine Sicherung (.bak). Fortfahren?";
    if (MessageBoxW(W->hwnd, q.c_str(), L"Wappen-Assistent", MB_YESNO | MB_ICONQUESTION) != IDYES) return;
    SetCursor(LoadCursorW(nullptr, IDC_WAIT));
    const auto r = W->doc.apply(W->game, n);
    std::wstring msg = widen(r.message);
    for (const auto& f : r.written) msg += L"\n  " + widen(f);
    if (!r.ok) { MessageBoxW(W->hwnd, msg.c_str(), L"Wappen-Assistent", MB_ICONERROR); return; }
    W->wrote = true;
    const auto caches = Bm98CrestDoc::caches(W->game);
    if (!caches.empty()) {
        msg += L"\n\nDas Spiel hat Zwischenspeicher angelegt, die die alten Wappen festhalten:";
        for (const auto& c : caches) msg += L"\n  " + c.filename().wstring();
        msg += L"\n\nZwischenspeicher löschen (das Spiel legt sie neu an)?";
        if (MessageBoxW(W->hwnd, msg.c_str(), L"Wappen-Assistent", MB_YESNO | MB_ICONQUESTION) == IDYES) Bm98CrestDoc::remove_caches(W->game);
    } else {
        MessageBoxW(W->hwnd, msg.c_str(), L"Wappen-Assistent", MB_ICONINFORMATION);
    }
}

LRESULT CALLBACK wiz_proc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    switch (m) {
    case WM_COMMAND: {
        const int id = LOWORD(wp);
        switch (id) {
        case ID_OPEN: open_dialog(); break;
        case ID_AUTO: W->doc.auto_tolerance = pos(W->tol); W->doc.auto_cutout(pos(W->tol)); rebuild_now(); break;
        case ID_RESET: W->doc.reset_cutout(); rebuild_now(); break;
        case ID_UNDO: W->doc.undo(); rebuild_now(); break;
        case ID_TOOL_WAND: case ID_TOOL_ERASE: case ID_TOOL_RESTORE: W->tool = id; break;
        case ID_MIRROR: read_controls(); break;
        case ID_EDGE: if (HIWORD(wp) == CBN_SELCHANGE) edge_preset(); break;
        case ID_EDGE_PICK: pick_edge_colour(); break;
        case ID_PLAY: break;
        case ID_APPLY: apply(); break;
        case ID_CLOSE: W->done = true; break;
        }
        return 0;
    }
    case WM_HSCROLL: {
        HWND src = HWND(lp);
        if (src == W->frame) {
            W->cur_frame = pos(W->frame);
            SendMessageW(W->play, BM_SETCHECK, BST_UNCHECKED, 0);
            InvalidateRect(W->spin, nullptr, FALSE);
        } else {
            read_controls();
        }
        return 0;
    }
    case WM_TIMER:
        if (W->rebuild && GetTickCount() >= W->rebuild_at && !W->dragging) rebuild_now();
        if (SendMessageW(W->play, BM_GETCHECK, 0, 0) == BST_CHECKED && !W->frames.empty()) {
            W->cur_frame = (W->cur_frame + 1) % 64;
            SendMessageW(W->frame, TBM_SETPOS, TRUE, W->cur_frame);
            InvalidateRect(W->spin, nullptr, FALSE);
        }
        return 0;
    case WM_DROPFILES: {
        wchar_t p[MAX_PATH * 2];
        if (DragQueryFileW(HDROP(wp), 0, p, MAX_PATH * 2)) load_file(p);
        DragFinish(HDROP(wp));
        return 0;
    }
    case WM_KEYDOWN:
        if (wp == 'Z' && (GetKeyState(VK_CONTROL) & 0x8000)) { W->doc.undo(); rebuild_now(); }
        return 0;
    case WM_CLOSE: W->done = true; return 0;
    case WM_CTLCOLORSTATIC: return LRESULT(GetSysColorBrush(COLOR_BTNFACE));
    }
    return DefWindowProcW(h, m, wp, lp);
}

} // namespace

bool run_crest_wizard(HWND parent, const fs::path& game, int preselect_number) {
    INITCOMMONCONTROLSEX icc{sizeof icc, ICC_BAR_CLASSES | ICC_STANDARD_CLASSES};
    InitCommonControlsEx(&icc);
    Wiz wiz;
    W = &wiz;
    wiz.game = game;
    wiz.numbers = Bm98CrestDoc::crest_numbers(game);
    // a crest number without any file yet (e.g. just assigned to a club that had no crest) is offered as target; the wizard then creates its files
    if (preselect_number >= 0 && std::find(wiz.numbers.begin(), wiz.numbers.end(), preselect_number) == wiz.numbers.end()) {
        wiz.numbers.push_back(preselect_number);
        std::sort(wiz.numbers.begin(), wiz.numbers.end());
    }
    WNDCLASSW wc{};
    wc.lpfnWndProc = wiz_proc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = GetSysColorBrush(COLOR_BTNFACE);
    wc.lpszClassName = L"EddiCrestWizard";
    RegisterClassW(&wc);
    WNDCLASSW cc{};
    cc.lpfnWndProc = canvas_proc;
    cc.hInstance = wc.hInstance;
    cc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    cc.lpszClassName = L"EddiCrestCanvas";
    RegisterClassW(&cc);
    wiz.dpi = parent ? int(GetDpiForWindow(parent)) : 96;
    if (wiz.dpi < 96) wiz.dpi = 96;
    NONCLIENTMETRICSW ncm{sizeof ncm};
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof ncm, &ncm, 0);
    ncm.lfMessageFont.lfHeight = -MulDiv(9, wiz.dpi, 72);
    wiz.font = CreateFontIndirectW(&ncm.lfMessageFont);
    RECT r{0, 0, S(1040), S(660)};
    AdjustWindowRect(&r, WS_CAPTION | WS_SYSMENU, FALSE);
    wiz.hwnd = CreateWindowExW(WS_EX_DLGMODALFRAME | WS_EX_ACCEPTFILES, L"EddiCrestWizard", L"Wappen-Assistent – drehendes Wappen aus einem Logo bauen",
                               WS_CAPTION | WS_SYSMENU | WS_VISIBLE | WS_CLIPCHILDREN, CW_USEDEFAULT, CW_USEDEFAULT, r.right - r.left, r.bottom - r.top, parent, nullptr, wc.hInstance, nullptr);
    DragAcceptFiles(wiz.hwnd, TRUE);
    // left: logo and cut-out
    make(L"BUTTON", L"Logo öffnen…", BS_PUSHBUTTON | WS_TABSTOP, ID_OPEN, 10, 10, 130, 26);
    wiz.file = label(L"", 150, 15, 880);
    wiz.cut = make(L"EddiCrestCanvas", L"", WS_BORDER, ID_CANVAS_CUT, 10, 44, 400, 400);
    make(L"BUTTON", L"Zauberstab", BS_AUTORADIOBUTTON | WS_GROUP | WS_TABSTOP, ID_TOOL_WAND, 10, 452, 110, 22);
    make(L"BUTTON", L"Radierer", BS_AUTORADIOBUTTON, ID_TOOL_ERASE, 125, 452, 100, 22);
    make(L"BUTTON", L"Zurückholen", BS_AUTORADIOBUTTON, ID_TOOL_RESTORE, 230, 452, 110, 22);
    SendMessageW(GetDlgItem(wiz.hwnd, ID_TOOL_WAND), BM_SETCHECK, BST_CHECKED, 0);
    label(L"Toleranz", 10, 482, 70);
    wiz.tol = slider(ID_TOL, 84, 478, 250, 1, 100, 28, &wiz.val_tol);
    label(L"Pinsel", 10, 512, 70);
    wiz.brush = slider(ID_BRUSH, 84, 508, 250, 1, 60, 8, &wiz.val_brush);
    make(L"BUTTON", L"Automatisch freistellen", BS_PUSHBUTTON | WS_TABSTOP, ID_AUTO, 10, 546, 160, 26);
    make(L"BUTTON", L"Zurücksetzen", BS_PUSHBUTTON | WS_TABSTOP, ID_RESET, 176, 546, 110, 26);
    make(L"BUTTON", L"Rückgängig", BS_PUSHBUTTON | WS_TABSTOP, ID_UNDO, 292, 546, 110, 26);
    make(L"STATIC", L"Zauberstab: Klick entfernt die zusammenhängende Fläche ähnlicher Farbe (z. B. weißer Hintergrund, Schatten). Radierer und Zurückholen: mit gedrückter Maustaste malen. Entfernte Teile erscheinen blass.", SS_LEFT, -1, 10, 580, 400, 60);
    // right: previews
    wiz.spin = make(L"EddiCrestCanvas", L"", WS_BORDER, ID_CANVAS_SPIN, 430, 44, 224, 224);
    wiz.big = make(L"EddiCrestCanvas", L"", WS_BORDER, ID_CANVAS_BIG, 670, 44, 128, 128);
    wiz.icon = make(L"EddiCrestCanvas", L"", WS_BORDER, ID_CANVAS_ICON, 820, 44, 72, 72);
    label(L"Drehendes Wappen (56 × 56, 4-fach)", 430, 272, 230);
    label(L"Hintergrundwappen (256 × 256)", 670, 176, 200);
    label(L"Symbol (24 × 24)", 820, 120, 150);
    wiz.play = make(L"BUTTON", L"Animation", BS_AUTOCHECKBOX | WS_TABSTOP, ID_PLAY, 670, 214, 110, 22);
    SendMessageW(wiz.play, BM_SETCHECK, BST_CHECKED, 0);
    wiz.frame = slider(ID_FRAME, 670, 238, 220, 0, 63, 0, nullptr);
    // settings
    label(L"Dicke", 430, 304, 120);
    wiz.thick = slider(ID_THICK, 560, 300, 340, 0, 14, 6, &wiz.val_thick);
    label(L"Perspektive", 430, 334, 120);
    wiz.persp = slider(ID_PERSP, 560, 330, 340, 40, 400, 100, &wiz.val_persp);
    label(L"Größe des Logos", 430, 364, 120);
    wiz.size = slider(ID_SIZE, 560, 360, 340, 30, 54, 54, &wiz.val_size);
    label(L"Glanz", 430, 394, 120);
    wiz.gloss = slider(ID_GLOSS, 560, 390, 340, 0, 100, 0, &wiz.val_gloss);
    label(L"Hintergrund abdunkeln", 430, 424, 130);
    wiz.dim = slider(ID_DIM, 560, 420, 340, 40, 100, 75, &wiz.val_dim);
    wiz.mirror = make(L"BUTTON", L"Rückseite gespiegelt (wie bei den meisten Originalen)", BS_AUTOCHECKBOX | WS_TABSTOP, ID_MIRROR, 430, 458, 330, 22);
    SendMessageW(wiz.mirror, BM_SETCHECK, BST_CHECKED, 0);
    label(L"Randfarbe", 430, 488, 80);
    wiz.edge = make(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_TABSTOP, ID_EDGE, 515, 484, 160, 200);
    for (const wchar_t* t : {L"Silber", L"Gold", L"Weiß", L"Anthrazit", L"Eigene Farbe…"}) SendMessageW(wiz.edge, CB_ADDSTRING, 0, LPARAM(t));
    SendMessageW(wiz.edge, CB_SETCURSEL, 0, 0);
    // target
    label(L"Ersetzt Wappen", 430, 528, 100);
    wiz.target = make(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, ID_TARGET, 530, 524, 480, 300);
    const auto names = Bm98CrestDoc::club_names(game);
    for (int n : wiz.numbers) {
        const auto it = names.find(n);
        const std::wstring t = std::to_wstring(n) + L"  –  " + (it == names.end() ? L"(von keinem deutschen Verein benutzt)" : widen(it->second));
        SendMessageW(wiz.target, CB_ADDSTRING, 0, LPARAM(t.c_str()));
    }
    {
        size_t sel = 0;
        for (size_t i = 0; i < wiz.numbers.size(); ++i)
            if (wiz.numbers[i] == preselect_number) sel = i;
        SendMessageW(wiz.target, CB_SETCURSEL, WPARAM(sel), 0);
    }
    make(L"STATIC", L"Geschrieben werden: WAPPEN\\Wnn.ALL (64 Drehbilder), WAPPEN\\nnnT.ALL, GRAFIK\\WAPICONS.ALL und WAPPEN\\WAPPEN.IMG. Danach das Spiel neu starten; alte Zwischenspeicher (wap_sup.bin, lomemwap.img) sollten gelöscht werden.", SS_LEFT, -1, 430, 560, 600, 40);
    make(L"BUTTON", L"Ins Spiel übernehmen", BS_DEFPUSHBUTTON | WS_TABSTOP, ID_APPLY, 430, 612, 200, 30);
    make(L"BUTTON", L"Schließen", BS_PUSHBUTTON | WS_TABSTOP, ID_CLOSE, 640, 612, 110, 30);
    read_controls(false);
    // test aid: EDDIS_WIZARD_LOGO preloads a logo (used for screenshots in automatic tests)
    wchar_t pre[MAX_PATH * 2];
    if (GetEnvironmentVariableW(L"EDDIS_WIZARD_LOGO", pre, MAX_PATH * 2)) load_file(pre);
    SetTimer(wiz.hwnd, 1, 45, nullptr);
    if (parent) EnableWindow(parent, FALSE);
    RECT pr{};
    if (parent) {
        GetWindowRect(parent, &pr);
        RECT wr;
        GetWindowRect(wiz.hwnd, &wr);
        SetWindowPos(wiz.hwnd, nullptr, std::max<LONG>(0, pr.left + ((pr.right - pr.left) - (wr.right - wr.left)) / 2), std::max<LONG>(0, pr.top + 20), 0, 0, SWP_NOSIZE | SWP_NOZORDER);
    }
    MSG msg;
    while (!wiz.done && GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (!IsDialogMessageW(wiz.hwnd, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    if (parent) EnableWindow(parent, TRUE);
    KillTimer(wiz.hwnd, 1);
    DestroyWindow(wiz.hwnd);
    if (parent) SetForegroundWindow(parent);
    DeleteObject(wiz.font);
    const bool wrote = wiz.wrote;
    W = nullptr;
    return wrote;
}

// ---- crest picker: choose the crest number of a club -----------------------------------------------------------------------------------
namespace {

struct Pick {
    HWND hwnd{}, combo{}, edit{};
    HFONT font{};
    std::vector<int> numbers;
    int result = -1;
    bool done = false;
};
Pick* P = nullptr;
enum { PK_COMBO = 7301, PK_EDIT, PK_OK, PK_CANCEL };

LRESULT CALLBACK pick_proc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    switch (m) {
    case WM_COMMAND:
        if (LOWORD(wp) == PK_OK) {
            wchar_t b[32] = {};
            GetWindowTextW(P->edit, b, 31);
            if (b[0]) {   // a typed number wins over the list
                wchar_t* end = nullptr;
                const long v = std::wcstol(b, &end, 10);
                if (*end || v < 0 || v > 511) {
                    MessageBoxW(h, L"Die Nummer muss eine ganze Zahl von 0 bis 511 sein.", L"Wappen zuweisen", MB_ICONINFORMATION);
                    return 0;
                }
                P->result = int(v);
            } else {
                const LRESULT s = SendMessageW(P->combo, CB_GETCURSEL, 0, 0);
                if (s < 0) return 0;
                P->result = P->numbers[size_t(s)];
            }
            P->done = true;
        } else if (LOWORD(wp) == PK_CANCEL) {
            P->done = true;
        }
        return 0;
    case WM_CLOSE: P->done = true; return 0;
    }
    return DefWindowProcW(h, m, wp, lp);
}

} // namespace

int pick_crest_number(HWND parent, const fs::path& game, const std::string& club_name, int current) {
    Pick pk;
    P = &pk;
    pk.numbers = Bm98CrestDoc::crest_numbers(game);
    const auto names = Bm98CrestDoc::club_names(game);
    WNDCLASSW wc{};
    wc.lpfnWndProc = pick_proc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = GetSysColorBrush(COLOR_BTNFACE);
    wc.lpszClassName = L"EddiCrestPick";
    RegisterClassW(&wc);
    int dpi = parent ? int(GetDpiForWindow(parent)) : 96;
    if (dpi < 96) dpi = 96;
    auto sc = [&](int v) { return MulDiv(v, dpi, 96); };
    NONCLIENTMETRICSW ncm{sizeof ncm};
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof ncm, &ncm, 0);
    ncm.lfMessageFont.lfHeight = -MulDiv(9, dpi, 72);
    pk.font = CreateFontIndirectW(&ncm.lfMessageFont);
    RECT r{0, 0, sc(560), sc(190)};
    AdjustWindowRect(&r, WS_CAPTION | WS_SYSMENU, FALSE);
    pk.hwnd = CreateWindowExW(WS_EX_DLGMODALFRAME, L"EddiCrestPick", L"Wappen zuweisen", WS_CAPTION | WS_SYSMENU | WS_VISIBLE | WS_CLIPCHILDREN, CW_USEDEFAULT, CW_USEDEFAULT,
                              r.right - r.left, r.bottom - r.top, parent, nullptr, wc.hInstance, nullptr);
    auto mk = [&](const wchar_t* cls, const std::wstring& text, DWORD style, int id, int x, int y, int w, int h) {
        HWND c = CreateWindowExW(0, cls, text.c_str(), WS_CHILD | WS_VISIBLE | style, sc(x), sc(y), sc(w), sc(h), pk.hwnd, HMENU(INT_PTR(id)), wc.hInstance, nullptr);
        SendMessageW(c, WM_SETFONT, WPARAM(pk.font), TRUE);
        return c;
    };
    mk(L"STATIC", L"Verein: " + widen(club_name) + L"\nWelches Wappen soll dieser Verein im Spiel zeigen?", SS_LEFT, -1, 12, 10, 536, 36);
    pk.combo = mk(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, PK_COMBO, 12, 52, 536, 300);
    size_t sel = 0;
    for (size_t i = 0; i < pk.numbers.size(); ++i) {
        const int n = pk.numbers[i];
        const auto it = names.find(n);
        const std::wstring t = std::to_wstring(n) + L"  –  " + (it == names.end() ? L"(von keinem Verein benutzt)" : widen(it->second));
        SendMessageW(pk.combo, CB_ADDSTRING, 0, LPARAM(t.c_str()));
        if (n == current) sel = i;
    }
    SendMessageW(pk.combo, CB_SETCURSEL, WPARAM(sel), 0);
    mk(L"STATIC", L"oder neue Wappennummer (0–511, danach im Wappen-Assistenten ein Logo dafür bauen):", SS_LEFT, -1, 12, 88, 536, 18);
    pk.edit = mk(L"EDIT", L"", WS_BORDER | ES_NUMBER | WS_TABSTOP, PK_EDIT, 12, 110, 90, 22);
    mk(L"BUTTON", L"Zuweisen", BS_DEFPUSHBUTTON | WS_TABSTOP, PK_OK, 330, 146, 105, 28);
    mk(L"BUTTON", L"Abbrechen", BS_PUSHBUTTON | WS_TABSTOP, PK_CANCEL, 443, 146, 105, 28);
    if (parent) {
        EnableWindow(parent, FALSE);
        RECT pr, wr;
        GetWindowRect(parent, &pr);
        GetWindowRect(pk.hwnd, &wr);
        SetWindowPos(pk.hwnd, nullptr, std::max<LONG>(0, pr.left + ((pr.right - pr.left) - (wr.right - wr.left)) / 2), std::max<LONG>(0, pr.top + 80), 0, 0, SWP_NOSIZE | SWP_NOZORDER);
    }
    MSG msg;
    while (!pk.done && GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (!IsDialogMessageW(pk.hwnd, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    if (parent) EnableWindow(parent, TRUE);
    DestroyWindow(pk.hwnd);
    if (parent) SetForegroundWindow(parent);
    DeleteObject(pk.font);
    P = nullptr;
    return pk.result;
}

} // namespace eddi::ui
