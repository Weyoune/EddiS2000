// SPDX-License-Identifier: GPL-3.0-only
// Tests of the font editors: BMH F\*.FNT (argument 1: BMH folder) and the fonts in EM.EXE (argument 2: EM folder).
#include <cstdio>
#include <filesystem>
#include <memory>

#include "editor/font_doc.hpp"

namespace fs = std::filesystem;
static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

static void run(eddi::FontDoc& d, const fs::path& tmp, const std::vector<fs::path>& files) {
    std::vector<em::Bytes> orig;
    for (auto& f : files) orig.push_back(em::read_file(f));
    CHECK(!d.faces().empty());
    for (const auto& f : d.faces()) std::printf("   %s: %zu glyphs, height %d\n", f.name.c_str(), f.glyphs.size(), f.height);
    // an unchanged save leaves every file byte-identical
    CHECK(d.save());
    for (size_t i = 0; i < files.size(); ++i) CHECK(em::read_file(files[i]) == orig[i]);
    CHECK(!fs::exists(fs::path(files[0].string() + ".bak")));  // nothing was written, so no backup either

    // paint a glyph, undo, redo, save, reload
    size_t face = d.faces().size() - 1, glyph = 'A' - d.faces()[face].first_char;
    auto before = d.faces()[face].glyphs[glyph];
    d.begin_stroke(face, glyph);
    bool flipped = d.set_pixel(face, glyph, 1, 1, !before.px[size_t(1) * size_t(before.width) + 1]);
    CHECK(flipped && d.dirty());
    CHECK(d.undo() && d.faces()[face].glyphs[glyph].px == before.px);
    CHECK(d.redo() && d.faces()[face].glyphs[glyph].px != before.px);
    CHECK(!d.set_pixel(face, glyph, 99, 1, true) && !d.set_pixel(face, glyph, 1, 99, true));
    bool adv = d.faces()[face].advance_editable;
    if (adv) CHECK(d.set_advance(face, glyph, before.advance + 1) && !d.set_advance(face, glyph, 999));
    auto edited = d.faces()[face].glyphs[glyph];
    CHECK(d.save() && !d.dirty());
    for (auto& f : files) (void)f;
    CHECK(fs::exists(fs::path(files[0].string() + ".bak")) || fs::exists(fs::path(files[files.size() - 1].string() + ".bak")));
    // the other glyphs and faces are untouched; the edited one reads back
    std::unique_ptr<eddi::FontDoc> again;
    if (d.kind() == "BMH") again = std::make_unique<eddi::BmhFontDoc>(tmp);
    else again = std::make_unique<eddi::EmFontDoc>(tmp);
    bool ok = d.kind() == "BMH" ? static_cast<eddi::BmhFontDoc*>(again.get())->load() : static_cast<eddi::EmFontDoc*>(again.get())->load();
    CHECK(ok);
    CHECK(again->faces()[face].glyphs[glyph].px == edited.px && again->faces()[face].glyphs[glyph].advance == edited.advance);
    for (size_t g = 0; g < d.faces()[face].glyphs.size(); ++g)
        if (g != glyph) CHECK(again->faces()[face].glyphs[g].px == d.faces()[face].glyphs[g].px);
    // clearing, pasting and rendering
    CHECK(d.clear_glyph(face, glyph));
    CHECK(d.paste_glyph(face, glyph, before) && d.faces()[face].glyphs[glyph].px == before.px);
    auto bmp = d.render(face, "Bundesliga \xC3\x84\xC3\x96\xC3\x9C 123");
    CHECK(bmp.w > 20 && bmp.h == d.faces()[face].height);
    bool any = false;
    for (uint8_t v : bmp.px) any |= v != 0;
    CHECK(any);
    CHECK(!d.glyph_label(face, glyph).empty());
}

int main(int argc, char** argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    if (argc < 2) {
        std::printf("font_tests skipped\n");
        return 0;
    }
    if (fs::exists(fs::path(argv[1]) / "F" / "BMH3.FNT")) {
        fs::path tmp = fs::temp_directory_path() / "eddi_font_test_bmh";
        fs::remove_all(tmp);
        fs::create_directories(tmp / "F");
        for (const char* n : {"BMH2.FNT", "BMH3.FNT"}) fs::copy_file(fs::path(argv[1]) / "F" / n, tmp / "F" / n);
        eddi::BmhFontDoc d(tmp);
        if (!d.load()) { std::printf("BMH: %s\n", d.status().c_str()); return 1; }
        run(d, tmp, {tmp / "F" / "BMH2.FNT", tmp / "F" / "BMH3.FNT"});
        fs::remove_all(tmp);
    }
    if (argc > 2) {
        fs::path em = argv[2], exe = fs::exists(em / "EM.EXE") ? em / "EM.EXE" : em / "EM.exe";
        if (fs::exists(exe)) {
            fs::path tmp = fs::temp_directory_path() / "eddi_font_test_em";
            fs::remove_all(tmp);
            fs::create_directories(tmp);
            fs::copy_file(exe, tmp / "EM.EXE");
            eddi::EmFontDoc d(tmp);
            if (!d.load()) { std::printf("EM: %s\n", d.status().c_str()); return 1; }
            CHECK(d.faces().size() == 3);
            run(d, tmp, {tmp / "EM.EXE"});
            fs::remove_all(tmp);
        }
    }
    std::printf(failures ? "%d failures\n" : "font tests ok\n", failures);
    return failures ? 1 : 0;
}
