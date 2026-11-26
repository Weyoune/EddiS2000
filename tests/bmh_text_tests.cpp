// SPDX-License-Identifier: GPL-3.0-only
// Tests of the text editor against the real TEXTD.BLK (argument: BMH folder).
#include <cstdio>
#include <filesystem>

#include "editor/bmh_text_doc.hpp"
#include "editor/text_hints.hpp"

namespace fs = std::filesystem;
static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

int main(int argc, char** argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    if (argc < 2 || !fs::exists(fs::path(argv[1]) / "TEXTD.BLK")) {
        std::printf("bmh_text_tests skipped\n");
        return 0;
    }
    fs::path tmp = fs::temp_directory_path() / "eddi_bmh_text_test";
    fs::remove_all(tmp);
    fs::create_directories(tmp);
    fs::copy_file(fs::path(argv[1]) / "TEXTD.BLK", tmp / "TEXTD.BLK");
    auto orig = em::read_file(tmp / "TEXTD.BLK");
    eddi::BmhTextDoc d(tmp);
    CHECK(d.load());
    std::printf("   %zu texts, buffer %zu, data %zu\n", d.count(), d.buffer_size(), d.data_size());
    CHECK(d.count() >= 1382);

    // every text survives display -> edit form -> bytes
    size_t bad = 0;
    for (size_t i = 0; i < d.count(); ++i) {
        std::string back, why;
        if (!eddi::BmhTextDoc::from_display(d.display(i), back, why) || back != d.bytes(i)) ++bad;
    }
    CHECK(bad == 0);
    CHECK(d.display(0) == "Heim" && d.display(1) == "Ausw\xC3\xA4rts");

    // an unchanged save writes nothing
    CHECK(d.save() && em::read_file(tmp / "TEXTD.BLK") == orig && !fs::exists(tmp / "TEXTD.BLK.bak"));

    // edit: longer text with umlauts and an escape; invalid input is refused
    CHECK(d.set_text(0, "Heimspiel \xC3\x9C\\n\\x7F"));
    CHECK(d.bytes(0) == "Heimspiel ]\n\x7F" && d.changed(0) && d.changed_count() == 1);
    CHECK(!d.set_text(1, "a[b") && !d.set_text(1, "\xE2\x82\xAC") && !d.set_text(1, "x\\") && !d.set_text(1, "\\x00") && !d.set_text(1, "\\q"));
    CHECK(d.undo() && !d.changed(0) && d.redo() && d.changed(0));
    CHECK(d.set_text(2, std::string(500, 'x')));  // grows the data beyond the original slack
    size_t data = d.data_size();
    CHECK(d.save() && fs::exists(tmp / "TEXTD.BLK.bak"));
    CHECK(em::read_file(tmp / "TEXTD.BLK.bak") == orig);
    eddi::BmhTextDoc e(tmp);
    CHECK(e.load() && e.count() == d.count() && e.bytes(0) == d.bytes(0) && e.bytes(2).size() == 500);
    CHECK(e.buffer_size() >= data);
    for (size_t i = 3; i < e.count(); ++i)
        if (e.bytes(i) != d.bytes(i)) { CHECK(false); break; }
    // header: identifier and the unknown u32 stay as they were
    auto now = em::read_file(tmp / "TEXTD.BLK");
    CHECK(now[0] == orig[0] && std::equal(orig.begin() + 3, orig.begin() + 7, now.begin() + 3));
    CHECK(e.reset(0) == false);
    CHECK(e.set_text(5, "x") && e.reset(5) && !e.changed(5));

    // help table: one entry per text, groups add up, names split into words
    eddi::text_hint_layout(e.count());   // DIAMOND 3.7 has one text fewer than the table was made for
    CHECK(eddi::text_hint_count() == e.count());
    CHECK(std::string(eddi::text_hint(0).name) == "homeLabel" && std::string(eddi::text_hint(0).kind) == "label");
    size_t sum = 0;
    for (const auto& g : eddi::hint_groups()) sum += g.count;
    CHECK(sum == eddi::text_hint_count() && eddi::hint_groups().size() > 100);
    CHECK(eddi::hint_group_key(0) == "home" && eddi::group_title("transfer") == "Transfermarkt");
    CHECK(eddi::name_words("pairingsButtonStrengths") == "pairings Button Strengths");
    CHECK(!eddi::kind_title("message").empty() && eddi::text_hint(99999).name[0] == 0);
    size_t unknown = 0;
    for (const auto& g : eddi::hint_groups()) unknown += g.title == g.key;
    std::printf("   %zu groups, %zu without a German title\n", eddi::hint_groups().size(), unknown);

    // a reference file (the same file serves as one here)
    CHECK(e.load_reference(tmp / "TEXTD.BLK") && e.has_reference() && e.reference_display(0) == e.display(0) && !e.load_reference(tmp / "nothing.blk"));
    fs::remove_all(tmp);
    std::printf(failures ? "%d failures\n" : "bmh text tests ok\n", failures);
    return failures ? 1 : 0;
}
