// SPDX-License-Identifier: GPL-3.0-only
#define NOMINMAX
#include "editor/eddi_bm98_extra.hpp"

#include <commdlg.h>
#include <uxtheme.h>
#include <windowsx.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <vector>

#include "editor/bm98_crest_doc.hpp"
#include "editor/bm98_formation_doc.hpp"
#include "editor/bm98_ptr_doc.hpp"
#include "editor/bm98_records_doc.hpp"
#include "editor/svg_util.hpp"
#include "editor/wic_util.hpp"

namespace fs = std::filesystem;

namespace eddi::ui {
namespace {

enum Id {
    R_CLUBS = 4300, R_FIELDS, R_INFO, R_LABEL, R_EDIT, R_APPLY,
    P_LIST = 4310, P_CANVAS, P_INFO, P_LX, P_LY, P_LD, P_X, P_Y, P_D, P_APPLY, P_EXPORT, P_IMPORT, P_LOGO, P_RESET,
    F_MODE = 4330, F_FORM, F_CANVAS, F_LIST, F_INFO, F_LX, F_X, F_Y, F_A0, F_A1, F_A2, F_A3, F_APPLY, F_RESET
};

struct State {
    ExtraHost H;
    int dpi = 96;
    // records
    HWND r_clubs{}, r_fields{}, r_info{}, r_label{}, r_edit{}, r_apply{};
    std::unique_ptr<Bm98RecordsDoc> rec;
    Bm98SaveDoc* rec_save = nullptr;
    int r_club = -1, r_field = -1;
    // pointers
    HWND p_list{}, p_canvas{}, p_info{}, p_lx{}, p_ly{}, p_ld{}, p_x{}, p_y{}, p_d{}, p_apply{}, p_export{}, p_import{}, p_logo{}, p_reset{};
    std::unique_ptr<Bm98PtrDoc> ptr;
    int p_sel = -1;
    unsigned p_tick = 0;
    // line-up templates
    HWND f_mode{}, f_form{}, f_canvas{}, f_list{}, f_info{}, f_lx{}, f_x{}, f_y{}, f_a[4]{}, f_apply{}, f_reset{};
    std::unique_ptr<Bm98FormationDoc> fm;
    int f_player = 0, f_drag = -1;
    double f_scale = 1;
    int f_ox = 0, f_oy = 0;
    int last_page = -1;   // page whose content was refreshed last (-1: none shown)
};
State E;

int S(int v) { return MulDiv(v, E.dpi, 96); }

std::wstring widen(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
    std::wstring w(size_t(n), 0);
    MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), n);
    return w;
}

HWND make(const wchar_t* cls, const wchar_t* text, DWORD style, int id) {
    HWND h = CreateWindowExW(0, cls, text, WS_CHILD | style, 0, 0, 10, 10, E.H.main, HMENU(INT_PTR(id)), E.H.inst, nullptr);
    SendMessageW(h, WM_SETFONT, WPARAM(E.H.font), TRUE);
    return h;
}

HWND make_list(int id, std::initializer_list<std::pair<const wchar_t*, int>> cols) {
    HWND lv = make(WC_LISTVIEWW, L"", LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS | LVS_OWNERDATA | WS_BORDER | WS_TABSTOP, id);
    ListView_SetExtendedListViewStyle(lv, LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES | LVS_EX_DOUBLEBUFFER);
    SetWindowTheme(lv, L"Explorer", nullptr);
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

std::wstring get_text(HWND h) {
    wchar_t b[256];
    GetWindowTextW(h, b, 256);
    return b;
}

bool parse_int(HWND h, int lo, int hi, int& out) {
    const std::wstring s = get_text(h);
    wchar_t* end = nullptr;
    const long v = wcstol(s.c_str(), &end, 10);
    if (s.empty() || *end != 0 || v < lo || v > hi) return false;
    out = int(v);
    return true;
}

void changed() { if (E.H.changed) E.H.changed(); }
void status(const std::string& s) { if (E.H.status) E.H.status(s); }

// paints BGRA over a checkerboard, scaled by an integer zoom
void paint_bgra(HDC dc, const RECT& rc, const bm98::Rgba* im, int zoom) {
    const int w = rc.right - rc.left, h = rc.bottom - rc.top;
    if (w <= 0 || h <= 0) return;
    std::vector<uint32_t> buf(size_t(w) * size_t(h));
    const int cell = std::max(4, S(8));
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            uint32_t col = ((x / cell + y / cell) & 1) ? 0xC8C8C8 : 0xA0A0A0;
            if (im && im->w > 0) {
                const int sx = x / zoom, sy = y / zoom;
                if (sx < im->w && sy < im->h) {
                    const uint8_t* p = im->at(sx, sy);
                    const int a = p[3], br = (col >> 16) & 255, bg = (col >> 8) & 255, bb = col & 255;
                    col = uint32_t(((p[2] * a + br * (255 - a)) / 255) << 16 | ((p[1] * a + bg * (255 - a)) / 255) << 8 | ((p[0] * a + bb * (255 - a)) / 255));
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

// ======================================================================================================================================
// page 9: club records
// ======================================================================================================================================

void rec_refresh_source() {
    Bm98SaveDoc* sv = E.H.save_doc ? E.H.save_doc() : nullptr;
    if (sv != E.rec_save) {
        E.rec_save = sv;
        E.rec = sv ? std::make_unique<Bm98RecordsDoc>(*sv) : nullptr;
        E.r_club = E.r_field = -1;
    }
    const bool ok = E.rec && E.rec->available();
    ListView_SetItemCountEx(E.r_clubs, ok ? int(E.rec->slots()) : 0, 0);
    ListView_SetItemCountEx(E.r_fields, ok ? int(Bm98RecordsDoc::fields().size()) : 0, 0);
    InvalidateRect(E.r_clubs, nullptr, TRUE);
    InvalidateRect(E.r_fields, nullptr, TRUE);
    EnableWindow(E.r_edit, false);
    EnableWindow(E.r_apply, false);
    SetWindowTextW(E.r_edit, L"");
    SetWindowTextW(E.r_info, !E.rec ? L"Noch kein Spielstand geöffnet: auf der Seite \"Spielstand\" eine Datei game.97 öffnen, danach erscheinen hier die Rekorde der Vereine."
                                    : !E.rec->available() ? L"Dieser Spielstand hat keine Rekordtabelle (das Original legt sie erst an, wenn Spiele gebucht wurden)."
                                                          : L"Links einen Verein wählen, rechts ein Feld; unten den Wert ändern und übernehmen. Gespeichert wird mit dem Spielstand (Strg+S).");
}

void rec_select_field(int f) {
    E.r_field = f;
    const bool ok = E.rec && E.rec->available() && E.r_club >= 0 && f >= 0;
    EnableWindow(E.r_edit, ok);
    EnableWindow(E.r_apply, ok);
    if (ok) {
        SetWindowTextW(E.r_edit, std::to_wstring(E.rec->get(size_t(E.r_club), size_t(f))).c_str());
        const auto& fd = Bm98RecordsDoc::fields()[size_t(f)];
        SetWindowTextW(E.r_label, (L"Wert (0 bis " + std::to_wstring(fd.max) + L")").c_str());
    }
}

void rec_apply() {
    if (!E.rec || E.r_club < 0 || E.r_field < 0) return;
    const auto& fd = Bm98RecordsDoc::fields()[size_t(E.r_field)];
    int v = 0;
    if (!parse_int(E.r_edit, 0, fd.max, v)) {
        status("Der Wert muss eine ganze Zahl von 0 bis " + std::to_string(fd.max) + " sein");
        return;
    }
    E.rec->set(size_t(E.r_club), size_t(E.r_field), v);
    ListView_RedrawItems(E.r_fields, E.r_field, E.r_field);
    ListView_RedrawItems(E.r_clubs, E.r_club, E.r_club);
    status("Wert übernommen (wird mit dem Spielstand gespeichert)");
    changed();
}

// ======================================================================================================================================
// page 10: mouse pointers
// ======================================================================================================================================

int p_current() { return E.ptr && E.p_sel >= 0 && size_t(E.p_sel) < E.ptr->count() ? E.p_sel : -1; }

void ptr_select(int i) {
    E.p_sel = i;
    const int c = p_current();
    const bool on = c >= 0;
    for (HWND h : {E.p_x, E.p_y, E.p_d, E.p_apply, E.p_export, E.p_import, E.p_reset, E.p_logo}) EnableWindow(h, on);
    if (on) {
        SetWindowTextW(E.p_x, std::to_wstring(E.ptr->hot_x(size_t(c))).c_str());
        SetWindowTextW(E.p_y, std::to_wstring(E.ptr->hot_y(size_t(c))).c_str());
        SetWindowTextW(E.p_d, std::to_wstring(E.ptr->delay(size_t(c))).c_str());
        SetWindowTextW(E.p_info, widen(E.ptr->name(size_t(c)) + ": " + std::to_string(E.ptr->width(size_t(c))) + " x " + std::to_string(E.ptr->height(size_t(c))) + " Pixel, " +
                                       std::to_string(E.ptr->frames(size_t(c))) + " Bild(er), höchstens 32 Farben (Schwarz = durchsichtig)" + (E.ptr->changed(size_t(c)) ? ", geändert" : "")).c_str());
    }
    E.p_tick = 0;
    InvalidateRect(E.p_canvas, nullptr, FALSE);
}

void ptr_refresh() {
    ListView_SetItemCountEx(E.p_list, E.ptr ? int(E.ptr->count()) : 0, 0);
    InvalidateRect(E.p_list, nullptr, TRUE);
    if (!E.ptr || !E.ptr->count()) {
        SetWindowTextW(E.p_info, L"Im Spielordner gibt es keinen Ordner PTR mit Mauszeigern.");
        ptr_select(-1);
    } else if (p_current() < 0) {
        ListView_SetItemState(E.p_list, 0, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
    }
}

std::wstring file_dialog(bool save, const wchar_t* filter, const wchar_t* ext, const std::wstring& name) {
    wchar_t file[MAX_PATH * 2];
    wcsncpy_s(file, name.c_str(), _TRUNCATE);
    OPENFILENAMEW o{sizeof o};
    o.hwndOwner = E.H.main;
    o.lpstrFilter = filter;
    o.lpstrFile = file;
    o.nMaxFile = MAX_PATH * 2;
    o.lpstrDefExt = ext;
    o.Flags = OFN_NOCHANGEDIR | (save ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST);
    return (save ? GetSaveFileNameW(&o) : GetOpenFileNameW(&o)) ? file : L"";
}

void ptr_command(int id) {
    const int c = p_current();
    if (c < 0) return;
    const size_t i = size_t(c);
    if (id == P_APPLY) {
        int x = 0, y = 0, d = 0;
        if (!parse_int(E.p_x, 0, 255, x) || !parse_int(E.p_y, 0, 255, y) || !parse_int(E.p_d, 0, 255, d)) { status("Klickpunkt und Tempo sind Zahlen von 0 bis 255"); return; }
        E.ptr->set_hot_spot(i, x, y, d);
        ptr_select(c);
        changed();
    } else if (id == P_EXPORT) {
        const std::wstring p = file_dialog(true, L"PNG-Bild (*.png)\0*.png\0", L"png", widen(E.ptr->name(i)) + L".png");
        if (p.empty()) return;
        const bm98::Rgba s = E.ptr->strip(i);
        status(wic_save_png(p, s.px, s.w, s.h) ? "Alle Bilder des Zeigers nebeneinander als PNG gespeichert" : "PNG konnte nicht geschrieben werden");
    } else if (id == P_IMPORT) {
        const std::wstring p = file_dialog(false, L"Bild (PNG, BMP, GIF)\0*.png;*.bmp;*.gif\0", nullptr, L"");
        if (p.empty()) return;
        bm98::Rgba img;
        std::string why;
        if (!load_logo_file(p, img, &why)) { status(why); return; }
        E.ptr->import_strip(i, img);
        ptr_select(c);
        status(E.ptr->status());
        changed();
    } else if (id == P_LOGO) {
        const std::wstring p = file_dialog(false, L"Logo (PNG, SVG, JPEG)\0*.png;*.svg;*.jpg;*.jpeg;*.bmp;*.gif\0", nullptr, L"");
        if (p.empty()) return;
        bm98::Rgba img;
        std::string why;
        if (!load_logo_file(p, img, &why)) { status(why); return; }
        Bm98CrestDoc doc;
        doc.set_source(img);
        doc.s.thickness = 5;
        doc.s.mirror_back = true;
        SetCursor(LoadCursorW(nullptr, IDC_WAIT));
        const auto frames = doc.spin_custom(std::max(1, E.ptr->frames(i)), std::min(E.ptr->width(i), E.ptr->height(i)), 3);
        E.ptr->import_frames(i, frames);
        ptr_select(c);
        status("Drehendes Logo gebaut: " + E.ptr->status());
        changed();
    } else if (id == P_RESET) {
        E.ptr->reset(i);
        ptr_select(c);
        changed();
    }
    ListView_RedrawItems(E.p_list, 0, int(E.ptr->count()) - 1);
}

// ======================================================================================================================================
// page 11: line-up templates
// ======================================================================================================================================

int f_mode() { return std::max(0, int(SendMessageW(E.f_mode, CB_GETCURSEL, 0, 0))); }
int f_form() { return std::max(0, int(SendMessageW(E.f_form, CB_GETCURSEL, 0, 0))); }

void form_fill_edits() {
    if (!E.fm || E.f_player < 0) return;
    const int m = f_mode(), f = f_form(), p = E.f_player;
    SetWindowTextW(E.f_x, std::to_wstring(E.fm->x(m, f, p)).c_str());
    SetWindowTextW(E.f_y, std::to_wstring(E.fm->y(m, f, p)).c_str());
    for (int k = 0; k < 4; ++k) SetWindowTextW(E.f_a[k], std::to_wstring(E.fm->attr(m, f, k, p)).c_str());
}

void form_refresh() {
    const bool ok = E.fm && !E.fm->empty(f_mode(), f_form());
    ListView_SetItemCountEx(E.f_list, E.fm ? Bm98FormationDoc::kPlayers : 0, 0);
    InvalidateRect(E.f_list, nullptr, TRUE);
    InvalidateRect(E.f_canvas, nullptr, FALSE);
    for (HWND h : {E.f_x, E.f_y, E.f_a[0], E.f_a[1], E.f_a[2], E.f_a[3], E.f_apply, E.f_reset}) EnableWindow(h, E.fm != nullptr);
    if (E.fm) form_fill_edits();
    SetWindowTextW(E.f_info, !E.fm ? L"DATEN\\M3.DAT gibt es nicht oder hat ein unbekanntes Format."
                                   : !ok ? L"Diese Vorlage ist leer (das Original benutzt sie nicht)."
                                         : L"Spieler im Feld mit der Maus ziehen oder rechts die Zahlen ändern. Die Bedeutung der vier Attribute ist nicht bekannt (Rohwerte 0 bis 255); \"Vorlage 2\" ist eine zweite Positionsreihe, deren Verwendung nicht belegt ist.");
}

void form_apply() {
    if (!E.fm) return;
    const int m = f_mode(), f = f_form(), p = E.f_player;
    int x = 0, y = 0, a[4];
    if (!parse_int(E.f_x, 0, Bm98FormationDoc::kMaxX, x) || !parse_int(E.f_y, 0, Bm98FormationDoc::kMaxY, y)) { status("X: 0 bis 351, Y: 0 bis 178"); return; }
    for (int k = 0; k < 4; ++k)
        if (!parse_int(E.f_a[k], 0, 255, a[k])) { status("Die Attribute sind Zahlen von 0 bis 255"); return; }
    E.fm->set_xy(m, f, p, x, y);
    for (int k = 0; k < 4; ++k) E.fm->set_attr(m, f, k, p, a[k]);
    ListView_RedrawItems(E.f_list, p, p);
    InvalidateRect(E.f_canvas, nullptr, FALSE);
    status("Übernommen (gespeichert wird mit Strg+S)");
    changed();
}

// field geometry of the canvas: X 0..351 (own goal on the left), Y 0..178
void form_geometry(const RECT& rc) {
    const double w = double(rc.right - rc.left), h = double(rc.bottom - rc.top);
    E.f_scale = std::max(0.5, std::min((w - 40) / 372.0, (h - 40) / 200.0));
    E.f_ox = int(20 + (w - 40 - 372 * E.f_scale) / 2);
    E.f_oy = int(20 + (h - 40 - 200 * E.f_scale) / 2);
}

POINT form_point(int x, int y) { return {E.f_ox + int((x + 10) * E.f_scale), E.f_oy + int((y + 11) * E.f_scale)}; }

void form_paint(HDC dc, const RECT& rc) {
    HBRUSH grass = CreateSolidBrush(RGB(54, 130, 54));
    FillRect(dc, &rc, grass);
    DeleteObject(grass);
    form_geometry(rc);
    HPEN white = CreatePen(PS_SOLID, 2, RGB(235, 235, 235));
    HGDIOBJ oldp = SelectObject(dc, white);
    HGDIOBJ oldb = SelectObject(dc, GetStockObject(NULL_BRUSH));
    const POINT a = form_point(-8, -8), b = form_point(360, 186), mid = form_point(176, 89);
    Rectangle(dc, a.x, a.y, b.x, b.y);
    MoveToEx(dc, mid.x, a.y, nullptr);
    LineTo(dc, mid.x, b.y);
    const int r = int(24 * E.f_scale);
    Ellipse(dc, mid.x - r, mid.y - r, mid.x + r, mid.y + r);
    // goal areas (only for orientation: the numbers of the game are the player centres)
    const POINT g1 = form_point(-8, 55), g2 = form_point(30, 125), h1 = form_point(360, 55), h2 = form_point(322, 125);
    Rectangle(dc, g1.x, g1.y, g2.x, g2.y);
    Rectangle(dc, h2.x, h1.y, h1.x, g2.y);
    SelectObject(dc, oldp);
    SelectObject(dc, oldb);
    DeleteObject(white);
    if (!E.fm) return;
    const int m = f_mode(), f = f_form();
    SetBkMode(dc, TRANSPARENT);
    SelectObject(dc, E.H.font);
    if (E.fm->empty(m, f)) {
        SetTextColor(dc, RGB(255, 255, 255));
        RECT t = rc;
        DrawTextW(dc, L"Diese Vorlage ist leer", -1, &t, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        return;
    }
    const int pr = std::max(8, int(9 * E.f_scale));
    for (int p = 0; p < Bm98FormationDoc::kPlayers; ++p) {
        const POINT c = form_point(E.fm->x(m, f, p), E.fm->y(m, f, p));
        HBRUSH fill = CreateSolidBrush(p == E.f_player ? RGB(255, 220, 60) : p == 0 ? RGB(60, 120, 230) : RGB(210, 40, 40));
        HGDIOBJ ob = SelectObject(dc, fill);
        HGDIOBJ op = SelectObject(dc, GetStockObject(BLACK_PEN));
        Ellipse(dc, c.x - pr, c.y - pr, c.x + pr, c.y + pr);
        SelectObject(dc, op);
        SelectObject(dc, ob);
        DeleteObject(fill);
        SetTextColor(dc, p == E.f_player ? RGB(0, 0, 0) : RGB(255, 255, 255));
        RECT t{c.x - pr, c.y - pr, c.x + pr, c.y + pr};
        DrawTextW(dc, std::to_wstring(p + 1).c_str(), -1, &t, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }
}

int form_hit(int mx, int my) {
    if (!E.fm) return -1;
    const int m = f_mode(), f = f_form(), pr = std::max(10, int(11 * E.f_scale));
    int best = -1;
    double bd = 1e9;
    for (int p = 0; p < Bm98FormationDoc::kPlayers; ++p) {
        const POINT c = form_point(E.fm->x(m, f, p), E.fm->y(m, f, p));
        const double d = std::hypot(double(c.x - mx), double(c.y - my));
        if (d <= pr && d < bd) bd = d, best = p;
    }
    return best;
}

// ======================================================================================================================================
// canvases
// ======================================================================================================================================

LRESULT CALLBACK canvas_proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    const int id = GetDlgCtrlID(h);
    switch (m) {
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        RECT rc;
        GetClientRect(h, &rc);
        if (id == P_CANVAS) {
            const int c = p_current();
            if (c < 0) {
                FillRect(dc, &rc, GetSysColorBrush(COLOR_WINDOW));
            } else {
                const size_t i = size_t(c);
                const int fr = E.ptr->frames(i) > 1 ? int((E.p_tick / unsigned(E.ptr->delay(i) + 1)) % unsigned(E.ptr->frames(i))) : 0;
                const bm98::Rgba im = E.ptr->frame(i, fr);
                const int zoom = std::max(1, std::min(int(rc.right - rc.left) / std::max(1, im.w), int(rc.bottom - rc.top) / std::max(1, im.h)));
                paint_bgra(dc, rc, &im, zoom);
                // the click point
                const int hx = E.ptr->hot_x(i) * zoom, hy = E.ptr->hot_y(i) * zoom;
                HPEN pen = CreatePen(PS_SOLID, 1, RGB(255, 0, 0));
                HGDIOBJ op = SelectObject(dc, pen);
                MoveToEx(dc, hx - 6, hy, nullptr);
                LineTo(dc, hx + 7, hy);
                MoveToEx(dc, hx, hy - 6, nullptr);
                LineTo(dc, hx, hy + 7);
                SelectObject(dc, op);
                DeleteObject(pen);
            }
        } else if (id == F_CANVAS) {
            form_paint(dc, rc);
        }
        EndPaint(h, &ps);
        return 0;
    }
    case WM_TIMER:
        if (id == P_CANVAS && p_current() >= 0 && E.ptr->frames(size_t(p_current())) > 1) {
            ++E.p_tick;
            InvalidateRect(h, nullptr, FALSE);
        }
        return 0;
    case WM_LBUTTONDOWN:
        if (id == F_CANVAS && E.fm) {
            const int p = form_hit(GET_X_LPARAM(l), GET_Y_LPARAM(l));
            if (p >= 0) {
                E.f_player = p;
                E.f_drag = p;
                SetCapture(h);
                ListView_SetItemState(E.f_list, p, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
                form_fill_edits();
                InvalidateRect(h, nullptr, FALSE);
            }
        }
        return 0;
    case WM_MOUSEMOVE:
        if (id == F_CANVAS && E.f_drag >= 0 && (w & MK_LBUTTON)) {
            const int x = int(std::lround((GET_X_LPARAM(l) - E.f_ox) / E.f_scale - 10)), y = int(std::lround((GET_Y_LPARAM(l) - E.f_oy) / E.f_scale - 11));
            E.fm->set_xy(f_mode(), f_form(), E.f_drag, x, y);
            form_fill_edits();
            ListView_RedrawItems(E.f_list, E.f_drag, E.f_drag);
            InvalidateRect(h, nullptr, FALSE);
        }
        return 0;
    case WM_LBUTTONUP:
        if (E.f_drag >= 0) {
            E.f_drag = -1;
            ReleaseCapture();
            status("Spieler verschoben (gespeichert wird mit Strg+S)");
            changed();
        }
        return 0;
    case WM_SETCURSOR:
        if (id == F_CANVAS) {
            POINT pt;
            GetCursorPos(&pt);
            ScreenToClient(h, &pt);
            SetCursor(LoadCursorW(nullptr, form_hit(pt.x, pt.y) >= 0 ? IDC_SIZEALL : IDC_ARROW));
            return TRUE;
        }
        break;
    }
    return DefWindowProcW(h, m, w, l);
}

} // namespace

// ======================================================================================================================================
// interface
// ======================================================================================================================================

void extra_init(const ExtraHost& host) {
    E.H = host;
    E.dpi = int(GetDpiForWindow(host.main));
    if (E.dpi < 96) E.dpi = 96;
    WNDCLASSEXW wc{sizeof wc};
    wc.hInstance = host.inst;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.lpfnWndProc = canvas_proc;
    wc.lpszClassName = L"EddiExtraCanvas";
    RegisterClassExW(&wc);
    // records
    E.r_clubs = make_list(R_CLUBS, {{L"Nr", 50}, {L"Verein", 190}, {L"Punkte", 70}});
    E.r_fields = make_list(R_FIELDS, {{L"Gruppe", 130}, {L"Feld", 400}, {L"Wert", 70}});
    E.r_info = make(L"STATIC", L"", SS_LEFT, R_INFO);
    E.r_label = make(L"STATIC", L"Wert", SS_LEFT, R_LABEL);
    E.r_edit = make(L"EDIT", L"", ES_AUTOHSCROLL | WS_BORDER | WS_TABSTOP, R_EDIT);
    E.r_apply = make(L"BUTTON", L"Übernehmen", BS_PUSHBUTTON | WS_TABSTOP, R_APPLY);
    // pointers
    E.ptr = std::make_unique<Bm98PtrDoc>(host.folder);
    E.ptr->load();
    E.p_list = make_list(P_LIST, {{L"Datei", 90}, {L"Größe", 80}, {L"Bilder", 60}});
    E.p_canvas = make(L"EddiExtraCanvas", L"", WS_BORDER, P_CANVAS);
    E.p_info = make(L"STATIC", L"", SS_LEFT, P_INFO);
    E.p_lx = make(L"STATIC", L"Klickpunkt X", SS_LEFT, P_LX);
    E.p_ly = make(L"STATIC", L"Y", SS_LEFT, P_LY);
    E.p_ld = make(L"STATIC", L"Tempo (Takte zu 55 ms)", SS_LEFT, P_LD);
    E.p_x = make(L"EDIT", L"", ES_AUTOHSCROLL | WS_BORDER | WS_TABSTOP | ES_NUMBER, P_X);
    E.p_y = make(L"EDIT", L"", ES_AUTOHSCROLL | WS_BORDER | WS_TABSTOP | ES_NUMBER, P_Y);
    E.p_d = make(L"EDIT", L"", ES_AUTOHSCROLL | WS_BORDER | WS_TABSTOP | ES_NUMBER, P_D);
    E.p_apply = make(L"BUTTON", L"Übernehmen", BS_PUSHBUTTON | WS_TABSTOP, P_APPLY);
    E.p_export = make(L"BUTTON", L"Als PNG speichern…", BS_PUSHBUTTON | WS_TABSTOP, P_EXPORT);
    E.p_import = make(L"BUTTON", L"Aus PNG ersetzen…", BS_PUSHBUTTON | WS_TABSTOP, P_IMPORT);
    E.p_logo = make(L"BUTTON", L"Drehendes Logo bauen…", BS_PUSHBUTTON | WS_TABSTOP, P_LOGO);
    E.p_reset = make(L"BUTTON", L"Auf Original", BS_PUSHBUTTON | WS_TABSTOP, P_RESET);
    SetTimer(E.p_canvas, 1, 55, nullptr);
    // line-up templates
    E.fm = std::make_unique<Bm98FormationDoc>(host.folder);
    if (!E.fm->load()) E.fm.reset();
    E.f_mode = make(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_TABSTOP, F_MODE);
    for (const wchar_t* t : {L"Vorlage 1 (Formationen)", L"Vorlage 2"}) SendMessageW(E.f_mode, CB_ADDSTRING, 0, LPARAM(t));
    SendMessageW(E.f_mode, CB_SETCURSEL, 0, 0);
    E.f_form = make(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, F_FORM);
    for (int i = 0; i < Bm98FormationDoc::kFormations; ++i) {
        const std::wstring t = std::to_wstring(i + 1) + L"  –  " + widen(Bm98FormationDoc::formation_name(i));
        SendMessageW(E.f_form, CB_ADDSTRING, 0, LPARAM(t.c_str()));
    }
    SendMessageW(E.f_form, CB_SETCURSEL, 0, 0);
    E.f_canvas = make(L"EddiExtraCanvas", L"", WS_BORDER, F_CANVAS);
    E.f_list = make_list(F_LIST, {{L"Spieler", 70}, {L"X", 50}, {L"Y", 50}, {L"Attr. 1", 55}, {L"Attr. 2", 55}, {L"Attr. 3", 55}, {L"Attr. 4", 55}});
    E.f_info = make(L"STATIC", L"", SS_LEFT, F_INFO);
    E.f_lx = make(L"STATIC", L"X  /  Y  /  Attribute 1 bis 4", SS_LEFT, F_LX);
    E.f_x = make(L"EDIT", L"", ES_AUTOHSCROLL | WS_BORDER | WS_TABSTOP | ES_NUMBER, F_X);
    E.f_y = make(L"EDIT", L"", ES_AUTOHSCROLL | WS_BORDER | WS_TABSTOP | ES_NUMBER, F_Y);
    for (int k = 0; k < 4; ++k) E.f_a[k] = make(L"EDIT", L"", ES_AUTOHSCROLL | WS_BORDER | WS_TABSTOP | ES_NUMBER, F_A0 + k);
    E.f_apply = make(L"BUTTON", L"Übernehmen", BS_PUSHBUTTON | WS_TABSTOP, F_APPLY);
    E.f_reset = make(L"BUTTON", L"Formation auf Original", BS_PUSHBUTTON | WS_TABSTOP, F_RESET);
    extra_show(-1);
}

void extra_show(int page) {
    if (page < 9 || page > 11) E.last_page = -1;
    auto vis = [](std::initializer_list<HWND> v, bool on) {
        for (HWND h : v) ShowWindow(h, on ? SW_SHOW : SW_HIDE);
    };
    vis({E.r_clubs, E.r_fields, E.r_info, E.r_label, E.r_edit, E.r_apply}, page == 9);
    vis({E.p_list, E.p_canvas, E.p_info, E.p_lx, E.p_ly, E.p_ld, E.p_x, E.p_y, E.p_d, E.p_apply, E.p_export, E.p_import, E.p_logo, E.p_reset}, page == 10);
    vis({E.f_mode, E.f_form, E.f_canvas, E.f_list, E.f_info, E.f_lx, E.f_x, E.f_y, E.f_a[0], E.f_a[1], E.f_a[2], E.f_a[3], E.f_apply, E.f_reset}, page == 11);
}

void extra_layout(int page, int x, int y, int w, int h) {
    if (page >= 9 && page <= 11 && page != E.last_page) extra_page_changed(page);
    if (page == 9) {
        const int lw = S(330);
        MoveWindow(E.r_info, x, y, w, S(36), TRUE);
        MoveWindow(E.r_clubs, x, y + S(40), lw, h - S(40), TRUE);
        MoveWindow(E.r_fields, x + lw + S(8), y + S(40), w - lw - S(8), h - S(40) - S(36), TRUE);
        MoveWindow(E.r_label, x + lw + S(8), y + h - S(28), S(120), S(20), TRUE);
        MoveWindow(E.r_edit, x + lw + S(132), y + h - S(31), S(120), S(24), TRUE);
        MoveWindow(E.r_apply, x + lw + S(262), y + h - S(33), S(110), S(28), TRUE);
    } else if (page == 10) {
        MoveWindow(E.p_list, x, y, S(250), S(160), TRUE);
        const int cw = std::min(w - S(270), S(560)), ch = std::min(h - S(30), S(380));
        MoveWindow(E.p_canvas, x + S(262), y, cw, ch, TRUE);
        MoveWindow(E.p_info, x + S(262), y + ch + S(6), w - S(262), S(22), TRUE);
        int yy = y + S(176);
        MoveWindow(E.p_lx, x, yy + S(3), S(90), S(20), TRUE);
        MoveWindow(E.p_x, x + S(92), yy, S(50), S(24), TRUE);
        MoveWindow(E.p_ly, x + S(150), yy + S(3), S(14), S(20), TRUE);
        MoveWindow(E.p_y, x + S(166), yy, S(50), S(24), TRUE);
        yy += S(30);
        MoveWindow(E.p_ld, x, yy + S(3), S(140), S(20), TRUE);
        MoveWindow(E.p_d, x + S(144), yy, S(50), S(24), TRUE);
        MoveWindow(E.p_apply, x + S(204), yy - S(2), S(100), S(28), TRUE);
        yy += S(40);
        MoveWindow(E.p_export, x, yy, S(170), S(28), TRUE);
        MoveWindow(E.p_import, x, yy + S(34), S(170), S(28), TRUE);
        MoveWindow(E.p_logo, x, yy + S(68), S(190), S(28), TRUE);
        MoveWindow(E.p_reset, x, yy + S(102), S(130), S(28), TRUE);
    } else if (page == 11) {
        MoveWindow(E.f_mode, x, y, S(220), S(200), TRUE);
        MoveWindow(E.f_form, x + S(230), y, S(200), S(300), TRUE);
        MoveWindow(E.f_reset, x + S(440), y - S(1), S(190), S(26), TRUE);
        MoveWindow(E.f_canvas, x, y + S(32), w - S(430), h - S(32) - S(40), TRUE);
        const int rx = x + w - S(420);
        MoveWindow(E.f_list, rx, y + S(32), S(420), S(260), TRUE);
        MoveWindow(E.f_lx, rx, y + S(300), S(300), S(20), TRUE);
        MoveWindow(E.f_x, rx, y + S(324), S(56), S(24), TRUE);
        MoveWindow(E.f_y, rx + S(62), y + S(324), S(56), S(24), TRUE);
        for (int k = 0; k < 4; ++k) MoveWindow(E.f_a[k], rx + S(124 + 54 * k), y + S(324), S(50), S(24), TRUE);
        MoveWindow(E.f_apply, rx, y + S(356), S(110), S(28), TRUE);
        MoveWindow(E.f_info, x, y + h - S(34), w, S(34), TRUE);
    }
}

void extra_page_changed(int page) {
    E.last_page = page;
    if (page == 9) rec_refresh_source();
    else if (page == 10) ptr_refresh();
    else if (page == 11) form_refresh();
}

bool extra_command(int id, int code) {
    if (id < kExtraIdFirst || id > kExtraIdLast) return false;
    switch (id) {
    case R_APPLY: rec_apply(); break;
    case P_APPLY: case P_EXPORT: case P_IMPORT: case P_LOGO: case P_RESET: ptr_command(id); break;
    case F_APPLY: form_apply(); break;
    case F_RESET:
        if (E.fm) {
            E.fm->reset_formation(f_mode(), f_form());
            form_refresh();
            changed();
        }
        break;
    case F_MODE: case F_FORM:
        if (code == CBN_SELCHANGE) form_refresh();
        break;
    }
    return true;
}

bool extra_notify(NMHDR* nm, LPARAM l, LRESULT& result) {
    (void)result;
    if (nm->idFrom < size_t(kExtraIdFirst) || nm->idFrom > size_t(kExtraIdLast)) return false;
    if (nm->code == LVN_GETDISPINFOW) {
        auto* di = reinterpret_cast<NMLVDISPINFOW*>(l);
        if (!(di->item.mask & LVIF_TEXT)) return true;
        const size_t r = size_t(di->item.iItem);
        const int c = di->item.iSubItem;
        std::wstring t;
        if (nm->hwndFrom == E.r_clubs && E.rec && E.rec->available()) {
            t = c == 0 ? std::to_wstring(r) : c == 1 ? widen(E.rec->club_name(r)) : std::to_wstring(E.rec->points(r));
        } else if (nm->hwndFrom == E.r_fields && E.rec && E.rec->available() && r < Bm98RecordsDoc::fields().size()) {
            const auto& f = Bm98RecordsDoc::fields()[r];
            t = c == 0 ? widen(f.group) : c == 1 ? widen(f.label) : (E.r_club >= 0 ? std::to_wstring(E.rec->get(size_t(E.r_club), r)) : L"");
        } else if (nm->hwndFrom == E.p_list && E.ptr && r < E.ptr->count()) {
            t = c == 0 ? widen(E.ptr->name(r)) : c == 1 ? std::to_wstring(E.ptr->width(r)) + L" x " + std::to_wstring(E.ptr->height(r)) : std::to_wstring(E.ptr->frames(r));
            if (c == 0 && E.ptr->changed(r)) t += L" *";
        } else if (nm->hwndFrom == E.f_list && E.fm && r < size_t(Bm98FormationDoc::kPlayers)) {
            const int m = f_mode(), f = f_form();
            if (c == 0) t = std::to_wstring(r + 1) + (r == 0 ? L" (Tor)" : L"");
            else if (c == 1) t = std::to_wstring(E.fm->x(m, f, int(r)));
            else if (c == 2) t = std::to_wstring(E.fm->y(m, f, int(r)));
            else t = std::to_wstring(E.fm->attr(m, f, c - 3, int(r)));
        }
        wcsncpy_s(di->item.pszText, size_t(di->item.cchTextMax), t.c_str(), _TRUNCATE);
        return true;
    }
    if (nm->code == LVN_ITEMCHANGED) {
        auto* lv = reinterpret_cast<NMLISTVIEW*>(l);
        if (!((lv->uChanged & LVIF_STATE) && (lv->uNewState & LVIS_SELECTED))) return true;
        if (nm->hwndFrom == E.r_clubs) {
            E.r_club = lv->iItem;
            InvalidateRect(E.r_fields, nullptr, TRUE);
            rec_select_field(E.r_field);
        } else if (nm->hwndFrom == E.r_fields) {
            rec_select_field(lv->iItem);
        } else if (nm->hwndFrom == E.p_list) {
            ptr_select(lv->iItem);
        } else if (nm->hwndFrom == E.f_list) {
            E.f_player = lv->iItem;
            form_fill_edits();
            InvalidateRect(E.f_canvas, nullptr, FALSE);
        }
        return true;
    }
    return false;
}

bool extra_dirty() { return (E.ptr && E.ptr->dirty()) || (E.fm && E.fm->dirty()); }

bool extra_save(std::string& message) {
    bool ok = true;
    if (E.ptr && E.ptr->dirty()) {
        ok = E.ptr->save() && ok;
        message += E.ptr->status() + "  ";
    }
    if (E.fm && E.fm->dirty()) {
        ok = E.fm->save() && ok;
        message += E.fm->status() + "  ";
    }
    return ok;
}

} // namespace eddi::ui
