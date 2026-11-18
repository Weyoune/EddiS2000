// SPDX-License-Identifier: GPL-3.0-only
// Tests of the desktop layout editor: pass the BMH game folder (M3.MEN, STANDARD.MEN) and optionally a savegame.
#include <cstdio>
#include <filesystem>

#include "editor/bmh_desktop_doc.hpp"
#include "editor/bmh_save_doc.hpp"

namespace fs = std::filesystem;
static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

static bool chain_ok(const eddi::DeskLayout& l) {
    try { (void)eddi::DeskLayout::from_bytes(l.bytes()); } catch (const std::exception&) { return false; }
    return true;
}

int main(int argc, char** argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    if (argc < 2 || !fs::exists(fs::path(argv[1]) / "M3.MEN")) {
        std::printf("bmh_desktop_tests skipped\n");
        return 0;
    }
    fs::path src = argv[1], tmp = fs::temp_directory_path() / "eddi_bmh_desktop_test";
    fs::remove_all(tmp);
    fs::create_directories(tmp);
    for (const char* n : {"M3.MEN", "STANDARD.MEN"}) fs::copy_file(src / n, tmp / n);

    for (const char* n : {"M3.MEN", "STANDARD.MEN"}) {
        auto raw = em::read_file(tmp / n);
        auto l = eddi::DeskLayout::from_bytes(raw);
        CHECK(l.bytes() == raw);
        auto ord = l.order();
        std::printf("   %s: %zu items on the desk\n", n, ord.size());
        CHECK(ord.size() > 30);
        // previous links agree with the chain
        for (size_t i = 0; i < ord.size(); ++i) CHECK(raw[size_t(ord[i]) * 16 + 6] == (i ? ord[i - 1] : 0));
        // unchanged chain relinks to the same bytes
        auto copy = l;
        CHECK(copy.bring_to_front(ord.back()) == false && copy.send_to_back(ord.front()) == false);
        CHECK(copy.bytes() == raw);
    }

    eddi::BmhDesktopDoc doc(tmp);
    CHECK(doc.files().size() == 2);
    CHECK(doc.open_file("M3.MEN"));
    auto l0 = doc.layout();
    auto ord = l0.order();
    int a = ord[3], b = ord[4], c = ord[5];

    // moving, clamping, undo/redo
    CHECK(doc.set_pos(a, 100, 50));
    CHECK(doc.layout().item(a).x == 100 && doc.layout().item(a).y == 50);
    CHECK(doc.set_pos(a, 5000, 5000));
    auto it = doc.layout().item(a);
    CHECK(it.x == 320 - it.w && it.y == 240 - it.h);
    CHECK(doc.undo() && doc.undo() && doc.layout() == l0);
    CHECK(doc.redo() && doc.can_undo());
    doc.revert();
    CHECK(doc.layout() == l0 && !doc.dirty());

    // align + distribute
    CHECK(doc.set_pos(a, 10, 20) && doc.set_pos(b, 70, 90) && doc.set_pos(c, 200, 150));
    CHECK(doc.align({a, b, c}, eddi::Align::Left));
    CHECK(doc.layout().item(a).x == 10 && doc.layout().item(b).x == 10 && doc.layout().item(c).x == 10);
    CHECK(doc.align({a, b, c}, eddi::Align::Top));
    CHECK(doc.layout().item(b).y == 20);
    doc.set_pos(a, 10, 20);
    doc.set_pos(b, 100, 20);
    doc.set_pos(c, 1000, 20);  // clamps to the right edge
    CHECK(doc.distribute({a, b, c}, eddi::Distribute::Horizontal));
    {
        auto A = doc.layout().item(a), B = doc.layout().item(b), C = doc.layout().item(c);
        int g1 = B.x - (A.x + A.w), g2 = C.x - (B.x + B.w);
        CHECK(std::abs(g1 - g2) <= 1);
        CHECK(A.x == 10 && C.x + C.w == 320);
    }
    CHECK(doc.mirror({a, b, c}));
    CHECK(doc.mirror({a, b, c}));
    CHECK(chain_ok(doc.layout()));

    // icons in folders: the folder drawer gets its size from the child count
    {
        std::array<uint8_t, 13> fw{}, fh{};
        for (size_t i = 0; i < 13; ++i) fw[i] = uint8_t(50 + i * 10), fh[i] = uint8_t(41 + i * 5);
        doc.set_folder_sizes(fw, fh);
        int ic = 0;
        for (int i : doc.layout().order()) if (i <= 30) { ic = i; break; }
        CHECK(doc.set_location(ic, 0));
        CHECK(!doc.layout().item(ic).on_desk && doc.layout().folder_count(0) == 1 && doc.layout().item(ic).folder == 0);
        CHECK(doc.layout().item(31).kind == 50 && doc.layout().item(31).w == 60 && doc.layout().item(31).h == 46);
        CHECK(chain_ok(doc.layout()));
        CHECK(doc.set_location(ic, -1) && doc.layout().item(ic).on_desk && doc.layout().folder_count(0) == 0);
        CHECK(doc.layout().item(31).w == 50 && doc.layout().item(31).h == 41);
        CHECK(!doc.set_location(40, 0));  // only icons 1..30
    }

    // desk membership and drawing order
    CHECK(doc.set_on_desk(a, false) && !doc.layout().item(a).on_desk && chain_ok(doc.layout()));
    CHECK(!doc.set_on_desk(a, false));
    CHECK(doc.layout().order().size() == l0.order().size() - 1);
    CHECK(doc.set_on_desk(a, true) && doc.layout().order().back() == a && chain_ok(doc.layout()));
    CHECK(doc.send_to_back(a) && doc.layout().order().front() == a && chain_ok(doc.layout()));
    CHECK(!doc.set_on_desk(53, true));  // the MEN button has no size

    // saving: file with .bak, reload equal; save_as
    CHECK(doc.save());
    CHECK(fs::exists(tmp / "M3.MEN.bak") && em::read_file(tmp / "M3.MEN.bak") == em::read_file(src / "M3.MEN"));
    eddi::BmhDesktopDoc doc2(tmp);
    CHECK(doc2.open_file("M3.MEN") && doc2.layout() == doc.layout());
    CHECK(doc2.save_as("MEIN") && fs::exists(tmp / "MEIN.MEN"));
    CHECK(!doc2.save_as("a/b"));

    // savegame slots
    if (argc > 2 && fs::exists(argv[2])) {
        fs::copy_file(argv[2], tmp / "T.FBM");
        eddi::BmhSaveDoc sv(tmp / "T.FBM");
        CHECK(sv.load());
        eddi::BmhDesktopDoc sd(tmp);
        CHECK(sd.open_slot(&sv, 0));
        auto first = sd.layout().order();
        CHECK(!first.empty());
        CHECK(sd.set_pos(first[0], 7, 9) && sd.save() && sv.dirty());
        CHECK(sv.save());
        eddi::BmhSaveDoc sv2(tmp / "T.FBM");
        CHECK(sv2.load());
        eddi::BmhDesktopDoc sd2(tmp);
        CHECK(sd2.open_slot(&sv2, 0) && sd2.layout().item(first[0]).x == 7 && sd2.layout().item(first[0]).y == 9);
        for (int s = 1; s < 5; ++s) CHECK(sd2.open_slot(&sv2, s));
    }
    fs::remove_all(tmp);
    std::printf(failures ? "%d failures\n" : "bmh desktop tests ok\n", failures);
    return failures ? 1 : 0;
}
