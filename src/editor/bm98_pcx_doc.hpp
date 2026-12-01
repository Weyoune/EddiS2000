// SPDX-License-Identifier: GPL-3.0-only
#pragma once
// Manager portraits of Bundesliga Manager 97/98 (MANAGER\M01.PCX ...): standard ZSoft PCX, 8 bit, one plane, RLE, 256 colour palette
// behind the data (marker 0x0C). A picture can be exported as BGRA, and replaced from BGRA pixels (scaled to the size of the original
// and reduced to the palette of the file). Nothing but the pixel data changes: the header and the palette are written back as read.
// No user interface.
#include <filesystem>
#include <string>
#include <vector>

#include "formats/binary.hpp"

namespace eddi {

struct PcxImage {
    int width = 0, height = 0;
    em::Bytes header;               // the 128 header bytes as read
    std::vector<uint8_t> palette;   // 768 bytes RGB
    std::vector<uint8_t> pixels;    // width * height palette indices
};

PcxImage decode_pcx(const em::Bytes& file);          // throws em::FormatError
em::Bytes encode_pcx(const PcxImage& img);

class Bm98PcxDoc {
public:
    explicit Bm98PcxDoc(const std::filesystem::path& game_folder) : dir_(game_folder / "MANAGER") {}
    bool load();                                    // scans MANAGER\*.PCX
    bool save();                                    // writes the changed pictures (one-time .bak each)
    bool dirty() const;
    size_t count() const { return names_.size(); }
    const std::string& name(size_t i) const { return names_.at(i); }
    int width(size_t i) const { return imgs_.at(i).width; }
    int height(size_t i) const { return imgs_.at(i).height; }
    const std::vector<uint8_t>& palette(size_t i) const { return imgs_.at(i).palette; }   // 768 bytes RGB
    bool changed(size_t i) const { return imgs_.at(i).pixels != orig_.at(i).pixels; }
    std::vector<uint8_t> export_bgra(size_t i) const;
    bool import_bgra(size_t i, const uint8_t* bgra, int w, int h);
    void reset(size_t i) { imgs_.at(i) = orig_.at(i); }
    const std::string& status() const { return status_; }

private:
    std::filesystem::path dir_;
    std::vector<std::string> names_;
    std::vector<PcxImage> imgs_, orig_;
    std::string status_;
};

} // namespace eddi
