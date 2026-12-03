// SPDX-License-Identifier: GPL-3.0-only
// Tests of the crest wizard against a real BM97/98 folder (argument): cut-out, rebuilt crests, all places written consistently.
#include <cmath>
#include <cstdio>
#include <fstream>
#include <filesystem>

#include "editor/bm98_crest_doc.hpp"
#include "editor/bm98_db_doc.hpp"
#include "formats/bm98_allf.hpp"
#include "formats/binary.hpp"

namespace fs = std::filesystem;
static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

int main(int argc, char** argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    if (argc < 2 || !fs::exists(fs::path(argv[1]) / "WAPPEN" / "W15.ALL")) {
        std::printf("bm98_crest_tests skipped\n");
        return 0;
    }
    const fs::path src = argv[1];
    fs::path w = fs::temp_directory_path() / "eddi_bm98_crest";
    fs::remove_all(w);
    fs::create_directories(w / "WAPPEN");
    fs::create_directories(w / "GRAFIK");
    for (const char* n : {"W15.ALL", "015T.ALL", "W16.ALL", "WAPPEN.IMG"}) fs::copy_file(src / "WAPPEN" / n, w / "WAPPEN" / n);
    fs::copy_file(src / "GRAFIK" / "WAPICONS.ALL", w / "GRAFIK" / "WAPICONS.ALL");

    // a test logo without transparency: a red disc with a yellow ring on a light grey background
    bm98::Rgba img(120, 100);
    for (int y = 0; y < 100; ++y)
        for (int x = 0; x < 120; ++x) {
            const double d = std::hypot(x - 60.0, y - 50.0);
            uint8_t* p = img.at(x, y);
            const bool ring = d > 36 && d <= 42, disc = d <= 36;
            p[0] = disc ? 40 : ring ? 0 : 230, p[1] = disc ? 40 : ring ? 200 : 230, p[2] = disc ? 200 : ring ? 255 : 230, p[3] = 255;
        }
    eddi::Bm98CrestDoc d;
    CHECK(d.set_source(img) && !d.had_alpha());
    auto cut = d.cutout();
    CHECK(cut.at(0, 0)[3] == 0 && cut.at(60, 50)[3] == 255);          // background removed, disc kept
    CHECK(cut.at(60, 12)[3] == 255);                                  // the yellow ring is not mistaken for background
    d.wand(60, 50, 10);                                                // magic wand removes the disc
    CHECK(d.cutout().at(60, 50)[3] == 0);
    d.undo();
    CHECK(d.cutout().at(60, 50)[3] == 255);
    d.begin_stroke();
    d.brush(60, 50, 5, true);
    CHECK(d.cutout().at(60, 50)[3] == 0 && d.cutout().at(60, 70)[3] == 255);
    d.brush(60, 50, 5, false);
    CHECK(d.cutout().at(60, 50)[3] == 255);

    // frames: the front view fills the box, the middle of the turn is a thin edge, the back view looks like the front
    auto fr = d.frames();
    CHECK(fr.size() == 64);
    auto width = [&](size_t i) { int a = 99, b = -1; for (int y = 0; y < 56; ++y) for (int x = 0; x < 56; ++x) if (fr[i].at(x, y)[3] >= 128) a = std::min(a, x), b = std::max(b, x); return b - a + 1; };
    std::printf("   widths frame 0 / 8 / 16 / 24 / 32: %d %d %d %d %d\n", width(0), width(8), width(16), width(24), width(32));
    CHECK(width(0) >= 50 && width(0) <= 56 && width(16) <= 12 && width(16) >= 3 && width(32) >= 50 && width(8) > width(16) && width(8) < width(0));

    // writing: all places, consistently; the 56 x 56 crest of WAPPEN.IMG is the first frame of the strip
    auto before_other = em::read_file(w / "WAPPEN" / "W16.ALL");
    auto r = d.apply(w, 15);
    CHECK(r.ok && r.written.size() == 4);
    CHECK(em::read_file(w / "WAPPEN" / "W16.ALL") == before_other);
    auto strip = bm98::decode_allf(em::read_file(w / "WAPPEN" / "W15.ALL"));
    auto img_data = em::read_file(w / "WAPPEN" / "WAPPEN.IMG");
    size_t diff = 0, opaque = 0;
    for (int y = 0; y < 56; ++y)
        for (int x = 0; x < 56; ++x) {
            const size_t so = (size_t(y) * 3584 + size_t(x)) * 2, io = 15 * 12544 + 6272 + (size_t(y) * 56 + size_t(x)) * 2;
            const unsigned a = strip.rgb565.pixels[so] | strip.rgb565.pixels[so + 1] << 8, b = img_data[io] | img_data[io + 1] << 8;
            const unsigned key = strip.rgb565.pixels[0] | strip.rgb565.pixels[1] << 8;
            if (a != key) ++opaque;
            if ((a == key) != (b == 0)) ++diff;
        }
    CHECK(opaque > 1000 && diff == 0);
    auto big = bm98::decode_allf(em::read_file(w / "WAPPEN" / "015T.ALL"));
    CHECK(big.width == 256 && big.height == 256);
    // the other pictures of WAPPEN.IMG stay as they were
    auto orig_img = em::read_file(src / "WAPPEN" / "WAPPEN.IMG");
    size_t outside = 0;
    for (size_t i = 0; i < orig_img.size(); ++i)
        if (orig_img[i] != img_data[i]) outside += i < 15 * 12544 || i >= 16 * 12544;
    CHECK(outside == 0);
    CHECK(fs::exists(w / "WAPPEN" / "W15.ALL.bak"));
    // caches written by the game are found and removed
    { std::ofstream(w / "wap_sup.bin") << "x"; std::ofstream(w / "lomemwap.img") << "x"; }
    CHECK(eddi::Bm98CrestDoc::caches(w).size() == 2 && eddi::Bm98CrestDoc::remove_caches(w) == 2 && eddi::Bm98CrestDoc::caches(w).empty());
    // a crest number without files (400): the wizard creates W400.ALL and 400T.ALL from the existing ones as format template
    r = d.apply(w, 400);
    CHECK(r.ok && fs::exists(w / "WAPPEN" / "W400.ALL") && fs::exists(w / "WAPPEN" / "400T.ALL"));
    CHECK(eddi::Bm98CrestDoc::crest_numbers(w).size() == 3);

    // assigning a crest number to a club is stored in M3D.MAN and survives save and reload; flag clubs refuse it
    if (fs::exists(src / "DATEN" / "M3D.MAN")) {
        fs::create_directories(w / "DATEN");
        fs::copy_file(src / "DATEN" / "M3D.MAN", w / "DATEN" / "M3D.MAN");
        eddi::Bm98DbDoc db(w);
        CHECK(db.load());
        const int old1 = db.crest_number(1), old0 = db.crest_number(0);
        CHECK(old0 >= 0 && !db.set_crest_number(100, 5) && !db.set_crest_number(0, 512));
        CHECK(db.set_crest_number(0, 400) && db.dirty() && db.crest_number(0) == 400 && db.crest_number(1) == old1);
        CHECK(db.save());
        eddi::Bm98DbDoc db2(w);
        CHECK(db2.load() && db2.crest_number(0) == 400 && db2.crest_number(1) == old1 && db2.crest_number(100) == -1);
        CHECK(eddi::Bm98CrestDoc::club_names(w).count(400) == 1);
    }
    fs::remove_all(w);
    std::printf(failures ? "%d failures\n" : "bm98 crest tests ok\n", failures);
    return failures ? 1 : 0;
}
