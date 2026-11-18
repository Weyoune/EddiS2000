// SPDX-License-Identifier: GPL-3.0-only
#pragma once
// Goal scenes of Bundesliga Manager Professional (TORE\*.T, *.V ...; see formats/bmp_tore.hpp): list, frames and objects, rendering with the game's
// pictures (PIC 26 pitch, 27 sprite sheet, 29 goal frames), editing and safe saving. No user interface.
#include <filesystem>
#include <string>
#include <vector>

#include "editor/bmp_pic_doc.hpp"
#include "formats/bmp_tore.hpp"

namespace eddi {

class BmpSceneDoc {
public:
    explicit BmpSceneDoc(const std::filesystem::path& game_folder) : dir_(game_folder / "TORE") {}
    static constexpr int kCanvasW = 320, kCanvasH = 112, kWindowW = 182, kWindowH = 96, kCellW = 12, kCellH = 11;

    bool load();
    bool save();                          // writes the changed scenes (one-time .bak each); the result is parsed again before the file is replaced
    bool dirty() const;
    size_t count() const { return files_.size(); }
    const std::string& name(size_t i) const { return files_.at(i).name; }         // "2.T", "2.VE" ...
    std::string description(size_t i) const;                                       // German: "Tor", "Chance vergeben", "Elfmeter", "Scherz"
    bool readable(size_t i);
    bool changed(size_t i) const;

    const bmp::Scene& scene(size_t i);                                             // the scene (decoded on demand)
    bmp::Scene& edit(size_t i);                                                    // for edits: the caller must call touch(i) afterwards
    void reset(size_t i);
    // edit helpers (return false for values out of range)
    bool set_object(size_t i, size_t frame, size_t j, int x, int y, int sprite);
    bool set_camera(size_t i, size_t frame, int cx, int cy);
    bool set_sound(size_t i, size_t k, int frame);                                 // frame index or 255 = never
    bool duplicate_frame(size_t i, size_t frame);                                  // inserts a copy behind `frame`
    bool delete_frame(size_t i, size_t frame);
    bool set_author(size_t i, const std::string& text);                            // up to 20 characters (game charset)

    // Renders a frame into the 320 x 112 canvas of the game (palette indices, 0 = transparent in sprites). `pics` supplies PIC 26, 27 and 29.
    // Returns an empty vector if one of the pictures is missing.
    std::vector<uint8_t> render(size_t i, size_t frame, BmpPicDoc& pics);
    // The rectangle an object covers on the canvas (for hit tests): x, y, w, h
    static void object_rect(const bmp::SceneObject& o, int& x, int& y, int& w, int& h);
    const std::string& status() const { return status_; }

private:
    struct File {
        std::filesystem::path path;
        std::string name;
        bool tried = false, ok = false;
        bmp::Scene scene, orig;
        bmp::Bytes original_bytes;
    };
    bool ensure(size_t i);
    std::filesystem::path dir_;
    std::vector<File> files_;
    std::string status_;
};

} // namespace eddi
