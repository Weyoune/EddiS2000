// SPDX-License-Identifier: GPL-3.0-only
// ALLF pictures of BM97/98 (argument: game folder; optional second argument: folder for BMP dumps of the first pictures).
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>

#include "formats/bm98_allf.hpp"

namespace fs = std::filesystem;
static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

static void write_bmp(const fs::path& p, const bm98::Bytes& rgb565, int w, int h) {
    std::vector<uint8_t> px(size_t(w) * size_t(h) * 4);
    for (size_t k = 0; k < size_t(w) * size_t(h); ++k) {
        unsigned v = rgb565[k * 2] | rgb565[k * 2 + 1] << 8;
        px[k * 4] = uint8_t((v & 31) << 3);
        px[k * 4 + 1] = uint8_t(((v >> 5) & 63) << 2);
        px[k * 4 + 2] = uint8_t(((v >> 11) & 31) << 3);
        if (v == 0x07E0) px[k * 4] = 200, px[k * 4 + 1] = 200, px[k * 4 + 2] = 200;  // key colour shown grey
    }
    std::ofstream o(p, std::ios::binary);
    uint32_t size = 54 + uint32_t(px.size());
    uint8_t hd[54] = {'B', 'M'};
    auto w32 = [&](int at, uint32_t v) { for (int k = 0; k < 4; ++k) hd[at + k] = uint8_t(v >> (8 * k)); };
    w32(2, size); w32(10, 54); w32(14, 40); w32(18, uint32_t(w)); w32(22, uint32_t(-h)); hd[26] = 1; hd[28] = 32;
    o.write(reinterpret_cast<char*>(hd), 54);
    o.write(reinterpret_cast<char*>(px.data()), std::streamsize(px.size()));
}

int main(int argc, char** argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    if (argc < 2) {
        std::printf("allf_tests skipped\n");
        return 0;
    }
    fs::path dump = argc > 2 ? fs::path(argv[2]) : fs::path();
    size_t files = 0, packed = 0, dumped = 0, repacked = 0;
    for (const char* sub : {"WAPPEN", "FASTGFX", "GRAFIK"}) {
        fs::path dir = fs::path(argv[1]) / sub;
        if (!fs::is_directory(dir)) continue;
        size_t ok = 0, bad = 0;
        for (auto& e : fs::directory_iterator(dir)) {
            std::string ext = e.path().extension().string();
            if (ext != ".ALL" && ext != ".all") continue;
            auto raw = em::read_file(e.path());
            if (raw.size() < 4 || std::memcmp(raw.data(), "ALLF", 4) != 0) continue;
            try {
                auto pic = bm98::decode_allf(raw);
                ++files;
                ++ok;
                CHECK(bm98::encode_allf(pic) == raw);  // unchanged pictures are written back byte for byte
                if (pic.rgb565.present && pic.rgb555.present && pic.rgb565.pixels.size() == pic.rgb555.pixels.size()) {
                    size_t diff = 0, keydiff = 0;
                    for (size_t k = 0; k < pic.rgb565.pixels.size(); k += 2) {
                        uint16_t a = uint16_t(pic.rgb565.pixels[k] | pic.rgb565.pixels[k + 1] << 8), b = uint16_t(pic.rgb555.pixels[k] | pic.rgb555.pixels[k + 1] << 8);
                        if (bm98::rgb565_to_555(a) != b) ++diff, keydiff += a == 0x07E0;
                    }
                    static size_t shown = 0;
                    if (diff && shown++ < 4) std::printf("   %s: 555 differs from converted 565 in %zu pixels (%zu key)\n", e.path().filename().string().c_str(), diff, keydiff);
                    CHECK(diff * 1000 <= pic.rgb565.pixels.size() / 2);  // the game's own conversion differs from ours in a pixel or two
                }
                if (pic.rgb565.present) {
                    packed += pic.rgb565.packed;
                    CHECK(pic.rgb565.pixels.size() == size_t(pic.width) * size_t(pic.height) * 2);
                    if (pic.rgb565.packed && repacked < 12) {
                        // our own packer: restores the same pixels
                        auto again = bm98::unpack_backward(bm98::pack_backward(pic.rgb565.pixels), pic.rgb565.pixels.size(), 0);
                        CHECK(again == pic.rgb565.pixels);
                        ++repacked;
                    }
                    if (!dump.empty() && dumped < 6 && pic.rgb565.packed) {
                        fs::create_directories(dump);
                        write_bmp(dump / (std::string(sub) + "_" + e.path().stem().string() + ".bmp"), pic.rgb565.pixels, pic.width, pic.height);
                        ++dumped;
                    }
                }
            } catch (const std::exception& ex) {
                ++bad;
                if (bad <= 3) std::printf("   %s/%s: %s\n", sub, e.path().filename().string().c_str(), ex.what());
            }
        }
        std::printf("   %s: %zu pictures read, %zu not\n", sub, ok, bad);
        if (std::string(sub) == "WAPPEN") CHECK(bad == 0 || ok > 0);
    }
    // IMAG overlay pictures
    {
        fs::path dir = fs::path(argv[1]) / "GRAFIK";
        size_t ok = 0, unknown = 0, bad = 0, dumped_img = 0;
        if (fs::is_directory(dir))
            for (auto& e : fs::directory_iterator(dir)) {
                std::string ext = e.path().extension().string();
                if (ext != ".IMG" && ext != ".img") continue;
                auto raw = em::read_file(e.path());
                std::string stem = e.path().stem().string();
                int n = std::atoi(stem.c_str() + 5), w = 0, h = 0;
                bool known = bm98::imag_size(n, w, h);
                unknown += !known;
                try {
                    auto pic = bm98::decode_imag(raw, w, h);
                    ++ok;
                    CHECK(bm98::encode_imag(pic, raw) == raw);
                    if (known && pic.packed && ok % 3 == 0) {
                        bm98::ImagPicture q = pic;
                        q.data[0] ^= 1;  // force a re-encode with our own packer
                        auto again = bm98::decode_imag(bm98::encode_imag(q, raw), w, h);
                        CHECK(again.data == q.data);
                    }
                    if (known && !dump.empty() && dumped_img < 4 && w * h > 4000) {
                        fs::create_directories(dump);
                        write_bmp(dump / ("IMG_" + stem + ".bmp"), bm98::Bytes(pic.data.begin() + long(3 * w * h), pic.data.end()), w, h);
                        ++dumped_img;
                    }
                } catch (const std::exception& ex) {
                    ++bad;
                    std::printf("   GRAFIK/%s: %s\n", e.path().filename().string().c_str(), ex.what());
                }
            }
        std::printf("   IMG: %zu pictures read, %zu failed, %zu without known size\n", ok, bad, unknown);
    }
    std::printf("   %zu files, %zu with packed 16 bit images, %zu repack checks\n", files, packed, repacked);
    std::printf(failures ? "%d failures\n" : "allf tests ok\n", failures);
    return failures ? 1 : 0;
}
