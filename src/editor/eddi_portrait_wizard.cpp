// SPDX-License-Identifier: GPL-3.0-only
#define NOMINMAX
#include "editor/eddi_portrait_wizard.hpp"

#include <commctrl.h>
#include <commdlg.h>
#include <shellapi.h>
#include <windowsx.h>

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "editor/svg_util.hpp"

namespace eddi::ui {
namespace {

enum Id {
    ID_OPEN = 7201, ID_RESETCROP, ID_BG, ID_MIRROR, ID_DITHER, ID_BRIGHT, ID_CONTRAST, ID_SAT, ID_ZOOM, ID_APPLY, ID_CLOSE,
    ID_C_PHOTO = 7250, ID_C_NEW, ID_C_OLD, ID_C_SLOTS
};

struct Wiz {
    HWND hwnd{}, photo{}, nw{}, old{}, slots{};
    HWND bright{}, contrast{}, sat{}, zoom{}, mirror{}, dither{}, file{}, info{};
    HWND val_bright{}, val_contrast{}, val_sat{}, val_zoom{};
    HFONT font{};
    int dpi = 96;
    std::unique_ptr<PortraitTarget> target;
    bm98::Rgba img;                 // the photo
    PortraitParams params;
    bm98::Rgba result;              // the new portrait
    int slot = 0;
    bool has_photo = false, wrote = false, done = false, dragging = false;
    double pz = 1;                  // photo canvas: zoom and offset
    int pox = 0, poy = 0;
    double drag_dx = 0, drag_dy = 0;
    COLORREF custom[16]{};
    int thumb_cols = 6, thumb_w = 92, thumb_h = 112;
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

HWND label(const wchar_t* t, int x, int y, int w, int h = 18) { return make(L"STATIC", t, SS_LEFT, -1, x, y, w, h); }

HWND slider(int id, int x, int y, int w, int lo, int hi, int pos, HWND* value) {
    HWND t = make(TRACKBAR_CLASSW, L"", TBS_HORZ | TBS_NOTICKS | WS_TABSTOP, id, x, y, w, 26);
    SendMessageW(t, TBM_SETRANGE, TRUE, MAKELPARAM(lo, hi));
    SendMessageW(t, TBM_SETPOS, TRUE, pos);
    if (value) *value = make(L"STATIC", L"", SS_LEFT, -1, x + w + 6, y + 4, 50, 18);
    return t;
}

int pos(HWND t) { return int(SendMessageW(t, TBM_GETPOS, 0, 0)); }

const PortraitSlot& cur() { return W->target->slots()[size_t(W->slot)]; }

void repaint_all() {
    for (HWND h : {W->photo, W->nw, W->old, W->slots}) InvalidateRect(h, nullptr, FALSE);
}

// size of the photo cut-out limits: from 8 pixels to twice the photo
double max_width() { return std::max(16.0, double(std::max(W->img.w, W->img.h)) * 2); }

void sync_zoom_slider() {
    // slider 0..100 -> width from max (0) to small (100), logarithmic
    const double lo = 8, hi = max_width();
    const double t = std::log(hi / std::clamp(W->params.width, lo, hi)) / std::log(hi / lo);
    SendMessageW(W->zoom, TBM_SETPOS, TRUE, int(std::lround(t * 100)));
}

void rerender() {
    if (!W->has_photo) return;
    const PortraitSlot& s = cur();
    W->result = render_portrait(W->img, s.w, s.h, W->params, W->target->palette(s.sheet), W->target->truecolor());
    repaint_all();
}

void read_controls() {
    W->params.brightness = pos(W->bright);
    W->params.contrast = pos(W->contrast);
    W->params.saturation = pos(W->sat);
    W->params.mirror = SendMessageW(W->mirror, BM_GETCHECK, 0, 0) == BST_CHECKED;
    W->params.dither = SendMessageW(W->dither, BM_GETCHECK, 0, 0) == BST_CHECKED;
    SetWindowTextW(W->val_bright, std::to_wstring(W->params.brightness).c_str());
    SetWindowTextW(W->val_contrast, std::to_wstring(W->params.contrast).c_str());
    SetWindowTextW(W->val_sat, (std::to_wstring(W->params.saturation) + L" %").c_str());
    const double lo = 8, hi = max_width();
    const double t = pos(W->zoom) / 100.0;
    if (W->has_photo && GetFocus() == W->zoom) W->params.width = hi * std::pow(lo / hi, t);
    SetWindowTextW(W->val_zoom, W->has_photo ? (std::to_wstring(int(W->params.width)) + L" px").c_str() : L"");
    rerender();
}

void paint_dib(HDC dc, const RECT& rc, const std::vector<uint32_t>& buf) {
    const int w = rc.right - rc.left, h = rc.bottom - rc.top;
    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof bi.bmiHeader;
    bi.bmiHeader.biWidth = w;
    bi.bmiHeader.biHeight = -h;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    SetDIBitsToDevice(dc, rc.left, rc.top, UINT(w), UINT(h), 0, 0, 0, UINT(h), buf.data(), &bi, DIB_RGB_COLORS);
}

// draws an opaque or transparent BGRA picture, scaled to fit into a box, nearest neighbour, into a buffer area
void blit_scaled(std::vector<uint32_t>& buf, int bw, int bh, const bm98::Rgba& im, int ox, int oy, double zoom, uint32_t checker_a = 0xC8C8C8, uint32_t checker_b = 0xA0A0A0) {
    const int dw = int(im.w * zoom), dh = int(im.h * zoom);
    for (int y = std::max(0, oy); y < std::min(bh, oy + dh); ++y)
        for (int x = std::max(0, ox); x < std::min(bw, ox + dw); ++x) {
            const int sx = std::min(im.w - 1, int((x - ox) / zoom)), sy = std::min(im.h - 1, int((y - oy) / zoom));
            const uint8_t* p = im.at(sx, sy);
            const uint32_t chk = (((x / 8) + (y / 8)) & 1) ? checker_a : checker_b;
            const int a = p[3];
            buf[size_t(y) * size_t(bw) + size_t(x)] = uint32_t(((p[2] * a + ((chk >> 16) & 255) * (255 - a)) / 255) << 16 | ((p[1] * a + ((chk >> 8) & 255) * (255 - a)) / 255) << 8 | ((p[0] * a + (chk & 255) * (255 - a)) / 255));
        }
}

void paint_photo(HDC dc, const RECT& rc) {
    const int w = rc.right - rc.left, h = rc.bottom - rc.top;
    std::vector<uint32_t> buf(size_t(w) * size_t(h), 0xF0F0F0);
    if (W->has_photo) {
        W->pz = std::min(double(w) / W->img.w, double(h) / W->img.h);
        W->pox = int((w - W->img.w * W->pz) / 2);
        W->poy = int((h - W->img.h * W->pz) / 2);
        blit_scaled(buf, w, h, W->img, W->pox, W->poy, W->pz);
        // darken outside the cut-out, frame it
        const PortraitSlot& s = cur();
        const double bw = W->params.width, bh = bw * s.h / s.w;
        const int x0 = int(W->pox + (W->params.cx - bw / 2) * W->pz), y0 = int(W->poy + (W->params.cy - bh / 2) * W->pz);
        const int x1 = int(W->pox + (W->params.cx + bw / 2) * W->pz), y1 = int(W->poy + (W->params.cy + bh / 2) * W->pz);
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                uint32_t& c = buf[size_t(y) * size_t(w) + size_t(x)];
                const bool inside = x >= x0 && x < x1 && y >= y0 && y < y1;
                if (!inside) c = ((c >> 1) & 0x7F7F7F) + 0x101010;
                else if (x == x0 || x == x1 - 1 || y == y0 || y == y1 - 1) c = 0xFFFFFF;
            }
    } else {
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) buf[size_t(y) * size_t(w) + size_t(x)] = (((x / 8) + (y / 8)) & 1) ? 0xE8E8E8 : 0xD8D8D8;
    }
    paint_dib(dc, rc, buf);
    if (!W->has_photo) {
        SelectObject(dc, W->font);
        SetBkMode(dc, TRANSPARENT);
        RECT t = rc;
        InflateRect(&t, -S(20), -S(20));
        DrawTextW(dc, L"Foto öffnen oder eine Datei hierher ziehen (PNG, JPEG, SVG, BMP, GIF).\n\nDen Ausschnitt mit der Maus verschieben, mit dem Mausrad oder dem Regler die Größe ändern.", -1, &t, DT_WORDBREAK | DT_CENTER | DT_VCENTER);
    }
}

void paint_tile(HDC dc, const RECT& rc, const bm98::Rgba* im) {
    const int w = rc.right - rc.left, h = rc.bottom - rc.top;
    std::vector<uint32_t> buf(size_t(w) * size_t(h), 0xF0F0F0);
    if (im && im->w > 0) {
        const double z = std::min(double(w) / im->w, double(h) / im->h);
        const double zi = z >= 1 ? std::floor(z) : z;   // integer zoom where possible (crisp pixels)
        blit_scaled(buf, w, h, *im, int((w - im->w * zi) / 2), int((h - im->h * zi) / 2), zi);
    }
    paint_dib(dc, rc, buf);
}

void slot_geometry() {
    RECT rc;
    GetClientRect(W->slots, &rc);
    W->thumb_cols = std::max(1, int(rc.right / S(92)));
}

void paint_slots(HDC dc, const RECT& rc) {
    const int w = rc.right - rc.left, h = rc.bottom - rc.top;
    std::vector<uint32_t> buf(size_t(w) * size_t(h), 0xF0F0F0);
    slot_geometry();
    const int cw = S(92), ch = S(112), box = S(84);
    const auto& slots = W->target->slots();
    for (size_t i = 0; i < slots.size(); ++i) {
        const int col = int(i) % W->thumb_cols, row = int(i) / W->thumb_cols;
        const bm98::Rgba t = W->target->tile(i);
        const double z = std::min(double(box) / t.w, double(box) / t.h);
        const double zi = z >= 1 ? std::floor(z) : z;
        const int ox = col * cw + int((cw - t.w * zi) / 2), oy = row * ch + S(4);
        blit_scaled(buf, w, h, t, ox, oy, zi);
        if (int(i) == W->slot) {   // frame of the chosen slot
            const int x0 = col * cw + 2, y0 = row * ch + 1, x1 = col * cw + cw - 2, y1 = row * ch + S(4) + box + 3;
            for (int x = x0; x < x1 && x < w; ++x)
                for (int d = 0; d < 2; ++d) {
                    if (y0 + d < h) buf[size_t(y0 + d) * size_t(w) + size_t(x)] = 0x0078D7;
                    if (y1 - d < h) buf[size_t(y1 - d) * size_t(w) + size_t(x)] = 0x0078D7;
                }
            for (int y = y0; y < y1 && y < h; ++y)
                for (int d = 0; d < 2; ++d) {
                    buf[size_t(y) * size_t(w) + size_t(x0 + d)] = 0x0078D7;
                    if (x1 - d < w) buf[size_t(y) * size_t(w) + size_t(x1 - d)] = 0x0078D7;
                }
        }
    }
    paint_dib(dc, rc, buf);
    SelectObject(dc, W->font);
    SetBkMode(dc, TRANSPARENT);
    for (size_t i = 0; i < slots.size(); ++i) {
        const int col = int(i) % W->thumb_cols, row = int(i) / W->thumb_cols;
        RECT t{col * cw, row * ch + S(4) + box + S(4), col * cw + cw, row * ch + ch};
        std::string lab = slots[i].label;
        const size_t br = lab.find(" (");
        if (br != std::string::npos) lab.resize(br);
        DrawTextW(dc, widen(lab).c_str(), -1, &t, DT_CENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    }
}

LRESULT CALLBACK canvas_proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    const int id = GetDlgCtrlID(h);
    switch (m) {
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        RECT rc;
        GetClientRect(h, &rc);
        if (id == ID_C_PHOTO) paint_photo(dc, rc);
        else if (id == ID_C_NEW) paint_tile(dc, rc, W->has_photo ? &W->result : nullptr);
        else if (id == ID_C_OLD) { const bm98::Rgba t = W->target->tile(size_t(W->slot)); paint_tile(dc, rc, &t); }
        else paint_slots(dc, rc);
        EndPaint(h, &ps);
        return 0;
    }
    case WM_LBUTTONDOWN:
        if (id == ID_C_PHOTO && W->has_photo) {
            const double px = (GET_X_LPARAM(l) - W->pox) / W->pz, py = (GET_Y_LPARAM(l) - W->poy) / W->pz;
            W->dragging = true;
            W->drag_dx = W->params.cx - px;
            W->drag_dy = W->params.cy - py;
            SetCapture(h);
        } else if (id == ID_C_SLOTS) {
            const int col = GET_X_LPARAM(l) / S(92), row = GET_Y_LPARAM(l) / S(112);
            const int i = row * W->thumb_cols + col;
            if (col < W->thumb_cols && i >= 0 && size_t(i) < W->target->slots().size()) {
                W->slot = i;
                rerender();   // the aspect ratio can differ between slots (BM97/98): the width stays, the height follows
                repaint_all();
            }
        }
        return 0;
    case WM_MOUSEMOVE:
        if (W->dragging && (w & MK_LBUTTON)) {
            const double px = (GET_X_LPARAM(l) - W->pox) / W->pz, py = (GET_Y_LPARAM(l) - W->poy) / W->pz;
            W->params.cx = std::clamp(px + W->drag_dx, 0.0, double(W->img.w));
            W->params.cy = std::clamp(py + W->drag_dy, 0.0, double(W->img.h));
            rerender();
        }
        return 0;
    case WM_LBUTTONUP:
        if (W->dragging) {
            W->dragging = false;
            ReleaseCapture();
        }
        return 0;
    case WM_MOUSEWHEEL:
        if (id == ID_C_PHOTO && W->has_photo) {
            const double f = GET_WHEEL_DELTA_WPARAM(w) > 0 ? 0.92 : 1.0 / 0.92;
            W->params.width = std::clamp(W->params.width * f, 8.0, max_width());
            sync_zoom_slider();
            SetWindowTextW(W->val_zoom, (std::to_wstring(int(W->params.width)) + L" px").c_str());
            rerender();
        }
        return 0;
    case WM_SETCURSOR:
        if (id == ID_C_PHOTO && W->has_photo) { SetCursor(LoadCursorW(nullptr, IDC_SIZEALL)); return TRUE; }
        if (id == ID_C_SLOTS) { SetCursor(LoadCursorW(nullptr, IDC_HAND)); return TRUE; }
        break;
    }
    return DefWindowProcW(h, m, w, l);
}

void load_photo(const std::wstring& path) {
    bm98::Rgba img;
    std::string why;
    if (!load_logo_file(path, img, &why)) {
        MessageBoxW(W->hwnd, (L"Die Datei lässt sich nicht laden: " + widen(why)).c_str(), L"Porträt-Assistent", MB_ICONWARNING);
        return;
    }
    W->img = std::move(img);
    W->has_photo = true;
    const PortraitSlot& s = cur();
    W->params = default_crop(W->img, s.w, s.h);
    W->params.brightness = pos(W->bright);
    W->params.contrast = pos(W->contrast);
    W->params.saturation = pos(W->sat);
    W->params.mirror = SendMessageW(W->mirror, BM_GETCHECK, 0, 0) == BST_CHECKED;
    W->params.dither = SendMessageW(W->dither, BM_GETCHECK, 0, 0) == BST_CHECKED;
    SetWindowTextW(W->file, path.c_str());
    sync_zoom_slider();
    SetWindowTextW(W->val_zoom, (std::to_wstring(int(W->params.width)) + L" px").c_str());
    rerender();
}

void open_dialog() {
    wchar_t buf[MAX_PATH * 2] = L"";
    OPENFILENAMEW o{};
    o.lStructSize = sizeof o;
    o.hwndOwner = W->hwnd;
    o.lpstrFilter = L"Foto (PNG, JPEG, SVG, BMP, GIF)\0*.png;*.jpg;*.jpeg;*.svg;*.bmp;*.gif\0Alle Dateien\0*.*\0";
    o.lpstrFile = buf;
    o.nMaxFile = MAX_PATH * 2;
    o.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
    if (GetOpenFileNameW(&o)) load_photo(buf);
}

void pick_background() {
    CHOOSECOLORW c{};
    c.lStructSize = sizeof c;
    c.hwndOwner = W->hwnd;
    const uint32_t v = W->params.background;
    c.rgbResult = RGB((v >> 16) & 255, (v >> 8) & 255, v & 255);
    c.lpCustColors = W->custom;
    c.Flags = CC_FULLOPEN | CC_RGBINIT;
    if (ChooseColorW(&c)) {
        W->params.background = uint32_t(GetRValue(c.rgbResult)) << 16 | uint32_t(GetGValue(c.rgbResult)) << 8 | GetBValue(c.rgbResult);
        rerender();
    }
}

void apply() {
    if (!W->has_photo) { MessageBoxW(W->hwnd, L"Bitte zuerst ein Foto öffnen.", L"Porträt-Assistent", MB_ICONINFORMATION); return; }
    const std::wstring q = L"Das Porträt \"" + widen(cur().label) + L"\" von " + widen(W->target->title()) + L" wird ersetzt.\nVon jeder geänderten Datei bleibt eine Sicherung (.bak). Fortfahren?";
    if (MessageBoxW(W->hwnd, q.c_str(), L"Porträt-Assistent", MB_YESNO | MB_ICONQUESTION) != IDYES) return;
    std::string msg;
    if (!W->target->put(size_t(W->slot), W->result)) {
        MessageBoxW(W->hwnd, L"Das Bild lässt sich nicht einsetzen.", L"Porträt-Assistent", MB_ICONERROR);
        return;
    }
    if (!W->target->save(msg)) {
        MessageBoxW(W->hwnd, (L"Speichern fehlgeschlagen: " + widen(msg)).c_str(), L"Porträt-Assistent", MB_ICONERROR);
        return;
    }
    W->wrote = true;
    SetWindowTextW(W->info, (L"Gespeichert: " + widen(msg) + L". Das Spiel danach neu starten.").c_str());
    repaint_all();
}

LRESULT CALLBACK wiz_proc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    switch (m) {
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case ID_OPEN: open_dialog(); break;
        case ID_RESETCROP:
            if (W->has_photo) {
                const PortraitSlot& s = cur();
                const PortraitParams d = default_crop(W->img, s.w, s.h);
                W->params.cx = d.cx, W->params.cy = d.cy, W->params.width = d.width;
                sync_zoom_slider();
                SetWindowTextW(W->val_zoom, (std::to_wstring(int(W->params.width)) + L" px").c_str());
                rerender();
            }
            break;
        case ID_BG: pick_background(); break;
        case ID_MIRROR: case ID_DITHER: read_controls(); break;
        case ID_APPLY: apply(); break;
        case ID_CLOSE: W->done = true; break;
        }
        return 0;
    case WM_HSCROLL: {
        if (HWND(lp) == W->zoom) SetFocus(W->zoom);
        read_controls();
        return 0;
    }
    case WM_DROPFILES: {
        wchar_t p[MAX_PATH * 2];
        if (DragQueryFileW(HDROP(wp), 0, p, MAX_PATH * 2)) load_photo(p);
        DragFinish(HDROP(wp));
        return 0;
    }
    case WM_CLOSE: W->done = true; return 0;
    case WM_CTLCOLORSTATIC: return LRESULT(GetSysColorBrush(COLOR_BTNFACE));
    }
    return DefWindowProcW(h, m, wp, lp);
}

} // namespace

bool run_portrait_wizard(HWND parent, std::unique_ptr<PortraitTarget> target, int preselect) {
    if (!target || target->slots().empty()) return false;
    INITCOMMONCONTROLSEX icc{sizeof icc, ICC_BAR_CLASSES | ICC_STANDARD_CLASSES};
    InitCommonControlsEx(&icc);
    Wiz wiz;
    W = &wiz;
    wiz.target = std::move(target);
    wiz.slot = preselect >= 0 && size_t(preselect) < wiz.target->slots().size() ? preselect : 0;
    HINSTANCE inst = GetModuleHandleW(nullptr);
    WNDCLASSW wc{};
    wc.lpfnWndProc = wiz_proc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = GetSysColorBrush(COLOR_BTNFACE);
    wc.lpszClassName = L"EddiPortraitWizard";
    RegisterClassW(&wc);
    WNDCLASSW cc{};
    cc.lpfnWndProc = canvas_proc;
    cc.hInstance = inst;
    cc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    cc.lpszClassName = L"EddiPortraitCanvas";
    RegisterClassW(&cc);
    wiz.dpi = parent ? int(GetDpiForWindow(parent)) : 96;
    if (wiz.dpi < 96) wiz.dpi = 96;
    NONCLIENTMETRICSW ncm{sizeof ncm};
    SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof ncm, &ncm, 0);
    ncm.lfMessageFont.lfHeight = -MulDiv(9, wiz.dpi, 72);
    wiz.font = CreateFontIndirectW(&ncm.lfMessageFont);
    RECT r{0, 0, S(1060), S(700)};
    AdjustWindowRect(&r, WS_CAPTION | WS_SYSMENU, FALSE);
    const std::wstring title = L"Porträt-Assistent – " + widen(wiz.target->title());
    wiz.hwnd = CreateWindowExW(WS_EX_DLGMODALFRAME | WS_EX_ACCEPTFILES, L"EddiPortraitWizard", title.c_str(), WS_CAPTION | WS_SYSMENU | WS_VISIBLE | WS_CLIPCHILDREN,
                               CW_USEDEFAULT, CW_USEDEFAULT, r.right - r.left, r.bottom - r.top, parent, nullptr, inst, nullptr);
    DragAcceptFiles(wiz.hwnd, TRUE);
    make(L"BUTTON", L"Foto öffnen…", BS_PUSHBUTTON | WS_TABSTOP, ID_OPEN, 10, 10, 130, 26);
    wiz.file = label(L"", 150, 15, 890);
    wiz.photo = make(L"EddiPortraitCanvas", L"", WS_BORDER, ID_C_PHOTO, 10, 44, 430, 430);
    label(L"Ausschnitt (Größe)", 10, 484, 120);
    wiz.zoom = slider(ID_ZOOM, 130, 480, 270, 0, 100, 50, &wiz.val_zoom);
    label(L"Helligkeit", 10, 514, 120);
    wiz.bright = slider(ID_BRIGHT, 130, 510, 270, -100, 100, 0, &wiz.val_bright);
    label(L"Kontrast", 10, 544, 120);
    wiz.contrast = slider(ID_CONTRAST, 130, 540, 270, -100, 100, 0, &wiz.val_contrast);
    label(L"Sättigung", 10, 574, 120);
    wiz.sat = slider(ID_SAT, 130, 570, 270, 0, 200, 100, &wiz.val_sat);
    wiz.mirror = make(L"BUTTON", L"Spiegeln", BS_AUTOCHECKBOX | WS_TABSTOP, ID_MIRROR, 10, 608, 90, 22);
    wiz.dither = make(L"BUTTON", L"Rasterung (Dithering)", BS_AUTOCHECKBOX | WS_TABSTOP, ID_DITHER, 110, 608, 170, 22);
    make(L"BUTTON", L"Hintergrund…", BS_PUSHBUTTON | WS_TABSTOP, ID_BG, 290, 604, 110, 26);
    make(L"BUTTON", L"Ausschnitt zurücksetzen", BS_PUSHBUTTON | WS_TABSTOP, ID_RESETCROP, 10, 638, 200, 26);
    // right: previews and the slots
    const auto& s0 = wiz.target->slots()[0];
    const int ps = std::max(1, std::min(6, 200 / std::max(s0.w, s0.h)));
    const int pw = s0.w * ps, ph = s0.h * ps;
    label(L"Neu (Spielfarben)", 460, 44, 120);
    wiz.nw = make(L"EddiPortraitCanvas", L"", WS_BORDER, ID_C_NEW, 460, 64, std::max(pw, 100), std::max(ph, 100));
    label(L"Bisher", 460 + std::max(pw, 100) + 30, 44, 100);
    wiz.old = make(L"EddiPortraitCanvas", L"", WS_BORDER, ID_C_OLD, 460 + std::max(pw, 100) + 30, 64, std::max(pw, 100), std::max(ph, 100));
    const int sy = 64 + std::max(ph, 100) + 34;
    label(L"Ziel: ein Bild wählen, das ersetzt wird", 460, sy - 20, 400);
    wiz.slots = make(L"EddiPortraitCanvas", L"", WS_BORDER, ID_C_SLOTS, 460, sy, 580, 700 - sy - 90);
    wiz.info = make(L"STATIC", L"Das Spiel zeigt das Bild mit seinen eigenen Farben: die Vorschau \"Neu\" ist genau das Ergebnis. Bei wenigen Farben (BMP: 31) hilft Rasterung oder mehr Kontrast.", SS_LEFT, -1, 460, 700 - 80, 580, 36);
    make(L"BUTTON", L"Ins Spiel übernehmen", BS_DEFPUSHBUTTON | WS_TABSTOP, ID_APPLY, 460, 700 - 38, 200, 30);
    make(L"BUTTON", L"Schließen", BS_PUSHBUTTON | WS_TABSTOP, ID_CLOSE, 670, 700 - 38, 110, 30);
    read_controls();
    wchar_t pre[MAX_PATH * 2];   // test aid: EDDIS_PORTRAIT_PHOTO preloads a photo (used for screenshots in automatic tests)
    if (GetEnvironmentVariableW(L"EDDIS_PORTRAIT_PHOTO", pre, MAX_PATH * 2)) load_photo(pre);
    if (parent) {
        EnableWindow(parent, FALSE);
        RECT pr, wr;
        GetWindowRect(parent, &pr);
        GetWindowRect(wiz.hwnd, &wr);
        SetWindowPos(wiz.hwnd, nullptr, std::max<LONG>(0, pr.left + ((pr.right - pr.left) - (wr.right - wr.left)) / 2), std::max<LONG>(0, pr.top + 10), 0, 0, SWP_NOSIZE | SWP_NOZORDER);
    }
    MSG msg;
    while (!wiz.done && GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (!IsDialogMessageW(wiz.hwnd, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    if (parent) EnableWindow(parent, TRUE);
    DestroyWindow(wiz.hwnd);
    if (parent) SetForegroundWindow(parent);
    DeleteObject(wiz.font);
    const bool wrote = wiz.wrote;
    W = nullptr;
    return wrote;
}

} // namespace eddi::ui
