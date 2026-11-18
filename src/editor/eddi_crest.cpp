// SPDX-License-Identifier: GPL-3.0-only
#define NOMINMAX
#include "editor/eddi_crest.hpp"

#include <commdlg.h>
#include <wincodec.h>
#include <windowsx.h>
#include <wrl/client.h>

#include <algorithm>
#include <memory>
#include <vector>

#include "editor/bmh_crest_doc.hpp"

#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "comdlg32.lib")

namespace fs = std::filesystem;
using Microsoft::WRL::ComPtr;

namespace eddi::ui {
namespace {

// control ids of panel p: kCrestIdFirst + p * 20 + offset
enum { O_CANVAS = 0, O_PAL, O_EXPORT, O_IMPORT, O_UNDO, O_REDO, O_INFO, O_NUM, O_ASSIGN, O_NUMLABEL };
constexpr int kZoom = 5, kPalCell = 9, kMaxPanels = 2;

std::wstring widen(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
    std::wstring w(size_t(n), 0);
    MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), n);
    return w;
}

struct Panel {
    CrestSource src;
    HWND canvas{}, pal{}, exp{}, imp{}, undo{}, redo{}, info{}, num{}, assign{}, numlabel{};
    int club = -1, color = 1;
    bool drawing = false;
    int lx = 0, ly = 0;
};

struct State {
    CrestHost host;
    std::unique_ptr<BmhCrestDoc> doc;  // shared by all panels
    Panel panels[kMaxPanels];
    int count = 0;
    bool bg_ready = false;
    bool initialised = false;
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

int id_of(int panel, int offset) { return kCrestIdFirst + panel * 20 + offset; }

Panel& panel_of_window(HWND h) { return S.panels[size_t(GetWindowLongPtrW(h, GWLP_USERDATA)) % kMaxPanels]; }
int panel_index_of(HWND h) { return int(GetWindowLongPtrW(h, GWLP_USERDATA)); }

bool has_data(const Panel& p) { return p.src.available && p.src.available(); }

int cell_of(const Panel& p) { return has_data(p) && p.club >= 0 ? p.src.badge(p.club) : -1; }

void ensure_background(Panel& p) {
    if (S.bg_ready || !has_data(p)) return;
    std::vector<int> cells = p.src.all_cells();
    cells.resize(std::min<size_t>(cells.size(), 90));  // the first 90 clubs are the German league clubs
    S.doc->compute_background(cells);
    S.bg_ready = true;
}

void refresh_panel(Panel& p) {
    EnableWindow(p.undo, S.doc->can_undo());
    EnableWindow(p.redo, S.doc->can_redo());
    bool ok = has_data(p) && p.club >= 0;
    for (HWND h : {p.exp, p.imp, p.num, p.assign}) EnableWindow(h, ok);
    InvalidateRect(p.canvas, nullptr, FALSE);
    InvalidateRect(p.pal, nullptr, FALSE);
    std::wstring t = has_data(p) ? L"Kein Verein gewählt" : L"Kein Savegame geöffnet (Datei › Savegame öffnen)";
    if (ok) {
        int cell = cell_of(p);
        std::vector<int> all = p.src.all_cells();
        int users = int(std::count(all.begin(), all.end(), cell));
        t = L"Wappen Nr. " + std::to_wstring(cell) + L"  (W\\" + std::to_wstring(cell >> 3) + L".VGA)";
        if (!S.doc->exists(cell)) t += L"  - noch keine Datei, wird beim ersten Zeichnen angelegt";
        else if (users > 1) t += L"  - " + std::to_wstring(users) + L" Vereine teilen es, die erste Änderung legt eine eigene Kopie an";
        SetWindowTextW(p.num, std::to_wstring(cell).c_str());
    } else {
        SetWindowTextW(p.num, L"");
    }
    SetWindowTextW(p.info, t.c_str());
}

void refresh_all() {
    for (int i = 0; i < S.count; ++i) refresh_panel(S.panels[i]);
}

// Gives the selected club its own crest cell when several clubs share one; false on failure
bool ensure_own_crest(Panel& p) {
    if (!has_data(p) || p.club < 0) return false;
    int cell = cell_of(p);
    std::vector<int> cells = p.src.all_cells();
    int users = int(std::count(cells.begin(), cells.end(), cell));
    if (users <= 1) return true;
    int free_cell = S.doc->find_free_cell(cells);
    if (free_cell < 0) {
        say("Kein freier Wappenplatz mehr (höchstens 512 Wappen)");
        return false;
    }
    S.doc->copy(cell, free_cell);
    p.src.set_badge(p.club, free_cell);
    say("Eigenes Wappen angelegt (Nr. " + std::to_string(free_cell) + ")");
    if (p.src.list_changed) p.src.list_changed();
    return true;
}

LRESULT CALLBACK pal_proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_PAINT: {
        Panel& p = panel_of_window(h);
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        for (int i = 0; i < 256; ++i) {
            RECT r{(i % 16) * kPalCell, (i / 16) * kPalCell, (i % 16 + 1) * kPalCell, (i / 16 + 1) * kPalCell};
            auto c = S.doc->color8(i);
            HBRUSH b = CreateSolidBrush(RGB(c[0], c[1], c[2]));
            FillRect(dc, &r, b);
            DeleteObject(b);
            if (i == p.color) {
                HPEN pen = CreatePen(PS_SOLID, 2, RGB(255, 0, 255));
                HGDIOBJ op = SelectObject(dc, pen), ob = SelectObject(dc, GetStockObject(NULL_BRUSH));
                Rectangle(dc, r.left + 1, r.top + 1, r.right, r.bottom);
                SelectObject(dc, ob);
                SelectObject(dc, op);
                DeleteObject(pen);
            }
        }
        EndPaint(h, &ps);
        return 0;
    }
    case WM_LBUTTONDOWN: {
        int x = GET_X_LPARAM(l) / kPalCell, y = GET_Y_LPARAM(l) / kPalCell;
        if (x >= 0 && x < 16 && y >= 0 && y < 16) {
            panel_of_window(h).color = y * 16 + x;
            InvalidateRect(h, nullptr, FALSE);
        }
        return 0;
    }
    case WM_ERASEBKGND: return 1;
    }
    return DefWindowProcW(h, m, w, l);
}

void paint_canvas(HWND h) {
    Panel& p = panel_of_window(h);
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(h, &ps);
    int W = 38 * kZoom;
    std::vector<uint32_t> px(size_t(W) * size_t(W), 0xFF404048);
    int cell = cell_of(p);
    if (cell >= 0) {
        bmh::Image img = S.doc->crest(cell);
        for (int y = 0; y < W; ++y)
            for (int x = 0; x < W; ++x) {
                auto c = S.doc->color8(img.at(x / kZoom, y / kZoom));
                px[size_t(y) * size_t(W) + size_t(x)] = 0xFF000000u | uint32_t(c[0]) << 16 | uint32_t(c[1]) << 8 | c[2];
            }
    }
    BITMAPINFO bi{};
    bi.bmiHeader = {sizeof(BITMAPINFOHEADER), W, -W, 1, 32, BI_RGB};
    StretchDIBits(dc, 0, 0, W, W, 0, 0, W, W, px.data(), &bi, DIB_RGB_COLORS, SRCCOPY);
    EndPaint(h, &ps);
}

void draw_line(Panel& p, int cell, int x0, int y0, int x1, int y1) {
    int dx = std::abs(x1 - x0), dy = -std::abs(y1 - y0), sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1, err = dx + dy;
    for (;;) {
        S.doc->put(cell, x0, y0, uint8_t(p.color));
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

LRESULT CALLBACK canvas_proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    Panel& p = panel_of_window(h);
    switch (m) {
    case WM_PAINT: paint_canvas(h); return 0;
    case WM_ERASEBKGND: return 1;
    case WM_GETDLGCODE: return DLGC_WANTCHARS;
    case WM_KEYDOWN:
        if ((GetKeyState(VK_CONTROL) & 0x8000) && (w == 'Z' || w == 'Y')) {
            if (w == 'Z') S.doc->undo();
            else S.doc->redo();
            refresh_all();
            changed();
        }
        return 0;
    case WM_LBUTTONDOWN:
    case WM_RBUTTONDOWN: {
        if (!has_data(p) || p.club < 0) return 0;
        SetFocus(h);
        int x = GET_X_LPARAM(l) / kZoom, y = GET_Y_LPARAM(l) / kZoom;
        if (x < 0 || y < 0 || x >= 38 || y >= 38) return 0;
        if (m == WM_RBUTTONDOWN) {  // pick the colour under the cursor
            p.color = S.doc->crest(cell_of(p)).at(x, y);
            InvalidateRect(p.pal, nullptr, FALSE);
            return 0;
        }
        if (!ensure_own_crest(p)) return 0;
        int cell = cell_of(p);
        S.doc->begin_stroke(cell);
        if (w & MK_CONTROL) {
            S.doc->flood(cell, x, y, uint8_t(p.color));
        } else {
            p.drawing = true;
            p.lx = x;
            p.ly = y;
            SetCapture(h);
            S.doc->put(cell, x, y, uint8_t(p.color));
        }
        refresh_all();
        changed();
        return 0;
    }
    case WM_MOUSEMOVE:
        if (p.drawing && (w & MK_LBUTTON)) {
            int x = std::clamp(GET_X_LPARAM(l) / kZoom, 0, 37), y = std::clamp(GET_Y_LPARAM(l) / kZoom, 0, 37);
            if (x != p.lx || y != p.ly) {
                draw_line(p, cell_of(p), p.lx, p.ly, x, y);
                p.lx = x;
                p.ly = y;
                InvalidateRect(h, nullptr, FALSE);
            }
        }
        return 0;
    case WM_LBUTTONUP:
        if (p.drawing) {
            p.drawing = false;
            ReleaseCapture();
            refresh_all();
            changed();
        }
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

std::wstring file_dialog(bool save, const wchar_t* filter, const wchar_t* defext, const std::wstring& name) {
    wchar_t file[MAX_PATH];
    wcsncpy_s(file, name.c_str(), _TRUNCATE);
    OPENFILENAMEW o{sizeof o};
    o.hwndOwner = S.host.main;
    o.lpstrFilter = filter;
    o.lpstrFile = file;
    o.nMaxFile = MAX_PATH;
    o.lpstrDefExt = defext;
    o.Flags = OFN_NOCHANGEDIR | (save ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST);
    return (save ? GetSaveFileNameW(&o) : GetOpenFileNameW(&o)) ? std::wstring(file) : std::wstring();
}

bool export_png(const std::wstring& path, const std::vector<uint8_t>& bgra) {
    ComPtr<IWICImagingFactory> f;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f)))) return false;
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapEncoder> enc;
    ComPtr<IWICBitmapFrameEncode> frame;
    if (FAILED(f->CreateStream(&stream)) || FAILED(stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE))) return false;
    if (FAILED(f->CreateEncoder(GUID_ContainerFormatPng, nullptr, &enc)) || FAILED(enc->Initialize(stream.Get(), WICBitmapEncoderNoCache))) return false;
    if (FAILED(enc->CreateNewFrame(&frame, nullptr)) || FAILED(frame->Initialize(nullptr)) || FAILED(frame->SetSize(38, 38))) return false;
    WICPixelFormatGUID fmt = GUID_WICPixelFormat32bppBGRA;
    if (FAILED(frame->SetPixelFormat(&fmt)) || FAILED(frame->WritePixels(38, 38 * 4, UINT(bgra.size()), const_cast<uint8_t*>(bgra.data())))) return false;
    return SUCCEEDED(frame->Commit()) && SUCCEEDED(enc->Commit());
}

bool load_image(const std::wstring& path, std::vector<uint8_t>& out, int& w, int& h) {
    ComPtr<IWICImagingFactory> f;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f)))) return false;
    ComPtr<IWICBitmapDecoder> dec;
    if (FAILED(f->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &dec))) return false;
    ComPtr<IWICBitmapFrameDecode> frame;
    ComPtr<IWICFormatConverter> conv;
    if (FAILED(dec->GetFrame(0, &frame)) || FAILED(f->CreateFormatConverter(&conv)) ||
        FAILED(conv->Initialize(frame.Get(), GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom)))
        return false;
    UINT uw = 0, uh = 0;
    conv->GetSize(&uw, &uh);
    if (uw == 0 || uh == 0 || uw > 4096 || uh > 4096) return false;
    out.resize(size_t(uw) * uh * 4);
    if (FAILED(conv->CopyPixels(nullptr, uw * 4, UINT(out.size()), out.data()))) return false;
    w = int(uw);
    h = int(uh);
    return true;
}

} // namespace

void crest_init(const CrestHost& host) {
    S.host = host;
    S.doc = std::make_unique<BmhCrestDoc>(host.folder);
    WNDCLASSEXW wc{sizeof wc};
    wc.hInstance = host.inst;
    wc.hCursor = LoadCursor(nullptr, IDC_CROSS);
    wc.lpfnWndProc = canvas_proc;
    wc.lpszClassName = L"EddiCrest";
    RegisterClassExW(&wc);
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.lpfnWndProc = pal_proc;
    wc.lpszClassName = L"EddiCrestPal";
    RegisterClassExW(&wc);
    S.initialised = true;
}

int crest_add_panel(const CrestSource& source) {
    if (!S.initialised || S.count >= kMaxPanels) return -1;
    int i = S.count++;
    Panel& p = S.panels[i];
    p.src = source;
    p.canvas = make(L"EddiCrest", L"", WS_BORDER | WS_TABSTOP, id_of(i, O_CANVAS));
    p.pal = make(L"EddiCrestPal", L"", WS_BORDER, id_of(i, O_PAL));
    SetWindowLongPtrW(p.canvas, GWLP_USERDATA, i);
    SetWindowLongPtrW(p.pal, GWLP_USERDATA, i);
    p.exp = make(L"BUTTON", L"Wappen als PNG speichern…", BS_PUSHBUTTON | WS_TABSTOP, id_of(i, O_EXPORT));
    p.imp = make(L"BUTTON", L"Wappen aus PNG ersetzen…", BS_PUSHBUTTON | WS_TABSTOP, id_of(i, O_IMPORT));
    p.undo = make(L"BUTTON", L"Rückgängig", BS_PUSHBUTTON | WS_TABSTOP, id_of(i, O_UNDO));
    p.redo = make(L"BUTTON", L"Wiederholen", BS_PUSHBUTTON | WS_TABSTOP, id_of(i, O_REDO));
    p.info = make(L"STATIC", L"", SS_LEFT, id_of(i, O_INFO));
    p.numlabel = make(L"STATIC", L"Wappen-Nr.", SS_LEFT, id_of(i, O_NUMLABEL));
    p.num = make(L"EDIT", L"", WS_BORDER | ES_NUMBER | WS_TABSTOP, id_of(i, O_NUM));
    p.assign = make(L"BUTTON", L"Zuweisen", BS_PUSHBUTTON | WS_TABSTOP, id_of(i, O_ASSIGN));
    refresh_panel(p);
    return i;
}

void crest_show(int panel, bool on) {
    if (panel < 0 || panel >= S.count) return;
    Panel& p = S.panels[panel];
    for (HWND h : {p.canvas, p.pal, p.exp, p.imp, p.undo, p.redo, p.info, p.num, p.assign, p.numlabel}) ShowWindow(h, on ? SW_SHOW : SW_HIDE);
}

void crest_layout(int panel, int x, int y) {
    if (panel < 0 || panel >= S.count) return;
    Panel& p = S.panels[panel];
    int cw = 38 * kZoom + 2, pw = 16 * kPalCell + 2;
    MoveWindow(p.canvas, x, y, cw, cw, TRUE);
    MoveWindow(p.pal, x + cw + 14, y, pw, pw, TRUE);
    int bx = x + cw + 14 + pw + 14;
    MoveWindow(p.exp, bx, y, 210, 26, TRUE);
    MoveWindow(p.imp, bx, y + 32, 210, 26, TRUE);
    MoveWindow(p.undo, bx, y + 64, 100, 26, TRUE);
    MoveWindow(p.redo, bx + 106, y + 64, 100, 26, TRUE);
    MoveWindow(p.numlabel, bx, y + 103, 80, 18, TRUE);
    MoveWindow(p.num, bx + 84, y + 100, 50, 22, TRUE);
    MoveWindow(p.assign, bx + 140, y + 98, 70, 26, TRUE);
    MoveWindow(p.info, x, y + cw + 6, 560, 20, TRUE);
}

void crest_select(int panel, int club) {
    if (!S.initialised || panel < 0 || panel >= S.count) return;
    Panel& p = S.panels[panel];
    p.club = club;
    S.doc->load_colors();
    ensure_background(p);
    refresh_panel(p);
}

void crest_refresh_all() {
    if (!S.initialised) return;
    S.bg_ready = false;
    for (int i = 0; i < S.count; ++i) ensure_background(S.panels[i]);
    refresh_all();
}

bool crest_command(int id, int code) {
    (void)code;
    if (id < kCrestIdFirst || id > kCrestIdLast || !S.initialised) return false;
    int panel = (id - kCrestIdFirst) / 20, off = (id - kCrestIdFirst) % 20;
    if (panel >= S.count) return false;
    Panel& p = S.panels[panel];
    bool ok = has_data(p) && p.club >= 0;
    if (off == O_UNDO) {
        S.doc->undo();
        refresh_all();
        changed();
    } else if (off == O_REDO) {
        S.doc->redo();
        refresh_all();
        changed();
    } else if (off == O_EXPORT && ok) {
        std::wstring name = L"wappen_" + std::to_wstring(cell_of(p)) + L".png";
        std::wstring path = file_dialog(true, L"PNG-Bild (*.png)\0*.png\0", L"png", name);
        if (!path.empty()) say(export_png(path, S.doc->export_bgra(cell_of(p))) ? "Wappen gespeichert" : "Das Wappen konnte nicht gespeichert werden");
    } else if (off == O_IMPORT && ok) {
        std::wstring path = file_dialog(false, L"Bilder (*.png;*.bmp;*.gif;*.jpg)\0*.png;*.bmp;*.gif;*.jpg;*.jpeg\0", L"png", L"");
        if (path.empty()) return true;
        std::vector<uint8_t> px;
        int w = 0, h = 0;
        if (!load_image(path, px, w, h)) {
            say("Die Bilddatei konnte nicht gelesen werden");
            return true;
        }
        if (!ensure_own_crest(p)) return true;
        bool done = S.doc->import_bgra(cell_of(p), px.data(), w, h);
        say(done ? "Wappen ersetzt (auf 38 x 38 verkleinert, Hintergrund und Farben der Palette angepasst)" : S.doc->status());
        refresh_all();
        changed();
    } else if (off == O_ASSIGN && ok) {
        wchar_t b[16];
        GetWindowTextW(p.num, b, 16);
        int cell = _wtoi(b);
        if (cell < 0 || cell >= kCrestMax) {
            say("Wappennummer: 0 bis 511");
            return true;
        }
        if (p.src.set_badge(p.club, cell)) say("Wappen Nr. " + std::to_string(cell) + " zugewiesen");
        if (p.src.list_changed) p.src.list_changed();
        refresh_all();
        changed();
    }
    return true;
}

bool crest_dirty() { return S.initialised && S.doc->dirty(); }

bool crest_save(std::string& message) {
    if (!crest_dirty()) return true;
    bool ok = S.doc->save();
    message += S.doc->status() + "  ";
    refresh_all();
    return ok;
}

void crest_revert() {
    if (!S.initialised) return;
    S.doc->revert();
    crest_refresh_all();
}

} // namespace eddi::ui
