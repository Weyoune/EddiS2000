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

enum { ID_CANVAS = 3400, ID_PAL, ID_EXPORT, ID_IMPORT, ID_UNDO, ID_REDO, ID_INFO };

constexpr int kZoom = 5, kPalCell = 9;

std::wstring widen(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
    std::wstring w(size_t(n), 0);
    MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), n);
    return w;
}

struct State {
    CrestHost host;
    std::unique_ptr<BmhCrestDoc> doc;
    HWND canvas{}, pal{}, exp{}, imp{}, undo{}, redo{}, info{};
    int club = -1;
    int color = 1;
    bool drawing = false;
    int lx = 0, ly = 0;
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
BmhDbDoc* db() { return S.host.db ? S.host.db() : nullptr; }

HWND make(const wchar_t* cls, const wchar_t* text, DWORD style, int id) {
    HWND h = CreateWindowExW(0, cls, text, WS_CHILD | style, 0, 0, 10, 10, S.host.main, HMENU(INT_PTR(id)), S.host.inst, nullptr);
    SendMessageW(h, WM_SETFONT, WPARAM(S.host.font), TRUE);
    return h;
}

int cell_of_club() {
    BmhDbDoc* d = db();
    return d && S.club >= 0 ? d->club_badge(size_t(S.club)) : -1;
}

void ensure_background() {
    if (S.bg_ready || !db()) return;
    std::vector<int> cells = db()->badge_cells();
    cells.resize(std::min<size_t>(cells.size(), 90));  // the first 90 clubs are the German league clubs
    S.doc->compute_background(cells);
    S.bg_ready = true;
}

void refresh() {
    if (!S.initialised) return;
    EnableWindow(S.undo, S.doc->can_undo());
    EnableWindow(S.redo, S.doc->can_redo());
    for (HWND h : {S.exp, S.imp}) EnableWindow(h, S.club >= 0);
    InvalidateRect(S.canvas, nullptr, FALSE);
    InvalidateRect(S.pal, nullptr, FALSE);
    std::wstring t = L"Kein Verein gewählt";
    if (S.club >= 0) {
        int cell = cell_of_club();
        std::vector<int> all = db()->badge_cells();
        int users = int(std::count(all.begin(), all.end(), cell));
        t = L"Wappen Nr. " + std::to_wstring(cell) + L"  (W\\" + std::to_wstring(cell >> 3) + L".VGA)";
        if (!S.doc->exists(cell)) t += L"  - noch keine Datei, wird beim ersten Zeichnen angelegt";
        else if (users > 1) t += L"  - " + std::to_wstring(users) + L" Vereine teilen es, die erste Änderung legt eine eigene Kopie an";
    }
    SetWindowTextW(S.info, t.c_str());
}

// Gives the selected club its own crest cell when several clubs share one or the cell has no file yet; false on failure
bool ensure_own_crest() {
    BmhDbDoc* d = db();
    if (!d || S.club < 0) return false;
    int cell = cell_of_club();
    std::vector<int> cells = d->badge_cells();
    int users = int(std::count(cells.begin(), cells.end(), cell));
    if (users <= 1) return true;
    int free_cell = S.doc->find_free_cell(cells);
    if (free_cell < 0) {
        say("Kein freier Wappenplatz mehr (höchstens 512 Wappen)");
        return false;
    }
    S.doc->copy(cell, free_cell);
    d->set_club_badge(size_t(S.club), free_cell);
    say("Eigenes Wappen angelegt (Nr. " + std::to_string(free_cell) + ")");
    if (S.host.club_changed) S.host.club_changed();
    return true;
}

LRESULT CALLBACK pal_proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        for (int i = 0; i < 256; ++i) {
            RECT r{(i % 16) * kPalCell, (i / 16) * kPalCell, (i % 16 + 1) * kPalCell, (i / 16 + 1) * kPalCell};
            auto c = S.doc->color8(i);
            HBRUSH b = CreateSolidBrush(RGB(c[0], c[1], c[2]));
            FillRect(dc, &r, b);
            DeleteObject(b);
            if (i == S.color) {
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
            S.color = y * 16 + x;
            InvalidateRect(h, nullptr, FALSE);
        }
        return 0;
    }
    case WM_ERASEBKGND: return 1;
    }
    return DefWindowProcW(h, m, w, l);
}

void paint_canvas(HWND h) {
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(h, &ps);
    int W = 38 * kZoom;
    std::vector<uint32_t> px(size_t(W) * size_t(W), 0xFF404048);
    int cell = cell_of_club();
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

void draw_line(int cell, int x0, int y0, int x1, int y1) {
    int dx = std::abs(x1 - x0), dy = -std::abs(y1 - y0), sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1, err = dx + dy;
    for (;;) {
        S.doc->put(cell, x0, y0, uint8_t(S.color));
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

LRESULT CALLBACK canvas_proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_PAINT: paint_canvas(h); return 0;
    case WM_ERASEBKGND: return 1;
    case WM_GETDLGCODE: return DLGC_WANTCHARS;
    case WM_KEYDOWN:
        if ((GetKeyState(VK_CONTROL) & 0x8000) && w == 'Z') {
            S.doc->undo();
            refresh();
            changed();
        } else if ((GetKeyState(VK_CONTROL) & 0x8000) && w == 'Y') {
            S.doc->redo();
            refresh();
            changed();
        }
        return 0;
    case WM_LBUTTONDOWN:
    case WM_RBUTTONDOWN: {
        if (S.club < 0) return 0;
        SetFocus(h);
        int x = GET_X_LPARAM(l) / kZoom, y = GET_Y_LPARAM(l) / kZoom;
        if (x < 0 || y < 0 || x >= 38 || y >= 38) return 0;
        if (m == WM_RBUTTONDOWN) {  // pick the colour under the cursor
            S.color = S.doc->crest(cell_of_club()).at(x, y);
            InvalidateRect(S.pal, nullptr, FALSE);
            return 0;
        }
        if (!ensure_own_crest()) return 0;
        int cell = cell_of_club();
        S.doc->begin_stroke(cell);
        if (w & MK_CONTROL) {
            S.doc->flood(cell, x, y, uint8_t(S.color));
        } else {
            S.drawing = true;
            S.lx = x;
            S.ly = y;
            SetCapture(h);
            S.doc->put(cell, x, y, uint8_t(S.color));
        }
        refresh();
        changed();
        return 0;
    }
    case WM_MOUSEMOVE:
        if (S.drawing && (w & MK_LBUTTON)) {
            int x = std::clamp(GET_X_LPARAM(l) / kZoom, 0, 37), y = std::clamp(GET_Y_LPARAM(l) / kZoom, 0, 37);
            if (x != S.lx || y != S.ly) {
                draw_line(cell_of_club(), S.lx, S.ly, x, y);
                S.lx = x;
                S.ly = y;
                InvalidateRect(h, nullptr, FALSE);
            }
        }
        return 0;
    case WM_LBUTTONUP:
        if (S.drawing) {
            S.drawing = false;
            ReleaseCapture();
            refresh();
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
    S.canvas = make(L"EddiCrest", L"", WS_BORDER | WS_TABSTOP, ID_CANVAS);
    S.pal = make(L"EddiCrestPal", L"", WS_BORDER, ID_PAL);
    S.exp = make(L"BUTTON", L"Wappen als PNG speichern…", BS_PUSHBUTTON | WS_TABSTOP, ID_EXPORT);
    S.imp = make(L"BUTTON", L"Wappen aus PNG ersetzen…", BS_PUSHBUTTON | WS_TABSTOP, ID_IMPORT);
    S.undo = make(L"BUTTON", L"Rückgängig", BS_PUSHBUTTON | WS_TABSTOP, ID_UNDO);
    S.redo = make(L"BUTTON", L"Wiederholen", BS_PUSHBUTTON | WS_TABSTOP, ID_REDO);
    S.info = make(L"STATIC", L"", SS_LEFT, ID_INFO);
    S.initialised = true;
    refresh();
}

void crest_show(bool on) {
    for (HWND h : {S.canvas, S.pal, S.exp, S.imp, S.undo, S.redo, S.info}) ShowWindow(h, on ? SW_SHOW : SW_HIDE);
}

void crest_layout(int x, int y) {
    int cw = 38 * kZoom + 2, pw = 16 * kPalCell + 2;
    MoveWindow(S.canvas, x, y, cw, cw, TRUE);
    MoveWindow(S.pal, x + cw + 14, y, pw, pw, TRUE);
    int bx = x + cw + 14 + pw + 14;
    MoveWindow(S.exp, bx, y, 210, 26, TRUE);
    MoveWindow(S.imp, bx, y + 32, 210, 26, TRUE);
    MoveWindow(S.undo, bx, y + 64, 100, 26, TRUE);
    MoveWindow(S.redo, bx + 106, y + 64, 100, 26, TRUE);
    MoveWindow(S.info, x, y + cw + 6, 520, 20, TRUE);
}

void crest_select(int club) {
    if (!S.initialised) return;
    S.club = club;
    S.doc->load_colors();
    ensure_background();
    refresh();
}

bool crest_command(int id, int code) {
    (void)code;
    if (id < kCrestIdFirst || id > kCrestIdLast) return false;
    if (id == ID_UNDO) {
        S.doc->undo();
        refresh();
        changed();
    } else if (id == ID_REDO) {
        S.doc->redo();
        refresh();
        changed();
    } else if (id == ID_EXPORT && S.club >= 0) {
        std::wstring name = L"wappen_" + std::to_wstring(cell_of_club()) + L".png";
        std::wstring p = file_dialog(true, L"PNG-Bild (*.png)\0*.png\0", L"png", name);
        if (!p.empty()) say(export_png(p, S.doc->export_bgra(cell_of_club())) ? "Wappen gespeichert" : "Das Wappen konnte nicht gespeichert werden");
    } else if (id == ID_IMPORT && S.club >= 0) {
        std::wstring p = file_dialog(false, L"Bilder (*.png;*.bmp;*.gif;*.jpg)\0*.png;*.bmp;*.gif;*.jpg;*.jpeg\0", L"png", L"");
        if (p.empty()) return true;
        std::vector<uint8_t> px;
        int w = 0, h = 0;
        if (!load_image(p, px, w, h)) {
            say("Die Bilddatei konnte nicht gelesen werden");
            return true;
        }
        if (!ensure_own_crest()) return true;
        bool ok = S.doc->import_bgra(cell_of_club(), px.data(), w, h);
        say(ok ? "Wappen ersetzt (auf 38 x 38 verkleinert, Hintergrund und Farben der Palette angepasst)" : S.doc->status());
        refresh();
        changed();
    }
    return true;
}

bool crest_dirty() { return S.initialised && S.doc->dirty(); }

bool crest_save(std::string& message) {
    if (!crest_dirty()) return true;
    bool ok = S.doc->save();
    message += S.doc->status() + "  ";
    refresh();
    return ok;
}

void crest_revert() {
    if (!S.initialised) return;
    S.doc->revert();
    S.bg_ready = false;
    ensure_background();
    refresh();
}

} // namespace eddi::ui
