// SPDX-License-Identifier: GPL-3.0-only
// Tests of the BMH asset editors against the real game folder (argument): images, palette, sounds.
// Everything is copied to a temp folder first.
#include <cstdio>
#include <filesystem>

#include "editor/bmh_assets.hpp"

namespace fs = std::filesystem;
static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

static int run(int argc, char** argv);
int main(int argc, char** argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    try {
        return run(argc, argv);
    } catch (const std::exception& e) {
        std::printf("EXCEPTION: %s\n", e.what());
        return 2;
    }
}
static int run(int argc, char** argv) {
    if (argc < 2 || !fs::exists(fs::path(argv[1]) / "M3PC.COL")) {
        std::printf("bmh_assets_tests skipped\n");
        return 0;
    }
    fs::path src = argv[1], tmp = fs::temp_directory_path() / "eddi_bmh_assets_test";
    fs::remove_all(tmp);
    fs::create_directories(tmp / "KB");
    fs::create_directories(tmp / "W");
    fs::create_directories(tmp / "S");
    fs::copy_file(src / "M3PC.COL", tmp / "M3PC.COL");
    for (const char* n : {"12.VGA", "128.VGA", "131.VGA", "41.VGA", "5.VGA"})
        if (fs::exists(src / "KB" / n)) fs::copy_file(src / "KB" / n, tmp / "KB" / n);
    for (const char* n : {"2000", "2001", "2002", "2003"})
        if (fs::exists(src / "S" / n)) fs::copy_file(src / "S" / n, tmp / "S" / n);

    // every picture of the game decodes and re-encodes to the same pixels (and the embedded palette stays)
    size_t images = 0, with_pal = 0;
    for (const char* dir : {"KB", "W"})
        for (auto& e : fs::directory_iterator(src / dir)) {
            std::string ext = e.path().extension().string();
            for (char& c : ext) c = char(std::toupper((unsigned char)c));
            std::string stem = e.path().stem().string();
            if (ext != ".VGA" || stem.empty() || !std::isdigit((unsigned char)stem[0]) || stem.find(' ') != std::string::npos) continue;
            auto raw = em::read_file(e.path());
            bmh::VgaFile f;
            try { f = bmh::decode_bmh_vga(raw); } catch (const std::exception& ex) { std::printf("decode %s: %s\n", e.path().string().c_str(), ex.what()); ++failures; continue; }
            ++images;
            with_pal += f.has_palette;
            auto enc = bmh::encode_bmh_vga(f.image, f.has_palette ? &f.palette : nullptr);
            auto g = bmh::decode_bmh_vga(enc);
            CHECK(g.image.pixels == f.image.pixels && g.image.width == f.image.width && g.has_palette == f.has_palette && g.palette == f.palette);
        }
    std::printf("   %zu images, %zu with own palette\n", images, with_pal);
    CHECK(images > 80);

    // palette document
    eddi::BmhPaletteDoc pal(tmp);
    CHECK(pal.load());
    CHECK(pal.set(5, 10, 20, 30) && pal.dirty());
    CHECK(!pal.set(5, 64, 0, 0));
    CHECK(pal.save());
    eddi::BmhPaletteDoc pal2(tmp);
    CHECK(pal2.load() && pal2.colors().raw[15] == 10 && pal2.colors().raw[16] == 20 && pal2.colors().raw[17] == 30);
    CHECK(fs::exists(tmp / "M3PC.COL.bak"));

    // image document: draw, undo, save, reload; embedded palette is kept
    eddi::BmhImageDoc img(tmp, &pal2);
    CHECK(img.entries().size() >= 3);
    CHECK(img.open("KB/12.VGA"));
    auto before = img.image();
    img.begin_stroke();
    img.rect(1, 1, 5, 5, 200, true);
    img.line(0, 0, 9, 9, 100);
    CHECK(img.dirty() && img.image().at(3, 3) == 100 || img.image().at(2, 3) == 200);
    CHECK(img.undo() && img.image().pixels == before.pixels);
    CHECK(img.redo());
    img.begin_stroke();
    img.flood(10, 10, 7);
    CHECK(img.save());
    auto want = img.image();
    eddi::BmhImageDoc img2(tmp, &pal2);
    CHECK(img2.open("KB/12.VGA") && img2.image().pixels == want.pixels);
    CHECK(fs::exists(tmp / "KB" / "12.VGA.bak"));
    if (fs::exists(tmp / "KB" / "128.VGA")) {
        CHECK(img2.open("KB/128.VGA"));
        auto p0 = img2.image();
        img2.begin_stroke();
        img2.put(3, 3, (uint8_t)(p0.at(3, 3) ^ 1));
        CHECK(img2.save());
        auto raw = em::read_file(tmp / "KB" / "128.VGA");
        CHECK(bmh::decode_bmh_vga(raw).has_palette);
    }
    // import with colour mapping
    CHECK(img.import_bgra(std::vector<uint8_t>(size_t(img.image().width) * img.image().height * 4, 255).data(), img.image().width, img.image().height, false));
    CHECK(!img.import_bgra(std::vector<uint8_t>(16, 0).data(), 2, 2, false));
    auto exp = img.export_bgra();
    CHECK(exp.size() == img.image().pixels.size() * 4);

    // sound banks: unchanged re-encoding is byte-identical, a replaced sample survives save + reload
    for (const char* n : {"2000", "2001", "2002", "2003"}) {
        if (!fs::exists(src / "S" / n)) continue;
        auto raw = em::read_file(src / "S" / n);
        auto bank = bmh::decode_sound_bank(raw);
        std::printf("   bank %s: %zu samples, contiguous=%d\n", n, bank.samples.size(), int(bank.contiguous));
        if (bank.contiguous) CHECK(bmh::encode_sound_bank(bank) == raw);
    }
    eddi::BmhSoundDoc snd(tmp);
    CHECK(snd.load());
    auto list = snd.entries();
    CHECK(!list.empty());
    // find a bank that can be edited and import a shorter sound
    for (const auto& e : list) {
        bmh::SoundSample s;
        s.rate = (uint16_t)e.rate;
        s.pcm.assign(200, 128);
        for (size_t i = 0; i < s.pcm.size(); ++i) s.pcm[i] = uint8_t(128 + (i % 20) * 4);
        auto wav = bmh::make_wav(s);
        auto back = bmh::pcm_from_wav(wav, s.rate);
        CHECK(back.size() == s.pcm.size() && back == s.pcm);
        if (!snd.editable(0)) break;
        CHECK(snd.import_wav(e.bank, e.index, wav));
        CHECK(snd.dirty() && snd.save());
        eddi::BmhSoundDoc again(tmp);
        CHECK(again.load());
        bool found = false;
        for (const auto& f : again.entries())
            if (f.bank == e.bank && f.index == e.index) { found = true; CHECK(f.length == 200); }
        CHECK(found);
        CHECK(fs::exists(tmp / "S" / (e.bank + ".bak")));
        break;
    }
    fs::remove_all(tmp);
    std::printf(failures ? "%d failures\n" : "bmh assets tests ok\n", failures);
    return failures ? 1 : 0;
}
