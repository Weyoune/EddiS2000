// SPDX-License-Identifier: GPL-3.0-only
#pragma once
// The common window frame of all EddiS2000 editors, modelled on the OpenEM editor: menu bar (Datei, Bearbeiten, Ansicht, Hilfe), a flat toolbar (Rückgängig,
// Wiederholen, Speichern and page tools), a fixed-width tab strip, the page area and a two-part status bar. Every game window (BMH, BM97/98, BMP) uses it, so
// menus, shortcuts, close handling and the look are the same everywhere. The pages stay in the window's own code: they are children of `main` and are laid out
// by the window in the rectangle `content()`.
#include <windows.h>

#include <functional>
#include <string>
#include <vector>

namespace eddi::ui {

// ---- helpers shared by all windows ---------------------------------------------------------------------------------------
std::wstring widen(const std::string& utf8);
std::string narrow(const std::wstring& w);
std::wstring get_text(HWND edit);
int get_int(HWND edit, int def = -1);
std::wstring file_dialog(HWND owner, bool save, const wchar_t* filter, const wchar_t* defext, const std::wstring& name, const std::wstring& dir = L"");
constexpr COLORREF kPanelDark = RGB(58, 60, 64);   // background of picture and edit areas (as in the OpenEM editor)
void paint_bgra(HDC dc, const std::vector<uint8_t>& bgra, int w, int h, int zoom);   // BGRA pixels, scaled by an integer zoom
int px(HWND window, int value96);                  // scales a 96 dpi pixel size to the DPI of the window

// ---- command ids of the common menu ---------------------------------------------------------------------------------------
enum : int {
    CMD_SAVE = 9001, CMD_DISCARD, CMD_EXIT, CMD_UNDO, CMD_REDO, CMD_ZOOM_IN, CMD_ZOOM_OUT, CMD_NEXT_TAB, CMD_PREV_TAB, CMD_DOCS, CMD_ABOUT,
    CMD_USER = 9100,   // first id a window may use for its own menu/toolbar commands
};

struct MenuItem {
    int id;
    std::wstring text;                  // with accelerator text after a tab, e.g. L"Bild &exportieren…\tStrg+E"
    int menu;                           // 0 Datei, 1 Bearbeiten, 2 Ansicht (items are appended before the common ones where it makes sense)
};
struct ToolItem {
    int id;
    std::wstring text;
    bool check = false;                 // toggle button
};

struct Hooks {
    std::function<void()> layout;                                   // place the page controls inside content()
    std::function<void(int)> page_changed;                          // after the tab changed
    std::function<bool(int id)> command;                            // own commands and control notifications (WM_COMMAND); true = handled
    std::function<bool(HWND, UINT, WPARAM, LPARAM, LRESULT&)> message;   // all other messages (WM_NOTIFY, WM_HSCROLL, WM_TIMER ...); true = handled
    std::function<bool()> dirty;                                    // unsaved changes anywhere
    std::function<bool()> save;                                     // save everything that is dirty; false if something failed
    std::function<void()> discard;                                  // reload from disk
    std::function<bool()> can_undo, can_redo;
    std::function<void()> undo, redo;
};

struct Options {
    std::wstring window_class;          // unique class name
    std::wstring title;                 // e.g. L"EddiS2000"
    std::wstring game;                  // e.g. L"Bundesliga Manager Professional"
    std::vector<std::wstring> pages;    // tab captions
    std::vector<MenuItem> menu_items;   // window specific menu items
    std::vector<ToolItem> tools;        // window specific toolbar buttons (after Speichern)
    int width = 1180, height = 780;
};

class Shell {
public:
    HWND main{}, toolbar{}, tab{}, status{};
    HFONT font{};
    bool create(HINSTANCE inst, const Options& options, Hooks hooks);
    int run(int show_cmd);              // message loop with the common accelerators; returns the exit code
    RECT content() const;               // client area below the tabs and above the status bar
    int page() const;
    void set_page(int index);
    void set_status(const std::string& utf8);       // left part of the status bar
    void set_info(const std::wstring& text);        // right part (zoom, selection ...)
    void refresh();                                 // title (with * when dirty) and the enabled state of toolbar buttons and menu items
    void check_tool(int id, bool on);               // toggle state of a window toolbar button
    void enable_tool(int id, bool on);

    Hooks hooks;
    Options options;
    HINSTANCE inst{};
    HMENU menu{};
};

} // namespace eddi::ui
