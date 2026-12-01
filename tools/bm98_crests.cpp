// SPDX-License-Identifier: GPL-3.0-only
// Command line helper for the BM97/98 crest files (analysis and the rotating-crest generator).
//   bm98_crests dump <file.ALL> <out.ppm>      writes the RGB565 image of an ALLF file as a binary PPM (key colour 0x07E0 -> magenta)
#include <cstdio>
#include <cstring>
#include <string>

#include <algorithm>
#include <cmath>
#include <filesystem>

#include "formats/bm98_allf.hpp"
#include "editor/bm98_crest_doc.hpp"
#include "editor/svg_util.hpp"
#include "editor/wic_util.hpp"
#include "formats/bm98_crestgen.hpp"

int main(int argc, char** argv) {
    try {
        // spin-test <BM98 folder> [distance] [half thickness]: rebuilds every WAPPEN\Wnn.ALL strip from its own first frame and compares with the original
        if (argc >= 3 && !std::strcmp(argv[1], "spin-test")) {
            bm98::SpinParams sp;
            if (argc >= 4) sp.distance = std::atof(argv[3]);
            if (argc >= 5) sp.half_thickness = std::atof(argv[4]);
            if (argc >= 6) sp.samples = std::atoi(argv[5]);
            double iou_sum = 0, col_sum = 0, w_iou = 0;
            int files = 0;
            for (auto& e : std::filesystem::directory_iterator(std::filesystem::path(argv[2]) / "WAPPEN")) {
                const std::string n = e.path().filename().string();
                if (n.size() < 7 || n[0] != 'W' || !std::isdigit((unsigned char)n[1]) || e.path().extension() != ".ALL") continue;
                auto pic = bm98::decode_allf(em::read_file(e.path()));
                if (pic.width != 3584 || pic.height != 56) continue;
                const auto& px = pic.rgb565.pixels;
                auto get = [&](int fr, int x, int y) { const size_t o = (size_t(y) * 3584 + size_t(fr) * 56 + size_t(x)) * 2; return unsigned(px[o] | (px[o + 1] << 8)); };
                const unsigned key = get(0, 0, 0);
                auto rgb = [](unsigned v, int* c) { c[0] = (v >> 11 & 31) * 255 / 31; c[1] = (v >> 5 & 63) * 255 / 63; c[2] = (v & 31) * 255 / 31; };
                bm98::Rgba logo(56, 56);
                for (int y = 0; y < 56; ++y)
                    for (int x = 0; x < 56; ++x) {
                        unsigned v = get(0, x, y);
                        int c[3];
                        rgb(v, c);
                        uint8_t* d = logo.at(x, y);
                        d[0] = uint8_t(c[2]), d[1] = uint8_t(c[1]), d[2] = uint8_t(c[0]), d[3] = v == key ? 0 : 255;
                    }
                auto frames = bm98::spin_frames(logo, sp);
                double iou = 0, col = 0;
                for (int fr = 0; fr < 64; ++fr) {
                    long inter = 0, uni = 0;
                    double err = 0;
                    long both = 0;
                    for (int y = 0; y < 56; ++y)
                        for (int x = 0; x < 56; ++x) {
                            const unsigned v = get(fr, x, y);
                            const bool a = v != key, b = frames[size_t(fr)].at(x, y)[3] >= 128;
                            inter += a && b, uni += a || b;
                            if (a && b) {
                                int c[3];
                                rgb(v, c);
                                const uint8_t* d = frames[size_t(fr)].at(x, y);
                                err += (std::abs(c[0] - d[2]) + std::abs(c[1] - d[1]) + std::abs(c[2] - d[0])) / 3.0, ++both;
                            }
                        }
                    iou += uni ? double(inter) / double(uni) : 1;
                    col += both ? err / double(both) : 0;
                }
                iou /= 64, col /= 64;
                iou_sum += iou, col_sum += col, ++files;
                if (argc >= 7) std::printf("%s iou %.3f colour %.1f\n", n.c_str(), iou, col);
            }
            std::printf("%d files: silhouette IoU %.3f, colour error %.1f (distance %.0f, half thickness %.1f)\n", files, iou_sum / files, col_sum / files, sp.distance, sp.half_thickness);
            (void)w_iou;
            return 0;
        }
        // spin-dump <W file> <out.ppm> [distance] [half thickness]: generated strip from the file's own first frame (key colour = 0,250,0)
        if (argc >= 4 && !std::strcmp(argv[1], "spin-dump")) {
            bm98::SpinParams sp;
            if (argc >= 5) sp.distance = std::atof(argv[4]);
            if (argc >= 6) sp.half_thickness = std::atof(argv[5]);
            auto pic = bm98::decode_allf(em::read_file(argv[2]));
            const auto& px = pic.rgb565.pixels;
            auto get = [&](int x, int y) { const size_t o = (size_t(y) * 3584 + size_t(x)) * 2; return unsigned(px[o] | (px[o + 1] << 8)); };
            const unsigned key = get(0, 0);
            bm98::Rgba logo(56, 56);
            for (int y = 0; y < 56; ++y)
                for (int x = 0; x < 56; ++x) {
                    const unsigned v = get(x, y);
                    uint8_t* d = logo.at(x, y);
                    d[0] = uint8_t((v & 31) * 255 / 31), d[1] = uint8_t((v >> 5 & 63) * 255 / 63), d[2] = uint8_t((v >> 11 & 31) * 255 / 31), d[3] = v == key ? 0 : 255;
                }
            auto frames = bm98::spin_frames(logo, sp);
            FILE* f = std::fopen(argv[3], "wb");
            std::fputs("P6\n3584 56\n255\n", f);
            for (int y = 0; y < 56; ++y)
                for (int fr = 0; fr < 64; ++fr)
                    for (int x = 0; x < 56; ++x) {
                        const uint8_t* d = frames[size_t(fr)].at(x, y);
                        unsigned char c[3] = {d[2], d[1], d[0]};
                        if (d[3] < 128) c[0] = 0, c[1] = 250, c[2] = 0;
                        std::fwrite(c, 1, 3, f);
                    }
            std::fclose(f);
            return 0;
        }
        // build <logo png/svg> <out.png> [thickness] [perspective]: preview sheet (cut-out, 64 frames in 8 rows, 256 crest, icon)
        // apply <logo png/svg> <game folder> <crest number> [thickness]: writes all crest files of the game folder
        if (argc >= 4 && (!std::strcmp(argv[1], "build") || !std::strcmp(argv[1], "apply"))) {
            CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
            std::wstring wp(argv[2], argv[2] + std::strlen(argv[2]));
            bm98::Rgba logo;
            std::string why;
            if (!eddi::ui::load_logo_file(wp, logo, &why)) { std::printf("error: %s\n", why.c_str()); return 1; }
            eddi::Bm98CrestDoc doc;
            doc.set_source(logo);
            std::printf("logo %d x %d, transparency in the file: %s\n", logo.w, logo.h, doc.had_alpha() ? "yes" : "no (cut out automatically)");
            if (!std::strcmp(argv[1], "apply")) {
                if (argc >= 6) doc.s.thickness = std::atof(argv[5]);
                auto r = doc.apply(argv[3], std::atoi(argv[4]));
                std::printf("%s\n", r.message.c_str());
                for (auto& n : r.written) std::printf("  %s\n", n.c_str());
                return r.ok ? 0 : 1;
            }
            if (argc >= 5) doc.s.thickness = std::atof(argv[4]);
            if (argc >= 6) doc.s.perspective = std::atof(argv[5]);
            auto frames = doc.frames();
            const int cell = 112, cols = 8, rows = 8 + 3;   // 64 frames at 2x, then the 256 crest (half size) and the icon (4x)
            std::vector<uint8_t> sheet(size_t(cell * cols) * size_t(cell * rows) * 4, 0);
            auto blit = [&](const bm98::Rgba& im, int ox, int oy, int sc) {
                for (int y = 0; y < im.h * sc; ++y)
                    for (int x = 0; x < im.w * sc; ++x) {
                        const uint8_t* p = im.at(x / sc, y / sc);
                        const int dx = ox + x, dy = oy + y;
                        if (dx >= cell * cols || dy >= cell * rows) continue;
                        uint8_t* d = &sheet[(size_t(dy) * size_t(cell * cols) + size_t(dx)) * 4];
                        const int chk = ((dx / 8 + dy / 8) & 1) ? 200 : 160;   // checkerboard shows the transparency
                        for (int c = 0; c < 3; ++c) d[c] = uint8_t((p[c] * p[3] + chk * (255 - p[3])) / 255);
                        d[3] = 255;
                    }
            };
            for (int i = 0; i < 64; ++i) blit(frames[size_t(i)], (i % cols) * cell + 0, (i / cols) * cell, 2);
            bm98::Rgba big = doc.crest256();
            bm98::Rgba half(128, 128);
            for (int y = 0; y < 128; ++y) for (int x = 0; x < 128; ++x) std::copy_n(big.at(x * 2, y * 2), 4, half.at(x, y));
            blit(half, 0, 8 * cell, 1);
            blit(doc.icon24(), 140, 8 * cell, 4);
            blit(doc.cutout(), 280, 8 * cell, 1);
            const bool ok = eddi::ui::wic_save_png(std::wstring(argv[3], argv[3] + std::strlen(argv[3])), sheet, cell * cols, cell * rows);
            std::printf("%s\n", ok ? "sheet written" : "could not write the sheet");
            return ok ? 0 : 1;
        }
        if (argc >= 3 && !std::strcmp(argv[1], "names")) {   // names <game folder>: crest number -> clubs
            for (auto& kv : eddi::Bm98CrestDoc::club_names(argv[2])) std::printf("%d  %s\n", kv.first, kv.second.c_str());
            return 0;
        }
        if (argc >= 4 && !std::strcmp(argv[1], "dump")) {
            auto pic = bm98::decode_allf(em::read_file(argv[2]));
            FILE* f = std::fopen(argv[3], "wb");
            std::fprintf(f, "P6\n%d %d\n255\n", pic.width, pic.height);
            const auto& px = pic.rgb565.pixels;
            for (size_t i = 0; i < size_t(pic.width) * pic.height; ++i) {
                unsigned v = px[2 * i] | (px[2 * i + 1] << 8);
                unsigned char c[3] = {(unsigned char)((v >> 11 & 31) * 255 / 31), (unsigned char)((v >> 5 & 63) * 255 / 63), (unsigned char)((v & 31) * 255 / 31)};
                if (v == 0x07E0) c[0] = 255, c[1] = 0, c[2] = 255;
                std::fwrite(c, 1, 3, f);
            }
            std::fclose(f);
            std::printf("%d x %d\n", pic.width, pic.height);
            return 0;
        }
    } catch (const std::exception& e) {
        std::printf("error: %s\n", e.what());
        return 1;
    }
    std::printf("usage: bm98_crests dump <file.ALL> <out.ppm>\n");
    return 2;
}
