// SPDX-License-Identifier: GPL-3.0-only
#pragma once
// Line-up templates of Bundesliga Manager 97/98 (DATEN\M3.DAT, 2112 bytes; no user interface). The game copies the file into the four manager
// states. Layout (OpenBM98 formats.md): 1408 bytes of coordinates, 704 bytes of attributes; two modes with eight formations of eleven players each.
//   coordinates: record = mode * 704 + formation * 88: eleven i32 X, then at +44 eleven i32 Y (X 0..331 from the own goal line, Y 0..178 across the field)
//   attributes:  record = 1408 + mode * 352 + formation * 44: four layers of eleven u8 (field * 11 + player); the meaning of the four layers is not known
// Mode 0 holds the eight classic formations (4-4-2, 4-3-3, 3-5-2, 5-3-2, 4-5-1, 3-4-3, 5-4-1, 4-2-4), mode 1 a second set of positions of which the last formation is empty.
#include <filesystem>
#include <string>

#include "formats/binary.hpp"

namespace eddi {

class Bm98FormationDoc {
public:
    explicit Bm98FormationDoc(const std::filesystem::path& game_folder) : file_(game_folder / "DATEN" / "M3.DAT") {}
    static constexpr int kModes = 2, kFormations = 8, kPlayers = 11, kLayers = 4, kMaxX = 331 + 20, kMaxY = 178;
    static const char* formation_name(int f);
    bool load();
    bool save();   // safe_write with one-time .bak
    void revert() { data_ = orig_; }
    bool dirty() const { return data_ != orig_; }
    int x(int mode, int f, int p) const;
    int y(int mode, int f, int p) const;
    bool set_xy(int mode, int f, int p, int x, int y);   // clamped to the field
    int attr(int mode, int f, int layer, int p) const;
    bool set_attr(int mode, int f, int layer, int p, int v);
    bool empty(int mode, int f) const;                   // all coordinates and attributes zero (unused formation)
    void reset_formation(int mode, int f);
    const std::string& status() const { return status_; }

private:
    std::filesystem::path file_;
    em::Bytes orig_, data_;
    std::string status_;
    static size_t xo(int mode, int f, int p) { return size_t(mode) * 704 + size_t(f) * 88 + size_t(p) * 4; }
    static size_t ao(int mode, int f, int layer, int p) { return 1408 + size_t(mode) * 352 + size_t(f) * 44 + size_t(layer) * 11 + size_t(p); }
    int32_t rd(size_t at) const;
    void wr(size_t at, int32_t v);
};

} // namespace eddi
