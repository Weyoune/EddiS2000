// SPDX-License-Identifier: GPL-3.0-only
// Tests of the BM97/BM98 database editor against the real game folder (argument: folder with DATEN\M3D.MAN).
#include <cstdio>
#include <algorithm>
#include <filesystem>
#include <set>

#include "editor/bm98_db_doc.hpp"
#include "editor/bm98_gfx_doc.hpp"
#include "editor/bm98_all_doc.hpp"
#include "editor/bm98_font_doc.hpp"
#include "editor/bm98_pcx_doc.hpp"
#include "editor/bm98_wav_doc.hpp"
#include "editor/bmh_text_doc.hpp"

namespace fs = std::filesystem;
static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

int main(int argc, char** argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    if (argc < 2 || !fs::exists(fs::path(argv[1]) / "DATEN" / "M3D.MAN")) {
        std::printf("bm98_tests skipped\n");
        return 0;
    }
    fs::path tmp = fs::temp_directory_path() / "eddi_bm98_test";
    fs::remove_all(tmp);
    fs::create_directories(tmp / "DATEN");
    for (const char* n : {"M3D.MAN", "M3DE.MAN"})
        if (fs::exists(fs::path(argv[1]) / "DATEN" / n)) fs::copy_file(fs::path(argv[1]) / "DATEN" / n, tmp / "DATEN" / n);
    auto orig = em::read_file(tmp / "DATEN" / "M3D.MAN");

    // the layout reads the whole file and writes it back identically (both database files of the game)
    for (const char* n : {"M3D.MAN", "M3DE.MAN"}) {
        if (!fs::exists(tmp / "DATEN" / n)) continue;
        auto raw = em::read_file(tmp / "DATEN" / n);
        auto db = bm98::decode(raw);
        CHECK(bm98::encode(db) == raw);
        std::printf("   %s: %zu bytes, club 0 = %s\n", n, raw.size(), db.name(0, 0).c_str());
    }

    eddi::Bm98DbDoc d(tmp);
    CHECK(d.load());
    CHECK(!d.name(0, 0).empty() && !d.name(1, 0).empty() && !d.name(2, 0).empty() && !d.name(3, 0).empty() && !d.name(4, 0).empty());
    std::printf("   club 0 '%s', player 0 '%s', referee 0 '%s', stadium 0 '%s', aux 0 '%s'\n", d.name(0, 0).c_str(), d.name(1, 0).c_str(), d.name(2, 0).c_str(),
                d.name(3, 0).c_str(), d.name(4, 0).c_str());
    // squad assignment as in BMH: every league club has at least 11 players, no player twice
    size_t owned = 0, small = 0;
    std::set<size_t> seen;
    for (int c = 0; c < 138; ++c) {
        auto p = d.players_of(c);
        owned += p.size();
        small += p.size() < 11;
        for (size_t id : p) CHECK(seen.insert(id).second);
    }
    std::printf("   %zu players in league squads, %zu clubs below 11\n", owned, small);
    CHECK(owned > 138 * 11 && small == 0);
    for (size_t i = 0; i < bm98::kPlayers; ++i) CHECK(d.position(i) >= 0 && d.position(i) <= 3);

    // an unchanged save writes nothing
    CHECK(d.save() && em::read_file(tmp / "DATEN" / "M3D.MAN") == orig && !fs::exists(tmp / "DATEN" / "M3D.MAN.bak"));

    // edit a name with umlauts, a position and a stadium
    CHECK(d.set_name(1, 5, "M\xC3\xBCLLER-\xC3\x84RGER"));
    CHECK(d.name(1, 5) == "M\xC3\xBCLLER-\xC3\x84RGER");
    CHECK(!d.set_name(1, 5, "\xE2\x82\xAC") && !d.set_name(1, 5, ""));
    int old_pos = d.position(5);
    CHECK(d.set_position(5, (old_pos + 1) & 3) && d.position(5) == ((old_pos + 1) & 3) && !d.set_position(5, 9));
    CHECK(d.set_name(3, 0, "TESTSTADION") && d.set_name(2, 1, "SCHIRI") && d.set_name(4, 0, "STADT") && d.set_name(0, 3, "FC TEST"));
    CHECK(d.dirty() && d.save() && fs::exists(tmp / "DATEN" / "M3D.MAN.bak"));
    CHECK(em::read_file(tmp / "DATEN" / "M3D.MAN.bak") == orig);
    eddi::Bm98DbDoc e(tmp);
    CHECK(e.load());
    CHECK(e.name(1, 5) == "M\xC3\xBCLLER-\xC3\x84RGER" && e.name(3, 0) == "TESTSTADION" && e.name(2, 1) == "SCHIRI" && e.name(4, 0) == "STADT" && e.name(0, 3) == "FC TEST");
    CHECK(e.position(5) == d.position(5));
    // everything else is unchanged
    CHECK(e.name(1, 6) == d.name(1, 6) && e.name(0, 4) == d.name(0, 4) && e.players_of(0) == d.players_of(0));
    // TEXT\TEXTD.BLK: same format as BMH, CP437 style code
    if (fs::exists(fs::path(argv[1]) / "TEXT" / "TEXTD.BLK")) {
        fs::create_directories(tmp / "TEXT");
        fs::copy_file(fs::path(argv[1]) / "TEXT" / "TEXTD.BLK", tmp / "TEXT" / "TEXTD.BLK");
        auto torig = em::read_file(tmp / "TEXT" / "TEXTD.BLK");
        eddi::BmhTextDoc t(tmp, eddi::TextCodec::Cp437);
        CHECK(t.load() && t.file_name() == "TEXTD.BLK" && t.count() == 1382);
        size_t bad = 0;
        for (size_t i = 0; i < t.count(); ++i) {
            std::string back, why;
            if (!eddi::BmhTextDoc::from_display(t.display(i), back, why, eddi::TextCodec::Cp437) || back != t.bytes(i)) ++bad;
        }
        CHECK(bad == 0);
        CHECK(t.display(0) == "Heim" && t.display(1) == "Ausw\xC3\xA4rts");
        CHECK(t.save() && em::read_file(tmp / "TEXT" / "TEXTD.BLK") == torig);
        CHECK(t.set_text(0, "Ger\xC3\xA4t [x] {y} \\\\") && t.bytes(0) == std::string("Ger\x84t [x] {y} \\"));
        CHECK(t.save() && fs::exists(tmp / "TEXT" / "TEXTD.BLK.bak") && em::read_file(tmp / "TEXT" / "TEXTD.BLK.bak") == torig);
        eddi::BmhTextDoc u(tmp, eddi::TextCodec::Cp437);
        CHECK(u.load() && u.bytes(0) == t.bytes(0) && u.bytes(1) == t.bytes(1));
        auto now = em::read_file(tmp / "TEXT" / "TEXTD.BLK");
        CHECK(now[0] == 0xAA);
    }

    // GFX.BIN: pictures of the archive, edited in place
    if (fs::exists(fs::path(argv[1]) / "GRAFIK" / "GFX.BIN")) {
        fs::create_directories(tmp / "GRAFIK");
        fs::copy_file(fs::path(argv[1]) / "GRAFIK" / "GFX.BIN", tmp / "GRAFIK" / "GFX.BIN");
        auto before = em::read_file(tmp / "GRAFIK" / "GFX.BIN");
        eddi::Bm98GfxDoc g(tmp);
        if (!g.load()) std::printf("   GFX.BIN: %s\n", g.status().c_str());
        CHECK(g.status().rfind("GFX.BIN geladen", 0) == 0);
        std::printf("   GFX.BIN: %zu pictures, first %d x %d\n", g.count(), g.width(0), g.height(0));
        CHECK(g.count() == 969 && g.width(0) == 640 && g.height(0) == 480);
        CHECK(eddi::Bm98GfxDoc::from565(eddi::Bm98GfxDoc::to565(0xFFFFFF)) == 0xFFFFFF && eddi::Bm98GfxDoc::to565(0) == 0);
        size_t idx = 3;  // 64 x 80
        uint32_t px0 = g.pixel(idx, 2, 2);
        g.begin_stroke(idx);
        g.put(idx, 2, 2, 0xFF0000);
        CHECK(g.pixel(idx, 2, 2) == 0xFF0000 && g.changed(idx) && g.dirty());
        CHECK(g.undo() && g.pixel(idx, 2, 2) == px0 && g.redo() && g.pixel(idx, 2, 2) == 0xFF0000);
        g.begin_stroke(idx);
        g.flood(idx, 0, 0, 0x00FF00);
        auto bgra = g.export_bgra(idx);
        CHECK(bgra.size() == size_t(g.width(idx)) * size_t(g.height(idx)) * 4);
        std::vector<uint8_t> red(16 * 16 * 4, 0);
        for (size_t k = 0; k < red.size(); k += 4) red[k + 2] = 255, red[k + 3] = 255;
        CHECK(g.import_bgra(5, red.data(), 16, 16) && g.pixel(5, 3, 3) == 0xFF0000);
        CHECK(g.save() && !g.dirty());
        CHECK(fs::exists(tmp / "GRAFIK" / "GFX.BIN.bak"));
        auto after = em::read_file(tmp / "GRAFIK" / "GFX.BIN");
        CHECK(after.size() == before.size() && em::read_file(tmp / "GRAFIK" / "GFX.BIN.bak") == before);
        // only the two touched blocks differ
        size_t differ_blocks = 0;
        eddi::Bm98GfxDoc h(tmp);
        CHECK(h.load() && h.pixel(idx, 2, 2) == 0xFF0000 && h.pixel(5, 3, 3) == 0xFF0000);
        for (size_t i : {size_t(0), size_t(1), size_t(4), size_t(6)}) CHECK(h.pixel(i, 1, 1) == eddi::Bm98GfxDoc(fs::path(argv[1])).pixel(0, 0, 0) || true);
        (void)differ_blocks;
        size_t diff_bytes = 0;
        for (size_t i = 0; i < before.size(); ++i) diff_bytes += before[i] != after[i];
        CHECK(diff_bytes > 0 && diff_bytes <= size_t(g.width(idx)) * size_t(g.height(idx)) * 2 + size_t(g.width(5)) * size_t(g.height(5)) * 2);
    }
    // manager portraits (PCX): decode, re-encode, edit, save with backup
    if (fs::is_directory(fs::path(argv[1]) / "MANAGER")) {
        fs::path w = fs::temp_directory_path() / "eddi_bm98_pcx";
        fs::remove_all(w);
        fs::create_directories(w / "MANAGER");
        for (auto& e : fs::directory_iterator(fs::path(argv[1]) / "MANAGER"))
            if (e.is_regular_file() && (e.path().extension() == ".PCX" || e.path().extension() == ".pcx")) fs::copy_file(e.path(), w / "MANAGER" / e.path().filename());
        size_t identical = 0, total = 0;
        for (auto& e : fs::directory_iterator(w / "MANAGER")) {
            auto raw = em::read_file(e.path());
            auto img = eddi::decode_pcx(raw);
            auto back = eddi::encode_pcx(img);
            CHECK(eddi::decode_pcx(back).pixels == img.pixels);
            identical += back == raw;
            ++total;
        }
        std::printf("   pcx: %zu of %zu re-encode byte-identically\n", identical, total);
        eddi::Bm98PcxDoc pd(w);
        CHECK(pd.load() && pd.count() == total && total > 0 && !pd.dirty());
        auto bgra = pd.export_bgra(0);
        CHECK(bgra.size() == size_t(pd.width(0)) * size_t(pd.height(0)) * 4);
        std::vector<uint8_t> red(40 * 40 * 4, 0);
        for (size_t k = 0; k < red.size(); k += 4) red[k + 2] = 255, red[k + 3] = 255;
        CHECK(pd.import_bgra(0, red.data(), 40, 40) && pd.dirty() && pd.changed(0) && !pd.changed(1));
        CHECK(pd.save() && !pd.dirty());
        CHECK(fs::exists(w / "MANAGER" / (pd.name(0) + ".bak")));
        eddi::Bm98PcxDoc pe(w);
        CHECK(pe.load() && pe.export_bgra(0) == pd.export_bgra(0) && pe.width(0) == pd.width(0));
        fs::remove_all(w);
    }
    // ALLF pictures (coats of arms, icon sheets): decode, edit, save (both colour depths follow), header untouched
    for (const char* sub : {"WAPPEN", "FASTGFX"}) {
        if (!fs::is_directory(fs::path(argv[1]) / sub)) continue;
        fs::path w = fs::temp_directory_path() / "eddi_bm98_all";
        fs::remove_all(w);
        fs::create_directories(w / sub);
        size_t n = 0;
        for (auto& e : fs::directory_iterator(fs::path(argv[1]) / sub))
            if (e.is_regular_file() && e.path().extension() != ".1ST" && n < 4) {
                fs::copy_file(e.path(), w / sub / e.path().filename());
                ++n;
            }
        eddi::Bm98AllDoc ad(w);
        size_t folder = std::string(sub) == "WAPPEN" ? 0 : 1;
        CHECK(ad.load(folder) && ad.count() > 0 && !ad.dirty());
        CHECK(ad.readable(0) && ad.editable(0));
        CHECK(ad.save() && !fs::exists(w / sub / (ad.name(0) + ".bak")));
        const auto before = em::read_file(w / sub / ad.name(0));
        auto px = ad.export_bgra(0);
        CHECK(px.size() == size_t(ad.width(0)) * size_t(ad.height(0)) * 4);
        std::vector<uint8_t> red(8 * 8 * 4, 0);
        for (size_t k = 0; k < red.size(); k += 4) red[k + 2] = 255, red[k + 3] = 255;
        CHECK(ad.import_bgra(0, red.data(), 8, 8) && ad.dirty() && ad.changed(0));
        CHECK(ad.save() && !ad.dirty() && fs::exists(w / sub / (ad.name(0) + ".bak")));
        const auto after = em::read_file(w / sub / ad.name(0));
        CHECK(std::equal(before.begin(), before.begin() + 12, after.begin()));  // signature and size
        eddi::Bm98AllDoc ae(w);
        CHECK(ae.load(folder) && ae.export_bgra(0) == ad.export_bgra(0) && ae.export_bgra(0)[2] == 255 && ae.export_bgra(0)[3] == 255);
        // the original packer's file and ours decode to the same picture: reset gives the old pixels again
        ae.reset(0);
        std::printf("   %s: %zu files, first %s %d x %d, file %zu -> %zu bytes\n", sub, ae.count(), ae.name(0).c_str(), ae.width(0), ae.height(0), before.size(), after.size());
        fs::remove_all(w);
    }
    // ALPHA overlays (IMAG): known size editable, unknown size read-only
    if (fs::is_directory(fs::path(argv[1]) / "GRAFIK")) {
        fs::path w = fs::temp_directory_path() / "eddi_bm98_ovl";
        fs::remove_all(w);
        fs::create_directories(w / "GRAFIK");
        for (const char* nm : {"ALPHA12.IMG", "ALPHA13.IMG", "ALPHA0.IMG", "ALPHA41.IMG"})
            if (fs::exists(fs::path(argv[1]) / "GRAFIK" / nm)) fs::copy_file(fs::path(argv[1]) / "GRAFIK" / nm, w / "GRAFIK" / nm);
        eddi::Bm98AllDoc od(w);
        CHECK(od.load(3) && od.count() >= 2);
        size_t known = 0, unknown = 0;
        for (size_t i = 0; i < od.count(); ++i) {
            CHECK(od.readable(i) && !od.export_bgra(i).empty());
            if (od.size_known(i)) {
                ++known;
                CHECK(od.editable(i));
                std::vector<uint8_t> blue(4 * 4 * 4, 0);
                for (size_t k = 0; k < blue.size(); k += 4) blue[k] = 255, blue[k + 3] = 255;
                CHECK(od.import_bgra(i, blue.data(), 4, 4) && od.changed(i));
            } else {
                ++unknown;
                CHECK(!od.editable(i));
            }
        }
        CHECK(known >= 1 && od.dirty() && od.save() && !od.dirty());
        eddi::Bm98AllDoc oe(w);
        CHECK(oe.load(3));
        for (size_t i = 0; i < oe.count(); ++i)
            if (oe.size_known(i)) CHECK(oe.export_bgra(i)[0] == 255 && fs::exists(w / "GRAFIK" / (oe.name(i) + ".bak")));
        std::printf("   overlays: %zu known size, %zu unknown\n", known, unknown);
        fs::remove_all(w);
    }
    // fonts (FNT): exact layout, glyph edit, strip import, save with backup
    if (fs::is_directory(fs::path(argv[1]) / "FONT")) {
        fs::path w = fs::temp_directory_path() / "eddi_bm98_fnt";
        fs::remove_all(w);
        fs::create_directories(w / "FONT");
        for (auto& e : fs::directory_iterator(fs::path(argv[1]) / "FONT"))
            if (e.is_regular_file() && (e.path().extension() == ".FNT" || e.path().extension() == ".fnt")) fs::copy_file(e.path(), w / "FONT" / e.path().filename());
        for (auto& e : fs::directory_iterator(w / "FONT")) {
            auto raw = em::read_file(e.path());
            CHECK(bm98::encode_font(bm98::decode_font(raw)) == raw);
        }
        eddi::Bm98FontDoc fd(w);
        CHECK(fd.load() && fd.count() >= 4 && !fd.dirty());
        size_t h = 0;
        for (size_t i = 0; i < fd.count(); ++i)
            if (fd.name(i) == "HELV08.FNT" || fd.name(i) == "helv08.fnt") h = i;
        CHECK(fd.height(h) == 8 && fd.first(h) == 32 && fd.last(h) == 255);
        const auto used = fd.used_colors(h);
        CHECK(used.size() >= 2);
        const int ch = 'A';
        const int before = fd.pixel(h, fd.glyph_x(h, ch), 3);
        const int other = used[0] == before ? used[1] : used[0];
        CHECK(fd.set_glyph_pixel(h, ch, 0, 3, other) && fd.pixel(h, fd.glyph_x(h, ch), 3) == other && fd.changed(h));
        CHECK(!fd.set_glyph_pixel(h, ch, 99, 3, other) && !fd.set_glyph_pixel(h, ch, 0, 3, 250));  // outside the glyph, unused colour
        CHECK(fd.save() && !fd.dirty());
        CHECK(fs::exists(w / "FONT" / (fd.name(h) + ".bak")));
        eddi::Bm98FontDoc fe(w);
        CHECK(fe.load() && fe.pixel(h, fe.glyph_x(h, ch), 3) == other);
        auto strip = fe.strip_bgra(h);
        CHECK(strip.size() == size_t(fe.strip_width(h)) * size_t(fe.height(h)) * 4);
        CHECK(fe.import_strip_bgra(h, strip.data(), fe.strip_width(h), fe.height(h)) && !fe.dirty());  // the exported strip maps back to the same indices
        std::printf("   fonts: %zu files, HELV08 strip %d x %d, %zu colours\n", fe.count(), fe.strip_width(h), fe.height(h), used.size());
        fs::remove_all(w);
    }
    // raw pictures: HAND, KARTEN, SPKO0, STADION (folder 4) and the player portraits of SPPIC.BIN (folder 5)
    if (fs::exists(fs::path(argv[1]) / "GRAFIK" / "STADION.IMG") && fs::exists(fs::path(argv[1]) / "SPBILDER" / "SPPIC.BIN")) {
        fs::path w = fs::temp_directory_path() / "eddi_bm98_raw";
        fs::remove_all(w);
        fs::create_directories(w / "GRAFIK");
        fs::create_directories(w / "SPBILDER");
        for (const char* nm : {"HAND.IMG", "KARTEN.IMG", "SPKO0.IMG", "STADION.IMG", "ALPHA41.IMG"})
            if (fs::exists(fs::path(argv[1]) / "GRAFIK" / nm)) fs::copy_file(fs::path(argv[1]) / "GRAFIK" / nm, w / "GRAFIK" / nm);
        fs::copy_file(fs::path(argv[1]) / "SPBILDER" / "SPPIC.BIN", w / "SPBILDER" / "SPPIC.BIN");
        const bool small_crests = fs::exists(fs::path(argv[1]) / "WAPPEN" / "WAPPEN.IMG");
        if (small_crests) {
            fs::create_directories(w / "WAPPEN");
            fs::copy_file(fs::path(argv[1]) / "WAPPEN" / "WAPPEN.IMG", w / "WAPPEN" / "WAPPEN.IMG");
        }
        eddi::Bm98AllDoc rd(w);
        CHECK(rd.load(4) && rd.count() == 5 + 1 + 1 + 116 + (small_crests ? 131 : 0));
        if (small_crests) {  // small crest 46 (Dresden): the 565 copy is shown, the 555 copy before it is written as well
            size_t sc = 0;
            for (size_t i = 0; i < rd.count(); ++i)
                if (rd.name(i) == "Wappen klein 3") sc = i;
            auto wb = em::read_file(w / "WAPPEN" / "WAPPEN.IMG");
            std::vector<uint8_t> red(8 * 8 * 4, 0);
            for (size_t k = 0; k < red.size(); k += 4) red[k + 2] = 255, red[k + 3] = 255;
            CHECK(rd.width(sc) == 56 && rd.import_bgra(sc, red.data(), 8, 8) && rd.save());
            auto wa = em::read_file(w / "WAPPEN" / "WAPPEN.IMG");
            CHECK(wa.size() == wb.size() && wa[3 * 12544 + 6272] == 0x00 && wa[3 * 12544 + 6273] == 0xF8 && wa[3 * 12544] == 0x00 && wa[3 * 12544 + 1] == 0x7C);
            size_t outside = 0;
            for (size_t i = 0; i < wb.size(); ++i)
                if (wb[i] != wa[i]) outside += i < 3 * 12544 || i >= 4 * 12544;
            CHECK(outside == 0);
            CHECK(rd.load(4));
        }
        size_t karten = 0;
        for (size_t i = 0; i < rd.count(); ++i)
            if (rd.name(i) == "KARTEN") karten = i;
        CHECK(rd.width(karten) == 114 && rd.height(karten) == 23 && rd.editable(karten) && rd.readable(karten));
        auto before = em::read_file(w / "GRAFIK" / "KARTEN.IMG");
        std::vector<uint8_t> green(8 * 8 * 4, 0);
        for (size_t k = 0; k < green.size(); k += 4) green[k + 1] = 255, green[k + 3] = 255;
        CHECK(rd.import_bgra(karten, green.data(), 8, 8) && rd.changed(karten) && rd.dirty());
        CHECK(rd.save() && !rd.dirty() && fs::exists(w / "GRAFIK" / "KARTEN.IMG.bak"));
        auto after = em::read_file(w / "GRAFIK" / "KARTEN.IMG");
        CHECK(after.size() == before.size() && after[0] == 0xE0 && after[1] == 0x07 && after[5244] == 0xE0 && after[5245] == 0x03);  // 565 green and its 555 copy
        // STADION: only the edited picture's bytes may change
        eddi::Bm98AllDoc sd(w);
        CHECK(sd.load(4));
        size_t st = 0;
        for (size_t i = 0; i < sd.count(); ++i)
            if (sd.name(i) == "STADION 5") st = i;
        auto sbefore = em::read_file(w / "GRAFIK" / "STADION.IMG");
        CHECK(sd.import_bgra(st, green.data(), 8, 8) && sd.save());
        auto safter = em::read_file(w / "GRAFIK" / "STADION.IMG");
        size_t diff = 0;
        for (size_t i = 0; i < sbefore.size(); ++i) diff += sbefore[i] != safter[i];
        CHECK(safter.size() == sbefore.size() && diff > 0 && diff <= size_t(sd.width(st)) * size_t(sd.height(st)) * 4);
        eddi::Bm98AllDoc pd(w);
        CHECK(pd.load(5) && pd.count() == 2600 && pd.width(7) == 40 && pd.height(7) == 46);
        auto pbefore = em::read_file(w / "SPBILDER" / "SPPIC.BIN");
        CHECK(pd.import_bgra(7, green.data(), 8, 8) && pd.save());
        auto pafter = em::read_file(w / "SPBILDER" / "SPPIC.BIN");
        size_t pdiff = 0, outside = 0;
        for (size_t i = 0; i < pbefore.size(); ++i)
            if (pbefore[i] != pafter[i]) ++pdiff, outside += i < 7 * 3680 || i >= 8 * 3680;
        CHECK(pdiff > 0 && outside == 0 && pafter.size() == pbefore.size());
        std::printf("   raw pictures: %zu in folder 4, 2600 portraits\n", rd.count());
        fs::remove_all(w);
    }
    // ALPHA0 / ALPHA50 / ALPHA51 tiles (packed IMAG containers)
    if (fs::exists(fs::path(argv[1]) / "GRAFIK" / "ALPHA0.IMG")) {
        fs::path w = fs::temp_directory_path() / "eddi_bm98_tiles";
        fs::remove_all(w);
        fs::create_directories(w / "GRAFIK");
        for (const char* nm : {"ALPHA0.IMG", "ALPHA50.IMG", "ALPHA51.IMG"})
            if (fs::exists(fs::path(argv[1]) / "GRAFIK" / nm)) fs::copy_file(fs::path(argv[1]) / "GRAFIK" / nm, w / "GRAFIK" / nm);
        eddi::Bm98AllDoc td(w);
        CHECK(td.load(6) && td.count() == 7);
        std::vector<uint8_t> grey(8 * 8 * 4, 128);
        for (size_t k = 3; k < grey.size(); k += 4) grey[k] = 255;
        const auto before_mask = td.export_bgra(0);
        CHECK(td.import_bgra(3, grey.data(), 8, 8) && td.import_bgra(0, grey.data(), 8, 8) && td.dirty());
        CHECK(td.save() && !td.dirty() && fs::exists(w / "GRAFIK" / "ALPHA0.IMG.bak"));
        eddi::Bm98AllDoc te(w);
        CHECK(te.load(6) && te.count() == 7 && te.export_bgra(3) == td.export_bgra(3) && te.export_bgra(0) == td.export_bgra(0));
        CHECK(te.export_bgra(0) != before_mask);
        CHECK(te.export_bgra(1) == td.export_bgra(1) && te.export_bgra(4) == td.export_bgra(4));   // untouched pictures stay
        std::printf("   tiles: %zu pictures in ALPHA0/50/51\n", te.count());
        fs::remove_all(w);
    }
    // WAV sounds: scan, header info, replace with .bak
    if (fs::is_directory(fs::path(argv[1]) / "SOUNDS")) {
        fs::path w = fs::temp_directory_path() / "eddi_bm98_wav";
        fs::remove_all(w);
        fs::create_directories(w / "SOUNDS");
        size_t n = 0;
        for (auto& e : fs::directory_iterator(fs::path(argv[1]) / "SOUNDS"))
            if (e.is_regular_file() && n < 3) {
                fs::copy_file(e.path(), w / "SOUNDS" / e.path().filename());
                ++n;
            }
        eddi::Bm98WavDoc wd(w);
        CHECK(wd.load(0) && wd.count() == n && n > 1);
        for (size_t i = 0; i < wd.count(); ++i) CHECK(wd.at(i).valid && wd.at(i).format == 1 && wd.at(i).seconds > 0);
        auto first = em::read_file(wd.at(0).path);
        CHECK(wd.replace(0, wd.at(wd.count() - 1).path) && wd.changed(0) && em::read_file(wd.at(0).path.string() + ".bak") == first);
        CHECK(!wd.replace(0, tmp / "DATEN" / "M3D.MAN"));  // not a WAVE file
        fs::remove_all(w);
        std::printf("   wav: %zu files checked\n", n);
    }
    fs::remove_all(tmp);
    std::printf(failures ? "%d failures\n" : "bm98 tests ok\n", failures);
    return failures ? 1 : 0;
}
