// SPDX-License-Identifier: GPL-3.0-only
#include "editor/bm98_formation_doc.hpp"

#include <algorithm>

#include "core/safe_write.hpp"

namespace fs = std::filesystem;

namespace eddi {

const char* Bm98FormationDoc::formation_name(int f) {
    static const char* n[8] = {"4-4-2", "4-3-3", "3-5-2", "5-3-2", "4-5-1", "3-4-3", "5-4-1", "4-2-4"};
    return n[std::clamp(f, 0, 7)];
}

bool Bm98FormationDoc::load() {
    std::error_code ec;
    if (!fs::is_regular_file(file_, ec)) { status_ = "DATEN\\M3.DAT gibt es nicht"; return false; }
    orig_ = em::read_file(file_);
    if (orig_.size() != 2112) { status_ = "M3.DAT hat nicht die erwartete Größe (2112 Byte)"; orig_.clear(); data_.clear(); return false; }
    data_ = orig_;
    status_ = "M3.DAT geladen";
    return true;
}

bool Bm98FormationDoc::save() {
    if (data_.size() != 2112) return false;
    if (data_ == orig_) return true;
    safe_write(file_, data_);
    orig_ = data_;
    status_ = "M3.DAT gespeichert";
    return true;
}

int32_t Bm98FormationDoc::rd(size_t at) const {
    return int32_t(uint32_t(data_[at] | data_[at + 1] << 8 | data_[at + 2] << 16 | uint32_t(data_[at + 3]) << 24));
}

void Bm98FormationDoc::wr(size_t at, int32_t v) {
    for (int k = 0; k < 4; ++k) data_[at + size_t(k)] = uint8_t(uint32_t(v) >> (8 * k));
}

int Bm98FormationDoc::x(int mode, int f, int p) const { return data_.empty() ? 0 : rd(xo(mode, f, p)); }
int Bm98FormationDoc::y(int mode, int f, int p) const { return data_.empty() ? 0 : rd(xo(mode, f, p) + 44); }

bool Bm98FormationDoc::set_xy(int mode, int f, int p, int x, int y) {
    if (data_.empty() || mode < 0 || mode >= kModes || f < 0 || f >= kFormations || p < 0 || p >= kPlayers) return false;
    wr(xo(mode, f, p), std::clamp(x, 0, kMaxX));
    wr(xo(mode, f, p) + 44, std::clamp(y, 0, kMaxY));
    return true;
}

int Bm98FormationDoc::attr(int mode, int f, int layer, int p) const { return data_.empty() ? 0 : data_[ao(mode, f, layer, p)]; }

bool Bm98FormationDoc::set_attr(int mode, int f, int layer, int p, int v) {
    if (data_.empty() || mode < 0 || mode >= kModes || f < 0 || f >= kFormations || layer < 0 || layer >= kLayers || p < 0 || p >= kPlayers || v < 0 || v > 255) return false;
    data_[ao(mode, f, layer, p)] = uint8_t(v);
    return true;
}

bool Bm98FormationDoc::empty(int mode, int f) const {
    if (data_.empty()) return true;
    for (size_t i = 0; i < 88; ++i)
        if (data_[size_t(mode) * 704 + size_t(f) * 88 + i]) return false;
    for (size_t i = 0; i < 44; ++i)
        if (data_[1408 + size_t(mode) * 352 + size_t(f) * 44 + i]) return false;
    return true;
}

void Bm98FormationDoc::reset_formation(int mode, int f) {
    if (orig_.size() != 2112) return;
    for (size_t i = 0; i < 88; ++i) data_[size_t(mode) * 704 + size_t(f) * 88 + i] = orig_[size_t(mode) * 704 + size_t(f) * 88 + i];
    for (size_t i = 0; i < 44; ++i) data_[1408 + size_t(mode) * 352 + size_t(f) * 44 + i] = orig_[1408 + size_t(mode) * 352 + size_t(f) * 44 + i];
}

} // namespace eddi
