// SPDX-License-Identifier: GPL-3.0-only
// Win32 pages of the BMH asset editors (see eddi_assets.hpp). Documents: bmh_assets.hpp.
#define NOMINMAX
#include "editor/eddi_assets.hpp"

#include <commdlg.h>
#include <mmsystem.h>
#include <wincodec.h>
#include <windowsx.h>
#include <wrl/client.h>

#include <algorithm>
#include <memory>
#include <vector>

#include "editor/bmh_assets.hpp"

#pragma comment(lib, "winmm.lib")
#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "comdlg32.lib")

namespace fs = std::filesystem;
using Microsoft::WRL::ComPtr;

namespace eddi::ui {
namespace {

enum {
    ID_I_LIST = 3000, ID_I_CANVAS, ID_I_GRID, ID_I_TOOL0 /* 6 radios */, ID_I_UNDO = ID_I_TOOL0 + 6, ID_I_REDO, ID_I_ZOOM, ID_I_PALSRC,
    ID_I_EXPORT, ID_I_IMPORT, ID_I_INFO,
    ID_P_GRID = 3050, ID_P_R, ID_P_G, ID_P_B, ID_P_APPLY, ID_P_INFO,
    ID_S_LIST = 3070, ID_S_PLAY, ID_S_EXPORT, ID_S_IMPORT, ID_S_INFO,
};
enum Tool { PENCIL, LINE, RECTANGLE, FILLED, FILL, PICK };

std::wstring widen(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
    std::wstring w(size_t(n), 0);
    MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), n);
    return w;
}

struct State {
    AssetHost host;
    std::unique_ptr<BmhPaletteDoc> pal;
    std::unique_ptr<BmhImageDoc> img;
    std::unique_ptr<BmhSoundDoc> snd;
    // images page
    HWND i_list{}, i_canvas{}, i_grid{}, i_tool[6]{}, i_undo{}, i_redo{}, i_zoom{}, i_palsrc{}, i_export{}, i_import{}, i_info{};
    int tool = PENCIL, zoom = 3, color = 1, ox = 0, oy = 0;
    // palette page
    HWND p_grid{}, p_r{}, p_g{}, p_b{}, p_apply{}, p_info{}, p_labels[3]{};
    int p_sel = 0;
    // sounds page
    HWND s_list{}, s_play{}, s_export{}, s_import{}, s_info{};
    std::vector<SoundEntry> sounds;
    std::vector<uint8_t> playing;
    std::wstring buf;
    int list_sel = -1, sound_sel = -1;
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

HWND make_list(int id, std::initializer_list<std::pair<const wchar_t*, int>> cols) {
    HWND lv = make(WC_LISTVIEWW, L"", LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS | LVS_OWNERDATA | WS_BORDER | WS_TABSTOP, id);
    ListView_SetExtendedListViewStyle(lv, LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES | LVS_EX_DOUBLEBUFFER);
    int i = 0;
    for (auto& [t, w] : cols) {
        LVCOLUMNW c{};
        c.mask = LVCF_TEXT | LVCF_WIDTH;
        c.pszText = const_cast<wchar_t*>(t);
        c.cx = w;
        ListView_InsertColumn(lv, i++, &c);
    }
    return lv;
}

std::wstring get_text(HWND e) {
    int n = GetWindowTextLengthW(e);
    std::wstring s(size_t(n) + 1, 0);
    GetWindowTextW(e, s.data(), n + 1);
    s.resize(size_t(n));
    return s;
}
int get_int(HWND e) { return _wtoi(get_text(e).c_str()); }

// ---- Colour grid (16 x 16 cells) --------------------------------------------------------------------

constexpr int kCell = 14;

COLORREF grid_color(HWND h, int i) {
    if (h == S.i_grid) {
        auto c = S.img->palette8()[size_t(i)];
        return RGB(c[0], c[1], c[2]);
    }
    auto c = S.pal->colors().rgb8(i);
    return RGB(c[0], c[1], c[2]);
}

int& grid_sel(HWND h) { return h == S.i_grid ? S.color : S.p_sel; }

LRESULT CALLBACK grid_proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    RECT crc;
    GetClientRect(h, &crc);
    int cell = std::max(4, int(crc.right) / 16);
    switch (m) {
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        for (int i = 0; i < 256; ++i) {
            RECT r{(i % 16) * cell, (i / 16) * cell, (i % 16 + 1) * cell, (i / 16 + 1) * cell};
            HBRUSH b = CreateSolidBrush(grid_color(h, i));
            FillRect(dc, &r, b);
            DeleteObject(b);
            if (i == grid_sel(h)) {
                HPEN pen = CreatePen(PS_SOLID, 2, RGB(255, 0, 255));
                HGDIOBJ old = SelectObject(dc, pen);
                SelectObject(dc, GetStockObject(NULL_BRUSH));
                Rectangle(dc, r.left + 1, r.top + 1, r.right, r.bottom);
                SelectObject(dc, old);
                DeleteObject(pen);
            }
        }
        EndPaint(h, &ps);
        return 0;
    }
    case WM_LBUTTONDOWN: {
        int x = GET_X_LPARAM(l) / cell, y = GET_Y_LPARAM(l) / cell;
        if (x >= 0 && x < 16 && y >= 0 && y < 16) {
            grid_sel(h) = y * 16 + x;
            InvalidateRect(h, nullptr, FALSE);
            SendMessageW(GetParent(h), WM_COMMAND, MAKEWPARAM(GetDlgCtrlID(h), 0x1234), LPARAM(h));
        }
        return 0;
    }
    case WM_ERASEBKGND: return 1;
    }
    return DefWindowProcW(h, m, w, l);
}

// ---- Canvas ------------------------------------------------------------------------------------------

struct Drag {
    bool active = false;
    int x0 = 0, y0 = 0, lx = 0, ly = 0;
} drag;

void canvas_to_image(int cx, int cy, int& ix, int& iy) {
    ix = (cx + S.ox) / S.zoom;
    iy = (cy + S.oy) / S.zoom;
    if (cx + S.ox < 0) ix = -1;
    if (cy + S.oy < 0) iy = -1;
}

void update_scroll() {
    if (!S.i_canvas) return;
    RECT rc;
    GetClientRect(S.i_canvas, &rc);
    int cw = S.img->is_open() ? S.img->image().width * S.zoom : 0, ch = S.img->is_open() ? S.img->image().height * S.zoom : 0;
    SCROLLINFO si{sizeof si, SIF_RANGE | SIF_PAGE | SIF_POS};
    si.nMin = 0;
    si.nMax = std::max(0, cw - 1);
    si.nPage = UINT(rc.right);
    S.ox = std::clamp(S.ox, 0, std::max(0, cw - int(rc.right)));
    si.nPos = S.ox;
    SetScrollInfo(S.i_canvas, SB_HORZ, &si, TRUE);
    si.nMax = std::max(0, ch - 1);
    si.nPage = UINT(rc.bottom);
    S.oy = std::clamp(S.oy, 0, std::max(0, ch - int(rc.bottom)));
    si.nPos = S.oy;
    SetScrollInfo(S.i_canvas, SB_VERT, &si, TRUE);
}

void refresh_image_ui() {
    update_scroll();
    InvalidateRect(S.i_canvas, nullptr, FALSE);
    InvalidateRect(S.i_grid, nullptr, FALSE);
    EnableWindow(S.i_undo, S.img->can_undo());
    EnableWindow(S.i_redo, S.img->can_redo());
    std::wstring t = S.img->is_open() ? widen(S.img->current() + "   " + std::to_string(S.img->image().width) + " x " + std::to_string(S.img->image().height) +
                                              (S.img->uses_embedded_palette() ? "   eigene Palette" : "   Standard-Palette M3PC.COL"))
                                      : L"Links ein Bild wählen";
    SetWindowTextW(S.i_info, t.c_str());
}

void paint_canvas(HWND h) {
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(h, &ps);
    RECT rc;
    GetClientRect(h, &rc);
    int W = rc.right, H = rc.bottom;
    if (W > 0 && H > 0) {
        std::vector<uint32_t> px(size_t(W) * size_t(H), 0x00404048);
        if (S.img->is_open()) {
            const auto& pal = S.img->palette8();
            const bmh::Image& im = S.img->image();
            for (int y = 0; y < H; ++y) {
                int iy = (y + S.oy) / S.zoom;
                if (iy >= im.height) break;
                for (int x = 0; x < W; ++x) {
                    int ix = (x + S.ox) / S.zoom;
                    if (ix >= im.width) break;
                    auto c = pal[im.at(ix, iy)];
                    px[size_t(y) * size_t(W) + size_t(x)] = uint32_t(c[0]) << 16 | uint32_t(c[1]) << 8 | c[2];
                }
            }
        }
        BITMAPINFO bi{};
        bi.bmiHeader = {sizeof(BITMAPINFOHEADER), W, -H, 1, 32, BI_RGB};
        StretchDIBits(dc, 0, 0, W, H, 0, 0, W, H, px.data(), &bi, DIB_RGB_COLORS, SRCCOPY);
    }
    EndPaint(h, &ps);
}

void apply_tool_at(int ix, int iy, bool right) {
    if (!S.img->is_open()) return;
    if (right || S.tool == PICK) {
        if (ix >= 0 && iy >= 0 && ix < S.img->image().width && iy < S.img->image().height) {
            S.color = S.img->image().at(ix, iy);
            InvalidateRect(S.i_grid, nullptr, FALSE);
        }
        return;
    }
    uint8_t c = uint8_t(S.color);
    switch (S.tool) {
    case PENCIL:
        if (drag.active) S.img->line(drag.lx, drag.ly, ix, iy, c);
        else S.img->put(ix, iy, c);
        break;
    case FILL:
        S.img->begin_stroke();
        S.img->flood(ix, iy, c);
        break;
    default: break;
    }
}

LRESULT CALLBACK canvas_proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_PAINT: paint_canvas(h); return 0;
    case WM_ERASEBKGND: return 1;
    case WM_SIZE: update_scroll(); return 0;
    case WM_HSCROLL:
    case WM_VSCROLL: {
        SCROLLINFO si{sizeof si, SIF_ALL};
        int bar = m == WM_HSCROLL ? SB_HORZ : SB_VERT;
        GetScrollInfo(h, bar, &si);
        int pos = si.nPos;
        switch (LOWORD(w)) {
        case SB_LINELEFT: pos -= 32; break;
        case SB_LINERIGHT: pos += 32; break;
        case SB_PAGELEFT: pos -= int(si.nPage); break;
        case SB_PAGERIGHT: pos += int(si.nPage); break;
        case SB_THUMBTRACK: pos = si.nTrackPos; break;
        }
        (bar == SB_HORZ ? S.ox : S.oy) = std::max(0, pos);
        update_scroll();
        InvalidateRect(h, nullptr, FALSE);
        return 0;
    }
    case WM_MOUSEWHEEL: {
        S.oy -= GET_WHEEL_DELTA_WPARAM(w) / 2;
        update_scroll();
        InvalidateRect(h, nullptr, FALSE);
        return 0;
    }
    case WM_LBUTTONDOWN:
    case WM_RBUTTONDOWN: {
        if (!S.img->is_open()) return 0;
        SetFocus(h);
        int ix, iy;
        canvas_to_image(GET_X_LPARAM(l), GET_Y_LPARAM(l), ix, iy);
        bool right = m == WM_RBUTTONDOWN;
        if (right || S.tool == PICK) {
            apply_tool_at(ix, iy, true);
            return 0;
        }
        SetCapture(h);
        if (S.tool == PENCIL) S.img->begin_stroke();
        drag = {true, ix, iy, ix, iy};
        if (S.tool == PENCIL) apply_tool_at(ix, iy, false);
        else if (S.tool == FILL) {
            apply_tool_at(ix, iy, false);
            drag.active = false;
            ReleaseCapture();
        }
        refresh_image_ui();
        changed();
        return 0;
    }
    case WM_MOUSEMOVE: {
        if (!drag.active || !(w & MK_LBUTTON)) return 0;
        int ix, iy;
        canvas_to_image(GET_X_LPARAM(l), GET_Y_LPARAM(l), ix, iy);
        if (S.tool == PENCIL && (ix != drag.lx || iy != drag.ly)) {
            apply_tool_at(ix, iy, false);
            drag.lx = ix;
            drag.ly = iy;
            InvalidateRect(h, nullptr, FALSE);
        }
        return 0;
    }
    case WM_LBUTTONUP: {
        if (!drag.active) return 0;
        drag.active = false;
        ReleaseCapture();
        int ix, iy;
        canvas_to_image(GET_X_LPARAM(l), GET_Y_LPARAM(l), ix, iy);
        if (S.tool == LINE || S.tool == RECTANGLE || S.tool == FILLED) {
            S.img->begin_stroke();
            if (S.tool == LINE) S.img->line(drag.x0, drag.y0, ix, iy, uint8_t(S.color));
            else S.img->rect(drag.x0, drag.y0, ix, iy, uint8_t(S.color), S.tool == FILLED);
        }
        refresh_image_ui();
        changed();
        return 0;
    }
    }
    return DefWindowProcW(h, m, w, l);
}

// ---- Image import/export through WIC -------------------------------------------------------------------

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

bool export_png(const std::wstring& path) {
    auto bgra = S.img->export_bgra();
    UINT w = UINT(S.img->image().width), h = UINT(S.img->image().height);
    ComPtr<IWICImagingFactory> f;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f)))) return false;
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapEncoder> enc;
    ComPtr<IWICBitmapFrameEncode> frame;
    if (FAILED(f->CreateStream(&stream)) || FAILED(stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE))) return false;
    if (FAILED(f->CreateEncoder(GUID_ContainerFormatPng, nullptr, &enc)) || FAILED(enc->Initialize(stream.Get(), WICBitmapEncoderNoCache))) return false;
    if (FAILED(enc->CreateNewFrame(&frame, nullptr)) || FAILED(frame->Initialize(nullptr)) || FAILED(frame->SetSize(w, h))) return false;
    WICPixelFormatGUID fmt = GUID_WICPixelFormat32bppBGRA;
    if (FAILED(frame->SetPixelFormat(&fmt))) return false;
    if (FAILED(frame->WritePixels(h, w * 4, UINT(bgra.size()), bgra.data()))) return false;
    return SUCCEEDED(frame->Commit()) && SUCCEEDED(enc->Commit());
}

bool load_image_bgra(const std::wstring& path, std::vector<uint8_t>& out, int& w, int& h) {
    ComPtr<IWICImagingFactory> f;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f)))) return false;
    ComPtr<IWICBitmapDecoder> dec;
    if (FAILED(f->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &dec))) return false;
    ComPtr<IWICBitmapFrameDecode> frame;
    if (FAILED(dec->GetFrame(0, &frame))) return false;
    ComPtr<IWICFormatConverter> conv;
    if (FAILED(f->CreateFormatConverter(&conv)) ||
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

bool confirm_leave_image() {
    if (!S.img->dirty()) return true;
    int r = MessageBoxW(S.host.main, L"Das Bild hat ungespeicherte Änderungen. Speichern?", L"EddiS2000", MB_YESNOCANCEL | MB_ICONQUESTION);
    if (r == IDCANCEL) return false;
    if (r == IDYES) {
        bool ok = S.img->save();
        say(S.img->status());
        changed();
        return ok;
    }
    S.img->revert();
    changed();
    return true;
}

void select_image(int row) {
    const auto& en = S.img->entries();
    if (row < 0 || size_t(row) >= en.size()) return;
    if (en[size_t(row)].rel == S.img->current()) return;
    if (!confirm_leave_image()) {
        // restore the selection of the open image
        for (size_t i = 0; i < en.size(); ++i)
            if (en[i].rel == S.img->current()) ListView_SetItemState(S.i_list, int(i), LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
        return;
    }
    S.img->open(en[size_t(row)].rel);
    S.ox = S.oy = 0;
    say(S.img->status());
    refresh_image_ui();
    changed();
}

// ---- Palette page ----------------------------------------------------------------------------------------

void refresh_palette_ui() {
    InvalidateRect(S.p_grid, nullptr, FALSE);
    int i = S.p_sel;
    const auto& raw = S.pal->colors().raw;
    SetWindowTextW(S.p_r, std::to_wstring(raw[size_t(i) * 3] & 63).c_str());
    SetWindowTextW(S.p_g, std::to_wstring(raw[size_t(i) * 3 + 1] & 63).c_str());
    SetWindowTextW(S.p_b, std::to_wstring(raw[size_t(i) * 3 + 2] & 63).c_str());
    SetWindowTextW(S.p_info, (L"Farbe " + std::to_wstring(i) + L"  (Werte 0 bis 63, wie die VGA-Karte sie bekommt)").c_str());
}

// ---- Sounds page -----------------------------------------------------------------------------------------

void refresh_sounds() {
    S.sounds = S.snd->entries();
    ListView_SetItemCountEx(S.s_list, int(S.sounds.size()), 0);
    InvalidateRect(S.s_list, nullptr, TRUE);
}

} // namespace

void assets_init(const AssetHost& host) {
    S.host = host;
    S.pal = std::make_unique<BmhPaletteDoc>(host.folder);
    S.pal->load();
    S.img = std::make_unique<BmhImageDoc>(host.folder, S.pal.get());
    S.snd = std::make_unique<BmhSoundDoc>(host.folder);
    S.snd->load();

    WNDCLASSEXW wc{sizeof wc};
    wc.hInstance = host.inst;
    wc.hCursor = LoadCursor(nullptr, IDC_CROSS);
    wc.lpfnWndProc = canvas_proc;
    wc.lpszClassName = L"EddiCanvas";
    RegisterClassExW(&wc);
    wc.lpfnWndProc = grid_proc;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.lpszClassName = L"EddiPalGrid";
    RegisterClassExW(&wc);

    // Pictures
    S.i_list = make_list(ID_I_LIST, {{L"Datei", 90}, {L"Größe", 90}, {L"Palette", 60}});
    S.i_canvas = make(L"EddiCanvas", L"", WS_BORDER | WS_HSCROLL | WS_VSCROLL, ID_I_CANVAS);
    S.i_grid = make(L"EddiPalGrid", L"", 0, ID_I_GRID);
    const wchar_t* tools[] = {L"Stift", L"Linie", L"Rechteck", L"Gefüllt", L"Füllen", L"Pipette"};
    for (int i = 0; i < 6; ++i) {
        S.i_tool[i] = make(L"BUTTON", tools[i], BS_AUTORADIOBUTTON | BS_PUSHLIKE | (i == 0 ? WS_GROUP : 0) | WS_TABSTOP, ID_I_TOOL0 + i);
        if (i == 0) SendMessageW(S.i_tool[i], BM_SETCHECK, BST_CHECKED, 0);
    }
    S.i_undo = make(L"BUTTON", L"Rückgängig", BS_PUSHBUTTON | WS_TABSTOP, ID_I_UNDO);
    S.i_redo = make(L"BUTTON", L"Wiederholen", BS_PUSHBUTTON | WS_TABSTOP, ID_I_REDO);
    S.i_zoom = make(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_TABSTOP, ID_I_ZOOM);
    for (int z = 1; z <= 8; ++z) SendMessageW(S.i_zoom, CB_ADDSTRING, 0, LPARAM((L"Zoom " + std::to_wstring(z) + L"x").c_str()));
    SendMessageW(S.i_zoom, CB_SETCURSEL, S.zoom - 1, 0);
    S.i_palsrc = make(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_TABSTOP, ID_I_PALSRC);
    for (auto t : {L"Palette: automatisch", L"Palette: M3PC.COL", L"Palette: KB128", L"Palette: KB131"}) SendMessageW(S.i_palsrc, CB_ADDSTRING, 0, LPARAM(t));
    SendMessageW(S.i_palsrc, CB_SETCURSEL, 0, 0);
    S.i_export = make(L"BUTTON", L"Als PNG speichern…", BS_PUSHBUTTON | WS_TABSTOP, ID_I_EXPORT);
    S.i_import = make(L"BUTTON", L"Bild importieren…", BS_PUSHBUTTON | WS_TABSTOP, ID_I_IMPORT);
    S.i_info = make(L"STATIC", L"", SS_LEFT | SS_ENDELLIPSIS, ID_I_INFO);
    ListView_SetItemCountEx(S.i_list, int(S.img->entries().size()), 0);

    // Palette
    S.p_grid = make(L"EddiPalGrid", L"", 0, ID_P_GRID);
    const wchar_t* ch[] = {L"Rot", L"Grün", L"Blau"};
    HWND* edits[] = {&S.p_r, &S.p_g, &S.p_b};
    for (int i = 0; i < 3; ++i) {
        S.p_labels[i] = make(L"STATIC", ch[i], SS_LEFT, 0);
        *edits[i] = make(L"EDIT", L"", WS_BORDER | ES_NUMBER | WS_TABSTOP, ID_P_R + i);
    }
    S.p_apply = make(L"BUTTON", L"Übernehmen", BS_PUSHBUTTON | WS_TABSTOP, ID_P_APPLY);
    S.p_info = make(L"STATIC", L"", SS_LEFT, ID_P_INFO);

    // Sounds
    S.s_list = make_list(ID_S_LIST, {{L"Datei", 70}, {L"Nr", 50}, {L"Rate (Hz)", 90}, {L"Länge (Bytes)", 110}, {L"Dauer (s)", 90}});
    S.s_play = make(L"BUTTON", L"Abspielen", BS_PUSHBUTTON | WS_TABSTOP, ID_S_PLAY);
    S.s_export = make(L"BUTTON", L"Als WAV speichern…", BS_PUSHBUTTON | WS_TABSTOP, ID_S_EXPORT);
    S.s_import = make(L"BUTTON", L"WAV importieren…", BS_PUSHBUTTON | WS_TABSTOP, ID_S_IMPORT);
    S.s_info = make(L"STATIC",
                    L"Die Samples (8 Bit, mono) lassen sich ersetzen. Die Musik-Sequenzen (SONG, TRCK, PART, INST) bleiben unverändert, "
                    L"weil ihr Aufbau noch nicht entschlüsselt ist. Anfang und Länge haben nur 16 Bit: eine Datei fasst höchstens 64 KB.",
                    SS_LEFT, ID_S_INFO);
    refresh_sounds();
    refresh_palette_ui();
    refresh_image_ui();
    S.initialised = true;
}

void assets_show(int page) {
    auto show = [](std::initializer_list<HWND> v, bool on) {
        for (HWND h : v) ShowWindow(h, on ? SW_SHOW : SW_HIDE);
    };
    bool im = page == int(AssetPage::Images), pa = page == int(AssetPage::Palette), so = page == int(AssetPage::Sounds);
    show({S.i_list, S.i_canvas, S.i_grid, S.i_undo, S.i_redo, S.i_zoom, S.i_palsrc, S.i_export, S.i_import, S.i_info}, im);
    for (HWND h : S.i_tool) ShowWindow(h, im ? SW_SHOW : SW_HIDE);
    show({S.p_grid, S.p_r, S.p_g, S.p_b, S.p_apply, S.p_info, S.p_labels[0], S.p_labels[1], S.p_labels[2]}, pa);
    show({S.s_list, S.s_play, S.s_export, S.s_import, S.s_info}, so);
    if (pa) refresh_palette_ui();
    if (so) refresh_sounds();
    if (im) refresh_image_ui();
}

void assets_layout(AssetPage page, int x, int y, int w, int h) {
    if (page == AssetPage::Images) {
        MoveWindow(S.i_list, x, y, 250, h, TRUE);
        int cx = x + 258, rw = w - 258;
        int bw = std::max(60, std::min(86, (rw - 200) / 6));
        for (int i = 0; i < 6; ++i) MoveWindow(S.i_tool[i], cx + i * (bw + 2), y, bw, 26, TRUE);
        int ux = cx + 6 * (bw + 2) + 10;
        MoveWindow(S.i_undo, ux, y, 100, 26, TRUE);
        MoveWindow(S.i_redo, ux + 104, y, 100, 26, TRUE);
        MoveWindow(S.i_zoom, cx, y + 32, 90, 300, TRUE);
        MoveWindow(S.i_palsrc, cx + 98, y + 32, 190, 300, TRUE);
        MoveWindow(S.i_export, cx + 296, y + 31, 150, 26, TRUE);
        MoveWindow(S.i_import, cx + 450, y + 31, 150, 26, TRUE);
        MoveWindow(S.i_info, cx, y + 64, rw, 20, TRUE);
        int gw = 16 * kCell + 2, ctop = y + 88;
        MoveWindow(S.i_canvas, cx, ctop, std::max(100, rw - gw - 8), std::max(100, h - 88), TRUE);
        MoveWindow(S.i_grid, x + w - gw, ctop, 16 * kCell, 16 * kCell, TRUE);
        update_scroll();
    } else if (page == AssetPage::Palette) {
        MoveWindow(S.p_grid, x + 10, y + 10, 16 * kCell * 2, 16 * kCell * 2, TRUE);
        SetWindowLongPtrW(S.p_grid, GWLP_USERDATA, 0);
        int px = x + 10 + 16 * kCell * 2 + 30;
        for (int i = 0; i < 3; ++i) {
            MoveWindow(S.p_labels[i], px, y + 14 + i * 32, 50, 20, TRUE);
            MoveWindow(i == 0 ? S.p_r : i == 1 ? S.p_g : S.p_b, px + 55, y + 10 + i * 32, 60, 24, TRUE);
        }
        MoveWindow(S.p_apply, px, y + 14 + 3 * 32, 115, 26, TRUE);
        MoveWindow(S.p_info, px, y + 14 + 4 * 32 + 6, 360, 40, TRUE);
    } else {
        MoveWindow(S.s_list, x, y, w, std::max(100, h - 100), TRUE);
        int by = y + std::max(100, h - 100) + 8;
        MoveWindow(S.s_play, x, by, 120, 26, TRUE);
        MoveWindow(S.s_export, x + 128, by, 170, 26, TRUE);
        MoveWindow(S.s_import, x + 306, by, 160, 26, TRUE);
        MoveWindow(S.s_info, x, by + 36, w, 40, TRUE);
    }
}

bool assets_command(int id, int code) {
    if (id < kAssetIdFirst || id > kAssetIdLast) return false;
    // the colour grid sends code 0x1234 when a cell was clicked
    if (id == ID_I_GRID && code == 0x1234) {
        InvalidateRect(S.i_grid, nullptr, FALSE);
        return true;
    }
    if (id == ID_P_GRID && code == 0x1234) {
        refresh_palette_ui();
        return true;
    }
    if (id >= ID_I_TOOL0 && id < ID_I_TOOL0 + 6) {
        S.tool = id - ID_I_TOOL0;
    } else if (id == ID_I_UNDO) {
        S.img->undo();
        refresh_image_ui();
        changed();
    } else if (id == ID_I_REDO) {
        S.img->redo();
        refresh_image_ui();
        changed();
    } else if (id == ID_I_ZOOM && code == CBN_SELCHANGE) {
        S.zoom = int(SendMessageW(S.i_zoom, CB_GETCURSEL, 0, 0)) + 1;
        refresh_image_ui();
    } else if (id == ID_I_PALSRC && code == CBN_SELCHANGE) {
        S.img->set_palette_source(PaletteSource(SendMessageW(S.i_palsrc, CB_GETCURSEL, 0, 0)));
        refresh_image_ui();
    } else if (id == ID_I_EXPORT) {
        if (!S.img->is_open()) return true;
        std::wstring name = widen(fs::path(S.img->current()).stem().string()) + L".png";
        std::wstring p = file_dialog(true, L"PNG-Bild (*.png)\0*.png\0", L"png", name);
        if (!p.empty()) say(export_png(p) ? "Bild gespeichert" : "Das Bild konnte nicht gespeichert werden");
    } else if (id == ID_I_IMPORT) {
        if (!S.img->is_open()) return true;
        std::wstring p = file_dialog(false, L"Bilder (*.png;*.bmp;*.gif;*.jpg)\0*.png;*.bmp;*.gif;*.jpg;*.jpeg\0", L"png", L"");
        if (p.empty()) return true;
        std::vector<uint8_t> px;
        int w = 0, h = 0;
        if (!load_image_bgra(p, px, w, h)) {
            say("Die Bilddatei konnte nicht gelesen werden");
            return true;
        }
        bool resize = false;
        if (w != S.img->image().width || h != S.img->image().height) {
            std::wstring q = L"Das Bild ist " + std::to_wstring(w) + L" x " + std::to_wstring(h) + L", das Original " + std::to_wstring(S.img->image().width) + L" x " +
                             std::to_wstring(S.img->image().height) + L".\nBMH legt die Größe teils im Programm fest. Trotzdem die Größe ändern?";
            if (MessageBoxW(S.host.main, q.c_str(), L"EddiS2000", MB_YESNO | MB_ICONWARNING) != IDYES) return true;
            resize = true;
        }
        bool ok = S.img->import_bgra(px.data(), w, h, resize);
        say(ok ? "Bild importiert (Farben der Palette angepasst)" : S.img->status());
        refresh_image_ui();
        changed();
    } else if (id >= ID_P_R && id <= ID_P_B) {
        // edits: nothing to do until "Übernehmen"
    } else if (id == ID_P_APPLY) {
        bool ok = S.pal->set(S.p_sel, get_int(S.p_r), get_int(S.p_g), get_int(S.p_b));
        say(ok ? "Farbe übernommen" : S.pal->status());
        refresh_palette_ui();
        InvalidateRect(S.i_grid, nullptr, FALSE);
        changed();
    } else if (id == ID_S_PLAY || id == ID_S_EXPORT || id == ID_S_IMPORT) {
        if (S.sound_sel < 0 || size_t(S.sound_sel) >= S.sounds.size()) {
            say("Erst ein Sample wählen");
            return true;
        }
        const SoundEntry& e = S.sounds[size_t(S.sound_sel)];
        if (id == ID_S_PLAY) {
            S.playing = S.snd->wav(e.bank, e.index);
            PlaySoundW(reinterpret_cast<LPCWSTR>(S.playing.data()), nullptr, SND_MEMORY | SND_ASYNC);
        } else if (id == ID_S_EXPORT) {
            std::wstring name = widen("bmh_" + e.bank + "_" + std::to_string(e.index) + ".wav");
            std::wstring p = file_dialog(true, L"WAV-Datei (*.wav)\0*.wav\0", L"wav", name);
            if (p.empty()) return true;
            auto wav = S.snd->wav(e.bank, e.index);
            HANDLE f = CreateFileW(p.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
            DWORD n = 0;
            bool ok = f != INVALID_HANDLE_VALUE && WriteFile(f, wav.data(), DWORD(wav.size()), &n, nullptr) && n == wav.size();
            if (f != INVALID_HANDLE_VALUE) CloseHandle(f);
            say(ok ? "Sample gespeichert" : "Die Datei konnte nicht geschrieben werden");
        } else {
            std::wstring p = file_dialog(false, L"WAV-Datei (*.wav)\0*.wav\0", L"wav", L"");
            if (p.empty()) return true;
            std::vector<uint8_t> wav;
            try {
                wav = em::read_file(p);
            } catch (const std::exception&) {
                say("Die Datei konnte nicht gelesen werden");
                return true;
            }
            bool ok = S.snd->import_wav(e.bank, e.index, wav);
            say(ok ? "Sample importiert (auf die Rate des Originals umgerechnet)" : S.snd->status());
            refresh_sounds();
            changed();
        }
    } else {
        return false;
    }
    return true;
}

bool assets_notify(NMHDR* nm, LPARAM l, LRESULT& result) {
    result = 0;
    if (nm->hwndFrom == S.i_list || nm->hwndFrom == S.s_list) {
        if (nm->code == LVN_GETDISPINFOW) {
            auto* di = reinterpret_cast<NMLVDISPINFOW*>(l);
            if (di->item.mask & LVIF_TEXT) {
                size_t r = size_t(di->item.iItem);
                int c = di->item.iSubItem;
                std::wstring t;
                if (nm->hwndFrom == S.i_list) {
                    const auto& en = S.img->entries();
                    if (r < en.size()) {
                        if (c == 0) t = widen(en[r].rel);
                        else if (c == 1) t = std::to_wstring(en[r].width) + L" x " + std::to_wstring(en[r].height);
                        else t = en[r].has_palette ? L"eigene" : L"";
                    }
                } else if (r < S.sounds.size()) {
                    const SoundEntry& e = S.sounds[r];
                    if (c == 0) t = widen(e.bank);
                    else if (c == 1) t = std::to_wstring(e.index);
                    else if (c == 2) t = std::to_wstring(e.rate);
                    else if (c == 3) t = std::to_wstring(e.length);
                    else {
                        wchar_t b[32];
                        swprintf_s(b, L"%.2f", e.rate ? double(e.length) / e.rate : 0.0);
                        t = b;
                    }
                }
                S.buf = t;
                di->item.pszText = S.buf.data();
            }
            return true;
        }
        if (nm->code == LVN_ITEMCHANGED) {
            auto* lv = reinterpret_cast<NMLISTVIEW*>(l);
            if ((lv->uChanged & LVIF_STATE) && (lv->uNewState & LVIS_SELECTED)) {
                if (nm->hwndFrom == S.i_list) select_image(lv->iItem);
                else S.sound_sel = lv->iItem;
            }
            return true;
        }
    }
    return false;
}

bool assets_dirty() { return S.initialised && (S.pal->dirty() || S.img->dirty() || S.snd->dirty()); }

bool assets_save(std::string& message) {
    bool ok = true;
    if (S.pal->dirty()) {
        ok = S.pal->save() && ok;
        message += S.pal->status() + "  ";
    }
    if (S.img->dirty()) {
        ok = S.img->save() && ok;
        message += S.img->status() + "  ";
    }
    if (S.snd->dirty()) {
        ok = S.snd->save() && ok;
        message += S.snd->status() + "  ";
    }
    refresh_image_ui();
    refresh_sounds();
    return ok;
}

void assets_revert() {
    if (!S.initialised) return;
    S.pal->revert();
    S.img->revert();
    S.snd->revert();
    refresh_image_ui();
    refresh_palette_ui();
    refresh_sounds();
}

} // namespace eddi::ui
