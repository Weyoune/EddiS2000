// SPDX-License-Identifier: GPL-3.0-only
#pragma once
// ALLF picture files of Bundesliga Manager 97/98: the coats of arms (WAPPEN\*.ALL, packed 256 x 256), the icon sheets (FASTGFX\*.ALL) and
// the picture files in GRAFIK\*.ALL (see formats/bm98_allf.hpp for the format). Pictures are decoded when they are first needed. An
// edit changes the RGB565 image and derives the RGB555 copy from it (the game keeps both and shows the one that fits the display); a
// changed image that was packed in the file is packed again. The colour 0x07E0 (pure green) is the key colour the game treats as
// transparent. Pictures with only an 8 bit image, and ALPHA overlays whose size is not known, are shown but not edited. In the overlays (IMAG: 8 bit alpha plane plus RGB555 and RGB565 colour) an edit changes the two colour planes; the alpha plane stays. No user interface.
#include <filesystem>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "formats/bm98_allf.hpp"

namespace eddi {

class Bm98AllDoc {
public:
    explicit Bm98AllDoc(const std::filesystem::path& game_folder) : root_(game_folder) {}
    static const std::vector<std::string>& folders();      // "WAPPEN", "FASTGFX", "GRAFIK" (ALLF files named .ALL or .IMG), "GRAFIK (Überlagerungen)" = ALPHA<n>.IMG (IMAG)
    static constexpr uint16_t kKey = 0x07E0;

    bool load(size_t folder);                                // lists the ALLF files of a folder (pictures are decoded later)
    bool save();                                             // writes the changed files (one-time .bak each)
    bool dirty() const;
    size_t count() const { return files_.size(); }
    const std::string& name(size_t i) const { return files_.at(i).name; }
    int width(size_t i) const { return files_.at(i).w; }
    int height(size_t i) const { return files_.at(i).h; }
    bool readable(size_t i);                                 // false if the picture cannot be decoded
    bool editable(size_t i);                                 // has a 16 bit image
    bool size_known(size_t i) const { return files_.at(i).size_known; }
    bool changed(size_t i) const;
    std::vector<uint8_t> export_bgra(size_t i);              // key colour gets alpha 0
    bool import_bgra(size_t i, const uint8_t* bgra, int w, int h);  // alpha < 128 becomes the key colour
    void reset(size_t i);
    const std::string& status() const { return status_; }

private:
    struct File {
        std::filesystem::path path;
        std::string name;
        int w = 0, h = 0;
        bool tried = false, ok = false;
        std::unique_ptr<bm98::AllfPicture> pic;
        std::unique_ptr<bm98::ImagPicture> imag;   // ALPHA<n>.IMG (IMAG) instead of an ALLF picture
        bool imag_kind = false, size_known = true;
        bm98::Bytes original;  // the file as read, to write the changed file against
        // pictures stored raw inside a container file (HAND, KARTEN, SPKO0, STADION, SPPIC.BIN): RGB565 at off16, RGB555 copy at off15 (-1 = none)
        bool raw_item = false;
        bool key0 = false;    // transparent = colour 0 (small crests of WAPPEN.IMG)
        bool eight = false;   // 8 bit levels (alpha masks) instead of RGB565
        int container = -1;
        size_t off16 = 0;
        long off15 = -1;
    };
    struct Container {
        std::filesystem::path path;
        bm98::Bytes data, orig;      // the file, or for an IMAG container its unpacked data
        bool imag = false;           // packed IMAG file (ALPHA0, 50, 51): written back with encode_imag
        bm98::ImagPicture tmpl;
        bm98::Bytes file_bytes;
    };
    bool ensure(size_t i);
    bool load_raw(size_t folder);
    std::vector<Container> containers_;
    std::filesystem::path root_;
    std::vector<File> files_;
    std::string status_;
};

} // namespace eddi
