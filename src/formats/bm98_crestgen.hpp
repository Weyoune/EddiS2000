// SPDX-License-Identifier: GPL-3.0-only
#pragma once
// Generator for the club crests of Bundesliga Manager 97/98 from one logo (RGBA, e.g. a PNG with transparency or a rendered SVG).
//
// Where a crest lives in the game (BM98.EXE; crest number n = M3D word & 0x1FF, checked on the pictures):
//   WAPPEN\Wnn.ALL    3584 x 56 strip = 64 frames of 56 x 56: the rotating crest of the desk (sub_49834D). Measured on all 108 files: the logo is
//                     fitted into a 54 x 54 box (aspect kept, centred) and turns as a slab about 6 pixels thick with a bright silver edge;
//                     frame 8 lies left of the middle, frame 16 is edge-on, and frame 16 + k is the mirror image of frame 16 - k, so the back
//                     side shows the logo mirrored (Dresden is an exception); background = key colour. WAPPEN.IMG picture n = frame 0 of Wn.
//   WAPPEN\nnnT.ALL   256 x 256 background crest of the desk (sub_497E84), logo fitted into the square, key colour 0x07E0.
//   GRAFIK\WAPICONS.ALL  atlas 624 x 120 of 24 x 24 icons (26 per row)
//   WAPPEN\WAPPEN.IMG    131 crests 56 x 56, each as RGB555 then RGB565
//   wap_sup.bin, lomemwap.img  caches written by the game (low memory mode); they hold the old crests and must be deleted after a change.
#include <cstdint>
#include <vector>

namespace bm98 {

struct Rgba {
    int w = 0, h = 0;
    std::vector<uint8_t> px;  // BGRA, straight (not premultiplied) alpha, row after row
    Rgba() = default;
    Rgba(int w_, int h_) : w(w_), h(h_), px(size_t(w_) * size_t(h_) * 4, 0) {}
    uint8_t* at(int x, int y) { return &px[(size_t(y) * size_t(w) + size_t(x)) * 4]; }
    const uint8_t* at(int x, int y) const { return &px[(size_t(y) * size_t(w) + size_t(x)) * 4]; }
};

// Cuts the picture to the box around the pixels with alpha >= 128 (a picture without any stays as it is).
Rgba crop_to_content(const Rgba& in);
// Scales with the area average (alpha weighted) and puts the result, aspect kept, in the middle of a canvas_w x canvas_h picture;
// the longer side of the content is box_w / box_h at most.
Rgba fit_in_box(const Rgba& in, int box_w, int box_h, int canvas_w, int canvas_h);

struct SpinParams {
    double box = 54;            // largest size of the logo in the 56 x 56 frame
    double half_thickness = 3;  // half the thickness of the slab in frame pixels
    double distance = 100;      // camera distance in pixels (perspective); large = almost orthogonal
    double edge_r = 240, edge_g = 242, edge_b = 247;  // colour of the edge of the slab
    double gloss = 0;           // 0..1 strength of a glint that sweeps over the face while it turns
    bool mirror_back = true;    // true: the back side shows the logo mirrored (like a real coin; measured in most original strips); false: unmirrored
    int frames = 64;            // pictures of one full turn
    int size = 56;              // width and height of a picture (the pointer of the game uses 32)
    int samples = 3;            // samples per pixel side (anti-aliasing)
};
// frames x 56 x 56 pictures; pixels outside the slab have alpha 0 (the writer turns them into the key colour)
std::vector<Rgba> spin_frames(const Rgba& logo, const SpinParams& p = {});

// Colour conversions; alpha < 128 becomes `key`, an opaque pixel that would equal `key` is moved one step
uint16_t to_rgb565(const uint8_t bgra[4], uint16_t key);
uint16_t to_rgb555(const uint8_t bgra[4], uint16_t key);

} // namespace bm98
