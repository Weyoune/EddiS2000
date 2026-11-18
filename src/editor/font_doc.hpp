// SPDX-License-Identifier: GPL-3.0-only
#pragma once
// Document logic of the font editors, for Bundesliga Manager Hattrick (F\BMH2.FNT, F\BMH3.FNT) and the Eishockey Manager
// (three fonts built into EM.EXE: mini, flow, newbold). A font is a list of glyphs; each glyph is a black/white bitmap of
// `width x height` pixels. Only pixels (and in BMH the advance of a character) are edited; glyph widths and the layout of
// the files stay as they are, so a font file or EM.EXE keeps its size. No user interface.
//   BMH   docs/formats/FNT.md (OpenBMH): 28 byte header (Amiga TextFont), 1 bpp strip bitmap, CharLoc, CharSpace.
//   EM    EM.EXE 1bbf:2214 (OpenEM src/ui/classic_font.cpp): table 1bbf:06cd of face headers, 96 glyphs (chars 32..127),
//         each glyph = width byte + rows of (width + 7) / 8 bytes.
#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "formats/binary.hpp"

namespace eddi {

struct FontGlyph {
    int width = 0;    // pixels
    int advance = 0;  // pixels the pen moves after the glyph
    std::vector<uint8_t> px;  // width * height, 0 or 1, row by row
};

struct FontFace {
    std::string name;
    int height = 0, baseline = 0;
    int first_char = 32;           // character code of glyph 0
    bool has_replacement = false;  // the last glyph is the replacement for unknown characters (BMH)
    bool advance_editable = false;
    std::string note;              // shown to the user, e.g. why a face cannot be edited
    std::vector<FontGlyph> glyphs;
};

struct FontBitmap {
    int w = 0, h = 0;
    std::vector<uint8_t> px;
};

class FontDoc {
public:
    virtual ~FontDoc() = default;
    const std::vector<FontFace>& faces() const { return faces_; }

    // The character a glyph stands for ("A", "ä" for the ISO 646-DE slot of the game, "Ersatz" ...)
    std::string glyph_label(size_t face, size_t glyph) const;

    // Editing; begin_stroke() starts one undo step for the glyph, the setters return false if nothing changed or the
    // arguments are out of range.
    void begin_stroke(size_t face, size_t glyph);
    bool set_pixel(size_t face, size_t glyph, int x, int y, bool on);
    bool set_advance(size_t face, size_t glyph, int advance);
    bool clear_glyph(size_t face, size_t glyph);
    bool paste_glyph(size_t face, size_t glyph, const FontGlyph& from);  // pixels are cut or padded to the width of the target
    bool undo();
    bool redo();
    bool can_undo() const { return !undo_.empty(); }
    bool can_redo() const { return !redo_.empty(); }

    // Text as the game would set it: glyph indexes of a UTF-8 string, and the picture of it
    virtual std::vector<size_t> map_text(size_t face, const std::string& utf8) const = 0;
    FontBitmap render(size_t face, const std::string& utf8) const;

    virtual bool save() = 0;  // writes the changed files (first time with .bak)
    virtual void revert() = 0;
    bool dirty() const { return dirty_; }
    unsigned revision() const { return revision_; }
    const std::string& status() const { return status_; }
    virtual std::string kind() const = 0;  // "BMH" or "EM"

protected:
    std::vector<FontFace> faces_;
    bool dirty_ = false;
    unsigned revision_ = 0;
    std::string status_;
    struct Snap {
        size_t face, glyph;
        FontGlyph g;
    };
    std::vector<Snap> undo_, redo_;
    void touch() { dirty_ = true; revision_++; }
    void reset_undo() { undo_.clear(); redo_.clear(); }
};

class BmhFontDoc : public FontDoc {
public:
    explicit BmhFontDoc(const std::filesystem::path& game_folder) : folder_(game_folder) {}
    bool load();
    bool save() override;
    void revert() override { load(); }
    std::vector<size_t> map_text(size_t face, const std::string& utf8) const override;
    std::string kind() const override { return "BMH"; }

private:
    struct Raw {
        std::string file;   // "BMH2.FNT"
        em::Bytes bytes;
        size_t bitmap_at = 0, loc_at = 0, spc_at = 0;
        int modulo = 0;
        bool has_spacing = false;
        bool dirty = false;
    };
    std::filesystem::path folder_;
    std::vector<Raw> raw_;
};

class EmFontDoc : public FontDoc {
public:
    explicit EmFontDoc(const std::filesystem::path& game_folder) : folder_(game_folder) {}
    bool load();
    bool save() override;
    void revert() override { load(); }
    std::vector<size_t> map_text(size_t face, const std::string& utf8) const override;
    std::string kind() const override { return "EM"; }

private:
    std::filesystem::path folder_, exe_;
    em::Bytes bytes_;
    std::array<uint8_t, 256> mapping_{};
    std::vector<std::vector<size_t>> offsets_;  // per face: file offset of every glyph
};

} // namespace eddi
