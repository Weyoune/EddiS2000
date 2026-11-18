// SPDX-License-Identifier: GPL-3.0-only
#pragma once
// Document logic of the BMH asset editors (no user interface):
//   BmhImageDoc    KB\*.VGA and W\*.VGA pictures: pixels with undo/redo, palette choice, import/export
//   BmhPaletteDoc  M3PC.COL, the 256-colour palette of the game
//   BmhSoundDoc    sound banks S\2000..2003: sample list, WAV export and import
// The front end redraws when revision() changes. Files get a one-time .bak before the first overwrite.
#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "formats/bmh_vga.hpp"

namespace eddi {

struct ImageEntry {
    std::string rel;  // "KB/12.VGA"
    int width = 0, height = 0;
    bool has_palette = false;
};

enum class PaletteSource { Auto, Standard, Kb128, Kb131 };

class BmhPaletteDoc {
public:
    explicit BmhPaletteDoc(const std::filesystem::path& folder) : file_(folder / "M3PC.COL") {}
    bool load();
    bool save();
    void revert() { load(); }
    bool dirty() const { return dirty_; }
    unsigned revision() const { return revision_; }
    const std::string& status() const { return status_; }
    const bmh::Colors& colors() const { return colors_; }
    // channels 0..63 (6-bit DAC values)
    bool set(int index, int r, int g, int b);

private:
    std::filesystem::path file_;
    bmh::Colors colors_;
    bmh::Bytes original_;
    bool dirty_ = false;
    unsigned revision_ = 0;
    std::string status_;
};

class BmhImageDoc {
public:
    explicit BmhImageDoc(const std::filesystem::path& folder, const BmhPaletteDoc* standard) : folder_(folder), standard_(standard) {}

    // All readable .VGA files of KB and W (cached after the first call)
    const std::vector<ImageEntry>& entries();

    bool open(const std::string& rel);  // false and status() on failure
    bool is_open() const { return !rel_.empty(); }
    const std::string& current() const { return rel_; }
    const bmh::Image& image() const { return image_; }
    bool save();
    void revert();
    bool dirty() const { return dirty_; }
    unsigned revision() const { return revision_; }
    const std::string& status() const { return status_; }

    // Palette: embedded palettes and the rule of the original (KB40-46,48 use KB128's, KB47 KB131's)
    void set_palette_source(PaletteSource s) { source_ = s; revision_++; }
    PaletteSource palette_source() const { return source_; }
    std::array<uint8_t, 3> color8(int index) const;  // RGB for display (cached)
    const std::array<std::array<uint8_t, 3>, 256>& palette8() const;
    bool uses_embedded_palette() const;

    // Editing. A stroke is one undo step: begin_stroke(), then any number of draw calls.
    void begin_stroke();
    void put(int x, int y, uint8_t c);
    void line(int x0, int y0, int x1, int y1, uint8_t c);
    void rect(int x0, int y0, int x1, int y1, uint8_t c, bool filled);
    void flood(int x, int y, uint8_t c);
    bool undo();
    bool redo();
    bool can_undo() const { return !undo_.empty(); }
    bool can_redo() const { return !redo_.empty(); }

    // Import: BGRA pixels (alpha < 128 -> colour 0). The size must match unless `resize` is set.
    bool import_bgra(const uint8_t* bgra, int w, int h, bool resize);
    // Export as BGRA, 4 bytes per pixel
    std::vector<uint8_t> export_bgra() const;

private:
    std::filesystem::path folder_;
    const BmhPaletteDoc* standard_;
    std::vector<ImageEntry> entries_;
    bool scanned_ = false;
    std::string rel_;
    bmh::VgaFile file_;
    bmh::Image image_;
    std::vector<bmh::Image> undo_, redo_;
    bool dirty_ = false;
    unsigned revision_ = 0;
    std::string status_;
    PaletteSource source_ = PaletteSource::Auto;
    mutable std::array<std::array<uint8_t, 3>, 256> cache_{};
    mutable bool cache_ok_ = false;
    mutable unsigned cache_rev_ = 0;
    mutable std::string cache_rel_;
    mutable PaletteSource cache_src_ = PaletteSource::Auto;

    std::array<uint8_t, 3> color8_uncached(int index) const;
    bool read_palette_of(const std::string& rel, std::array<uint8_t, 768>& out) const;
    void touch() { dirty_ = true; revision_++; }
};

struct SoundEntry {
    std::string bank;  // "2000"
    size_t index = 0;
    int rate = 0;
    size_t length = 0;  // bytes = samples (8 bit)
};

class BmhSoundDoc {
public:
    explicit BmhSoundDoc(const std::filesystem::path& folder) : folder_(folder) {}
    bool load();
    bool save();  // writes every changed bank
    void revert() { load(); }
    bool dirty() const;
    unsigned revision() const { return revision_; }
    const std::string& status() const { return status_; }

    std::vector<SoundEntry> entries() const;
    bool editable(size_t bank) const { return bank < banks_.size() && banks_[bank].bank.contiguous; }
    size_t bank_count() const { return banks_.size(); }
    bmh::Bytes wav(const std::string& bank, size_t index) const;
    bool import_wav(const std::string& bank, size_t index, const bmh::Bytes& wav);

private:
    struct Entry {
        std::string name;
        bmh::SoundBank bank;
        bool dirty = false;
    };
    std::filesystem::path folder_;
    std::vector<Entry> banks_;
    unsigned revision_ = 0;
    std::string status_;
    bool fail(const std::string& why) { status_ = why; return false; }
    int find(const std::string& name) const;
};

} // namespace eddi
