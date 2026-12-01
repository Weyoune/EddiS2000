// SPDX-License-Identifier: GPL-3.0-only
// Tests of the club records, the mouse pointers and the line-up templates of BM97/98 (arguments: game folder, savegame game.97).
#include <cstdio>
#include <filesystem>

#include "editor/bm98_formation_doc.hpp"
#include "editor/bm98_ptr_doc.hpp"
#include "editor/bm98_records_doc.hpp"
#include "editor/bm98_save_doc.hpp"

namespace fs = std::filesystem;
static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

int main(int argc, char** argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    if (argc < 2 || !fs::exists(fs::path(argv[1]) / "DATEN" / "M3.DAT")) {
        std::printf("bm98_extra_tests skipped\n");
        return 0;
    }
    const fs::path src = argv[1];
    fs::path w = fs::temp_directory_path() / "eddi_bm98_extra";
    fs::remove_all(w);
    fs::create_directories(w / "DATEN");
    fs::create_directories(w / "PTR");
    fs::copy_file(src / "DATEN" / "M3.DAT", w / "DATEN" / "M3.DAT");
    for (const char* n : {"STD.PTR", "UHR.PTR", "LOW.PTR", "KRZ.PTR"})
        if (fs::exists(src / "PTR" / n)) fs::copy_file(src / "PTR" / n, w / "PTR" / n);

    // ---- line-up templates --------------------------------------------------------------------------------------------------------
    {
        eddi::Bm98FormationDoc d(w);
        CHECK(d.load() && !d.dirty());
        CHECK(d.x(0, 0, 0) == 0 && d.y(0, 0, 0) == 89 && d.x(0, 0, 10) == 331 && d.y(0, 0, 10) == 89);   // 4-4-2: goalkeeper and striker on the centre line
        CHECK(d.empty(1, 7) && !d.empty(0, 0));
        auto orig = em::read_file(w / "DATEN" / "M3.DAT");
        CHECK(d.set_xy(0, 0, 5, 200, 100) && d.set_attr(0, 0, 2, 5, 77) && d.dirty());
        CHECK(!d.set_attr(0, 0, 2, 5, 300) && !d.set_xy(0, 9, 0, 1, 1));
        d.set_xy(0, 0, 6, 5000, -5);   // clamped
        CHECK(d.x(0, 0, 6) == eddi::Bm98FormationDoc::kMaxX && d.y(0, 0, 6) == 0);
        CHECK(d.save() && !d.dirty() && fs::exists(w / "DATEN" / "M3.DAT.bak") && em::read_file(w / "DATEN" / "M3.DAT.bak") == orig);
        eddi::Bm98FormationDoc e(w);
        CHECK(e.load() && e.x(0, 0, 5) == 200 && e.y(0, 0, 5) == 100 && e.attr(0, 0, 2, 5) == 77);
        auto now = em::read_file(w / "DATEN" / "M3.DAT");
        size_t diff = 0;
        for (size_t i = 0; i < now.size(); ++i) diff += now[i] != orig[i];
        CHECK(now.size() == orig.size() && diff > 0 && diff <= 4 + 4 + 4 + 4 + 1 + 4);   // only the touched values changed
        e.reset_formation(0, 0);
        CHECK(!e.dirty() || e.x(0, 0, 5) == 184);
    }
    // ---- mouse pointers -----------------------------------------------------------------------------------------------------------
    {
        eddi::Bm98PtrDoc d(w);
        CHECK(d.load() && d.count() >= 1);
        size_t uhr = d.count();
        for (size_t i = 0; i < d.count(); ++i)
            if (d.name(i) == "UHR.PTR") uhr = i;
        if (uhr < d.count()) {
            CHECK(d.width(uhr) == 32 && d.height(uhr) == 32 && d.frames(uhr) == 32);
            auto strip = d.strip(uhr);
            CHECK(strip.w == 32 * 32 && strip.h == 32);
            auto orig = em::read_file(w / "PTR" / "UHR.PTR");
            CHECK(d.import_strip(uhr, strip) && d.dirty());   // an unchanged strip maps back to (nearly) the same pictures
            auto again = d.strip(uhr);
            long worst = 0;
            for (size_t i = 0; i < strip.px.size(); i += 4)
                if (strip.px[i + 3] && again.px[i + 3]) worst = std::max<long>(worst, std::abs(int(strip.px[i]) - int(again.px[i])) + std::abs(int(strip.px[i + 1]) - int(again.px[i + 1])) + std::abs(int(strip.px[i + 2]) - int(again.px[i + 2])));
            std::printf("   UHR.PTR colour error after re-quantising: %ld (sum over three channels, 0..765)\n", worst);
            CHECK(worst < 60);
            d.set_hot_spot(uhr, 3, 4, 2);
            CHECK(d.save() && fs::exists(w / "PTR" / "UHR.PTR.bak") && em::read_file(w / "PTR" / "UHR.PTR.bak") == orig);
            eddi::Bm98PtrDoc e(w);
            CHECK(e.load());
            for (size_t i = 0; i < e.count(); ++i)
                if (e.name(i) == "UHR.PTR") CHECK(e.hot_x(i) == 3 && e.hot_y(i) == 4 && e.delay(i) == 2 && e.frames(i) == 32 && em::read_file(w / "PTR" / "UHR.PTR").size() == orig.size());
        }
    }
    // ---- club records -------------------------------------------------------------------------------------------------------------
    if (argc >= 3 && fs::exists(argv[2])) {
        fs::create_directories(w / "SAVE");
        fs::copy_file(argv[2], w / "SAVE" / "game.97");
        eddi::Bm98SaveDoc sv(w / "SAVE" / "game.97");
        CHECK(sv.load());
        eddi::Bm98RecordsDoc r(sv);
        CHECK(r.fields().size() == 21 + 12 + 6 + 8);
        std::printf("   club records in the reference save: %s\n", r.available() ? "yes" : "no (the save has no records table)");
        if (r.available()) {
            const int before = r.get(0, 0);
            CHECK(r.set(0, 0, 7) && r.get(0, 0) == 7 && !r.set(0, 0, 300));
            CHECK(r.set(3, 21 + 0, 5) && r.get(3, 21) == 5);   // nibble: the other nibble of the same byte stays
            const int other = r.get(3, 22);
            CHECK(r.set(3, 21, 9) && r.get(3, 22) == other && r.get(3, 21) == 9);
            CHECK(r.set(5, 33, 1234) && r.get(5, 33) == 1234);
            CHECK(sv.save());
            eddi::Bm98SaveDoc sv2(w / "SAVE" / "game.97");
            CHECK(sv2.load() && eddi::Bm98RecordsDoc(sv2).get(0, 0) == 7 && eddi::Bm98RecordsDoc(sv2).get(5, 33) == 1234 && sv2.checksum_ok());
            (void)before;
        }
    }
    fs::remove_all(w);
    std::printf(failures ? "%d failures\n" : "bm98 extra tests ok\n", failures);
    return failures ? 1 : 0;
}
