// SPDX-License-Identifier: GPL-3.0-only
#pragma once
// Fonts of Bundesliga Manager Professional. The game has no font files: three 1-bit proportional fonts (micro4 6 px, flow 8 px, newbold 16 px) are compiled into
// BMP.EXE (BMMAIN.EXE), see docs/re/font.md of the port "bundesliga-manager-rs". The executable is EXEPACK-compressed; glyph bits are patched directly in the
// packed file where EXEPACK stored them as plain bytes (formats/bmp_exe.hpp), so the file size does not change. A glyph whose bytes lie in a packed
// "fill" run cannot be edited. Widths and glyph positions stay as they are. No user interface.
#include <filesystem>
#include <string>
#include <vector>

#include "formats/bmp_exe.hpp"

namespace eddi {

class BmpFontDoc {
public:
    explicit BmpFontDoc(const std::filesystem::path& game_folder) : folder_(game_folder) {}
    static constexpr int kFirst = 0x20, kLast = 0x7e, kGlyphs = 95;

    bool load();                     // BMP.EXE or BMMAIN.EXE in the game folder
    bool save();                     // one-time .bak, the packed file is unpacked again and compared before it replaces the original
    bool dirty() const { return dirty_; }
    void revert() { load(); }
    size_t count() const { return fonts_.size(); }
    const std::string& name(size_t f) const { return fonts_.at(f).name; }       // "micro4", "flow", "newbold"
    int height(size_t f) const { return fonts_.at(f).height; }
    int descent(size_t f) const { return fonts_.at(f).descent; }
    int width(size_t f, int ch) const;                                           // glyph width in pixels (advance)
    bool pixel(size_t f, int ch, int x, int y) const;
    bool glyph_editable(size_t f, int ch) const;                                 // all bytes of the glyph can be patched
    int shared_with(size_t f, int ch) const;                                     // another character that uses the same glyph (-1 if none)
    bool set_pixel(size_t f, int ch, int x, int y, bool on);
    int glyph_address(size_t f, int ch) const { return fonts_.at(f).ptr.at(size_t(ch - kFirst)); }
    const std::string& status() const { return status_; }
    static std::string char_label(int ch);                                       // "A", "[ (Ä)" ...

private:
    struct Font {
        std::string name;
        int height = 0, descent = 0;
        std::vector<int> ptr;   // near pointers (inside the graphics segment) of the 95 glyphs
    };
    std::filesystem::path folder_, exe_;
    bmp::ExePack pack_;
    bmp::Bytes orig_packed_;
    std::vector<Font> fonts_;
    bool dirty_ = false;
    std::string status_;
    size_t glyph_at(size_t f, int ch) const;   // image offset of the glyph (its width byte)
};

} // namespace eddi
