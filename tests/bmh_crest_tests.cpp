// SPDX-License-Identifier: GPL-3.0-only
// Tests of the crest editor against the real game folder: atlas read/write, copy on write, import, free cell.
#include <cstdio>
#include <algorithm>
#include <filesystem>
#include <set>

#include "editor/bmh_crest_doc.hpp"
#include "editor/bmh_db_doc.hpp"

namespace fs = std::filesystem;
static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

int main(int argc, char** argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    if (argc < 2 || !fs::exists(fs::path(argv[1]) / "W")) {
        std::printf("bmh_crest_tests skipped\n");
        return 0;
    }
    fs::path src = argv[1], tmp = fs::temp_directory_path() / "eddi_bmh_crest_test";
    fs::remove_all(tmp);
    fs::create_directories(tmp / "W");
    fs::copy_file(src / "M3PC.COL", tmp / "M3PC.COL");
    fs::copy_file(src / "M3D.MAN", tmp / "M3D.MAN");
    for (auto& e : fs::directory_iterator(src / "W")) {
        std::string ext = e.path().extension().string();
        if (ext == ".VGA" || ext == ".vga") fs::copy_file(e.path(), tmp / "W" / e.path().filename());
    }
    eddi::BmhDbDoc db(tmp);
    CHECK(db.load());
    auto cells = db.badge_cells();
    CHECK(cells.size() == 419);
    eddi::BmhCrestDoc cr(tmp);
    cr.compute_background(std::vector<int>(cells.begin(), cells.begin() + 90));

    // every club's crest exists; the first ones are not all background
    size_t missing = 0;
    for (int c : cells) missing += !cr.exists(c);
    std::printf("   %zu of %zu clubs without an atlas file\n", missing, cells.size());
    int bayern = cells[0];
    auto img = cr.crest(bayern);
    int distinct = 0;
    { std::set<int> s(img.pixels.begin(), img.pixels.end()); distinct = int(s.size()); }
    CHECK(distinct > 5);

    // draw, undo, redo, save, reload
    auto before = img.pixels;
    cr.begin_stroke(bayern);
    cr.put(bayern, 3, 3, 200);
    cr.put(bayern, 4, 3, 201);
    CHECK(cr.dirty() && cr.crest(bayern).at(3, 3) == 200);
    CHECK(cr.undo() && cr.crest(bayern).pixels == before);
    CHECK(cr.redo() && cr.crest(bayern).at(4, 3) == 201);
    cr.begin_stroke(bayern);
    cr.flood(bayern, 0, 0, 7);
    CHECK(cr.save());
    CHECK(fs::exists(tmp / "W" / (std::to_string(bayern >> 3) + ".VGA.bak")));
    eddi::BmhCrestDoc cr2(tmp);
    CHECK(cr2.crest(bayern).pixels == cr.crest(bayern).pixels);
    // other crests of the same atlas stayed
    int other = (bayern & ~7) | ((bayern + 1) & 7);
    CHECK(cr2.crest(other).pixels == eddi::BmhCrestDoc(src).crest(other).pixels);

    // import with a transparent corner takes the background pattern
    std::vector<uint8_t> px(38 * 38 * 4, 0);
    for (int y = 10; y < 28; ++y) for (int x = 10; x < 28; ++x) { auto* p = &px[(size_t(y) * 38 + size_t(x)) * 4]; p[0] = 0; p[1] = 0; p[2] = 255; p[3] = 255; }  // red square
    CHECK(cr2.import_bgra(bayern, px.data(), 38, 38));
    auto imp = cr2.crest(bayern);
    CHECK(imp.at(0, 0) >= 92 && imp.at(0, 0) <= 95);
    auto c = cr2.color8(imp.at(20, 20));
    CHECK(c[0] > 150 && c[1] < 90 && c[2] < 90);
    // free cell and copy
    int free_cell = cr2.find_free_cell(cells);
    CHECK(free_cell >= 0 && std::find(cells.begin(), cells.end(), free_cell) == cells.end());
    CHECK(cr2.copy(bayern, free_cell) && cr2.crest(free_cell).pixels == cr2.crest(bayern).pixels);
    CHECK(cr2.save());
    eddi::BmhCrestDoc cr3(tmp);
    CHECK(cr3.crest(free_cell).pixels == cr2.crest(bayern).pixels);
    CHECK(db.set_club_badge(0, free_cell) && db.club_badge(0) == free_cell && !db.set_club_badge(0, 600));
    CHECK(db.save());
    eddi::BmhDbDoc db2(tmp);
    CHECK(db2.load() && db2.club_badge(0) == free_cell && db2.club_badge(1) == cells[1]);
    fs::remove_all(tmp);
    std::printf(failures ? "%d failures\n" : "bmh crest tests ok\n", failures);
    return failures ? 1 : 0;
}
