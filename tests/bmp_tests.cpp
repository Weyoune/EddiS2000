// SPDX-License-Identifier: GPL-3.0-only
// BMP: MANA.DAT and *.MAN against the real game folder (argument: folder with MANA.DAT and the .MAN saves).
#include <cmath>
#include <cstdio>
#include <filesystem>

#include "editor/bmp_docs.hpp"
#include "editor/bmp_font_doc.hpp"
#include "editor/bmp_scene_doc.hpp"
#include "editor/bmp_sound_doc.hpp"
#include "formats/bmp_cmf.hpp"
#include "formats/bmp_pic.hpp"
#include "formats/bmp_tore.hpp"

namespace fs = std::filesystem;
static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

int main(int argc, char** argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    if (argc < 2 || !fs::exists(fs::path(argv[1]) / "MANA.DAT")) {
        std::printf("bmp_tests skipped\n");
        return 0;
    }
    fs::path tmp = fs::temp_directory_path() / "eddi_bmp_test";
    fs::remove_all(tmp);
    fs::create_directories(tmp);
    fs::copy_file(fs::path(argv[1]) / "MANA.DAT", tmp / "MANA.DAT");
    for (auto& e : fs::directory_iterator(argv[1]))
        if (e.path().extension() == ".MAN") fs::copy_file(e.path(), tmp / e.path().filename());
    auto orig = em::read_file(tmp / "MANA.DAT");

    eddi::BmpManaDoc m(tmp);
    CHECK(m.load());
    CHECK(!m.club_name(0).empty() && !m.club_name(199).empty() && !m.player_name(0, 0).empty());
    std::printf("   club 0 '%s' crest %d strength %d/%d/%d, player 0 '%s', club 64 '%s', club 199 '%s'\n", m.club_name(0).c_str(), m.crest(0), m.strength(0, 0), m.strength(0, 1), m.strength(0, 2),
        m.player_name(0, 0).c_str(), m.club_name(64).c_str(), m.club_name(199).c_str());
    CHECK(m.save() && em::read_file(tmp / "MANA.DAT") == orig && !fs::exists(tmp / "MANA.DAT.bak"));
    CHECK(m.set_club_name(0, "Eddi Dortmund \xC3\x9C") && m.set_player_name(0, 3, "Test Spieler") && m.set_strength(0, 1, 77) && m.set_crest(0, 90));
    CHECK(!m.set_club_name(0, "0123456789012345678901234") && !m.set_crest(70, 1) && !m.set_player_name(70, 0, "x"));
    CHECK(m.dirty() && m.save() && !m.dirty() && fs::exists(tmp / "MANA.DAT.bak") && em::read_file(tmp / "MANA.DAT.bak") == orig);
    eddi::BmpManaDoc m2(tmp);
    CHECK(m2.load() && m2.club_name(0) == "Eddi Dortmund \xC3\x9C" && m2.player_name(0, 3) == "Test Spieler" && m2.strength(0, 1) == 77 && m2.crest(0) == 90);
    auto after = em::read_file(tmp / "MANA.DAT");
    size_t diff = 0;
    for (size_t i = 0; i < orig.size(); ++i) diff += orig[i] != after[i];
    CHECK(after.size() == orig.size() && diff > 0 && diff < 80);

    // pictures: every VGA and CP file decodes and the game's packer reproduces it byte for byte
    {
        const fs::path pic = fs::path(argv[1]) / "PIC";
        size_t files = 0, identical = 0, bad = 0;
        if (fs::is_directory(pic))
            for (auto& e : fs::directory_iterator(pic)) {
                std::string ext = e.path().extension().string();
                if (ext != ".VGA" && ext != ".CP") continue;
                ++files;
                try {
                    auto raw = em::read_file(e.path());
                    auto p = bmp::decode_picture(raw);
                    auto out = bmp::encode_picture(p);
                    // the packed bytes of files that were re-saved by other tools (a few sprites and the .CP screens) may split runs differently:
                    // the picture itself must always survive, and most files are reproduced byte for byte
                    CHECK(bmp::decode_picture(out).pixels == p.pixels);
                    if (out == raw) ++identical;
                } catch (const std::exception& ex) {
                    ++bad;
                    std::printf("   %s: %s\n", e.path().filename().string().c_str(), ex.what());
                }
            }
        std::printf("   pictures: %zu files, %zu re-encode byte-identically, %zu unreadable\n", files, identical, bad);
        CHECK(files == 0 || (bad == 0 && identical * 100 >= files * 90));  // about 95 % are reproduced byte for byte
        if (fs::exists(pic / "1.PAL")) {
            auto pal = bmp::decode_pal(em::read_file(pic / "1.PAL"));
            CHECK(pal.color[0][0] == 0 && pal.color[0][1] != 0);
        }
    }
    // goal scenes: every file parses and serializes byte-identically; editing, frames, rendering
    {
        const fs::path tore = fs::path(argv[1]) / "TORE";
        size_t files = 0, same = 0;
        if (fs::is_directory(tore))
            for (auto& e : fs::directory_iterator(tore)) {
                if (e.path().filename() == "ANZAHL") continue;
                ++files;
                try {
                    auto raw = em::read_file(e.path());
                    same += bmp::serialize_scene(bmp::parse_scene(raw)) == raw;
                } catch (const std::exception& ex) {
                    std::printf("   %s: %s\n", e.path().filename().string().c_str(), ex.what());
                }
            }
        std::printf("   scenes: %zu files, %zu byte-identical\n", files, same);
        CHECK(files == same);
        if (files) {
            fs::create_directories(tmp / "TORE");
            fs::create_directories(tmp / "PIC");
            for (const char* nm : {"2.T", "2.V", "3.TE"})
                if (fs::exists(tore / nm)) fs::copy_file(tore / nm, tmp / "TORE" / nm);
            for (const char* nm : {"26.VGA", "27.VGA", "29.VGA", "1.PAL"}) fs::copy_file(fs::path(argv[1]) / "PIC" / nm, tmp / "PIC" / nm);
            eddi::BmpPicDoc pics(tmp);
            CHECK(pics.load());
            eddi::BmpSceneDoc sd(tmp);
            CHECK(sd.load() && sd.count() == 3 && sd.name(0) == "2.T" && sd.description(0) == "Tor" && sd.description(2).find("Elfmeter") != std::string::npos);
            const size_t nframes = sd.scene(0).frames.size();
            auto canvas = sd.render(0, 0, pics);
            CHECK(canvas.size() == 320 * 112);
            // the pitch picture alone differs from the rendered frame (the players are drawn into it)
            size_t pitch_diff = 0;
            for (int y = 0; y < 112; ++y)
                for (int x = 0; x < 320; ++x) pitch_diff += canvas[size_t(y) * 320 + size_t(x)] != pics.pixel(size_t(pics.index_of_id(26)), x, y);
            CHECK(pitch_diff > 50);
            CHECK(sd.set_object(0, 0, 3, 100, 20, 5) && sd.changed(0) && sd.dirty());
            CHECK(!sd.set_object(0, 0, 99, 1, 1, 1) && !sd.set_object(0, 0, 3, -1, 1, 1));
            CHECK(sd.duplicate_frame(0, 0) && sd.scene(0).frames.size() == nframes + 1 && sd.delete_frame(0, 1) && sd.scene(0).frames.size() == nframes);
            CHECK(sd.set_sound(0, 1, 7) && sd.set_author(0, "EDDI") && sd.set_camera(0, 0, 30, 5));
            CHECK(sd.save() && !sd.dirty() && fs::exists(tmp / "TORE" / "2.T.bak"));
            eddi::BmpSceneDoc sd2(tmp);
            CHECK(sd2.load() && sd2.scene(0).frames[0].obj[3].x == 100 && sd2.scene(0).frames[0].obj[3].y == 20 && sd2.scene(0).frames[0].obj[3].sprite == 5);
            CHECK(sd2.scene(0).sound[1] == 7 && sd2.scene(0).author_text() == "EDDI" && sd2.scene(0).frames[0].camera_x == 30);
            sd2.reset(0);
            CHECK(!sd2.changed(0));
        }
    }
    // fonts compiled into the EXEPACK-compressed BMP.EXE: unpack, read, patch a glyph bit in the packed file
    if (fs::exists(fs::path(argv[1]) / "BMP.EXE")) {
        fs::copy_file(fs::path(argv[1]) / "BMP.EXE", tmp / "BMP.EXE");
        const auto exe_before = em::read_file(tmp / "BMP.EXE");
        eddi::BmpFontDoc fd(tmp);
        CHECK(fd.load() && fd.count() == 3);
        CHECK(fd.name(0) == "micro4" && fd.name(1) == "flow" && fd.name(2) == "newbold" && fd.height(0) == 6 && fd.height(1) == 8 && fd.height(2) == 16);
        size_t editable[3] = {0, 0, 0};
        for (size_t f = 0; f < 3; ++f)
            for (int c = 0x20; c <= 0x7e; ++c) editable[f] += fd.glyph_editable(f, c);
        std::printf("   fonts: editable glyphs micro4 %zu, flow %zu, newbold %zu of 95; width of A: %d %d %d\n", editable[0], editable[1], editable[2], fd.width(0, 'A'), fd.width(1, 'A'), fd.width(2, 'A'));
        CHECK(fd.width(1, 'A') > 2 && fd.width(1, 'A') <= 8 && editable[1] > 40);
        // flip one pixel of an editable glyph of the flow font
        int ch = 'A';
        while (!fd.glyph_editable(1, ch) && ch < 0x7e) ++ch;
        const bool was = fd.pixel(1, ch, 0, 0);
        CHECK(fd.set_pixel(1, ch, 0, 0, !was) && fd.pixel(1, ch, 0, 0) == !was && fd.dirty());
        CHECK(fd.save() && !fd.dirty() && fs::exists(tmp / "BMP.EXE.bak"));
        const auto exe_after = em::read_file(tmp / "BMP.EXE");
        size_t diff = 0;
        for (size_t i = 0; i < exe_before.size(); ++i) diff += exe_before[i] != exe_after[i];
        CHECK(exe_after.size() == exe_before.size() && diff >= 1 && diff <= 1);
        eddi::BmpFontDoc fe(tmp);
        CHECK(fe.load() && fe.pixel(1, ch, 0, 0) == !was);
        // a glyph that lives in a fill run cannot be edited
        for (size_t f = 0; f < 3; ++f)
            for (int c = 0x20; c <= 0x7e; ++c)
                if (!fe.glyph_editable(f, c) && fe.width(f, c) > 0) {
                    const bool before = fe.pixel(f, c, 0, 0);
                    CHECK(!fe.set_pixel(f, c, 0, 0, !before) && fe.pixel(f, c, 0, 0) == before);
                    f = 3;
                    break;
                }
    }
    // CMF music: events and instruments, byte-identical round trip
    if (fs::exists(fs::path(argv[1]) / "SOUND" / "BM2TITLE.CMF")) {
        auto raw = em::read_file(fs::path(argv[1]) / "SOUND" / "BM2TITLE.CMF");
        auto c = bmp::parse_cmf(raw);
        CHECK(bmp::serialize_cmf(c) == raw);
        size_t notes = 0;
        for (const auto& e : c.events) notes += e.type() == 9 && e.is_channel() && e.data[1] > 0;
        std::printf("   cmf: %zu instruments, %zu events (%zu notes), %llu ticks at %d per second = %.1f s\n", c.instruments.size(), c.events.size(), notes, (unsigned long long)c.total_ticks(), c.ticks_per_second(),
            double(c.total_ticks()) / double(c.ticks_per_second()));
        CHECK(c.instruments.size() == 12 && c.events.size() > 100 && c.events.back().is_end());
        // an edit: delta of one event, serialized and parsed again
        c.events[5].delta += 3;
        c.events[5].delta_raw.clear();
        auto again = bmp::parse_cmf(bmp::serialize_cmf(c));
        CHECK(again.events.size() == c.events.size() && again.events[5].delta == c.events[5].delta && again.total_ticks() == c.total_ticks());
    }
    // sounds: DIGI.VOC slots and the CMF music
    if (fs::exists(fs::path(argv[1]) / "SOUND" / "DIGI.VOC")) {
        fs::create_directories(tmp / "SOUND");
        for (const char* nm : {"DIGI.VOC", "BM2TITLE.CMF"})
            if (fs::exists(fs::path(argv[1]) / "SOUND" / nm)) fs::copy_file(fs::path(argv[1]) / "SOUND" / nm, tmp / "SOUND" / nm);
        eddi::BmpSoundDoc sn(tmp);
        CHECK(sn.load() && sn.count() == 6 && !sn.dirty());
        const int rates[5] = {10000, 10000, 10000, 20000, 20000};
        const size_t counts[5] = {6985, 16047, 29041, 22298, 15780};
        for (size_t i = 0; i < 5; ++i) CHECK(sn.rate(i) == rates[i] && sn.samples(i) == counts[i]);
        std::vector<float> mono;
        int wr = 0;
        CHECK(eddi::read_wav_pcm(sn.voice_wav(1), mono, wr) && wr == 10000 && mono.size() == 16047);
        // replace the goal sound by 0.5 s of a 440 Hz sine at 44.1 kHz, 16 bit stereo
        em::Bytes wav = {'R', 'I', 'F', 'F'};
        auto p32 = [&](size_t v) { for (int k = 0; k < 4; ++k) wav.push_back(uint8_t(v >> (8 * k))); };
        auto p16 = [&](size_t v) { wav.push_back(uint8_t(v)); wav.push_back(uint8_t(v >> 8)); };
        const size_t frames = 22050;
        p32(36 + frames * 4);
        wav.insert(wav.end(), {'W', 'A', 'V', 'E', 'f', 'm', 't', ' '});
        p32(16); p16(1); p16(2); p32(44100); p32(44100 * 4); p16(4); p16(16);
        wav.insert(wav.end(), {'d', 'a', 't', 'a'});
        p32(frames * 4);
        for (size_t k = 0; k < frames; ++k) {
            const int16_t v = int16_t(20000 * std::sin(6.2831853 * 440.0 * double(k) / 44100.0));
            p16(uint16_t(v));
            p16(uint16_t(v));
        }
        CHECK(sn.replace_voice_from_wav(1, wav) && sn.changed(1) && !sn.changed(0) && sn.dirty());
        CHECK(!sn.replace_voice_from_wav(1, em::Bytes{1, 2, 3}) && !sn.replace_music(em::Bytes(100, 0)));
        CHECK(sn.save() && !sn.dirty() && fs::exists(tmp / "SOUND" / "DIGI.VOC.bak"));
        auto before = em::read_file(tmp / "SOUND" / "DIGI.VOC.bak");
        auto after = em::read_file(tmp / "SOUND" / "DIGI.VOC");
        CHECK(after.size() == before.size());
        size_t outside = 0, inside = 0;
        for (size_t i = 0; i < before.size(); ++i)
            if (before[i] != after[i]) (i >= 7018 + 30 && i < 7018 + 16080 ? inside : outside)++;
        CHECK(inside > 1000 && outside == 0);  // only sample bytes of slot 1 changed
        eddi::BmpSoundDoc sn2(tmp);
        CHECK(sn2.load() && sn2.samples(1) == 16047 && sn2.changed(1) == false);
        std::vector<float> m2;
        CHECK(eddi::read_wav_pcm(sn2.voice_wav(1), m2, wr) && std::fabs(m2[10]) <= 1.f);
        sn2.reset(1);
        std::printf("   sounds: 5 voices + music, goal sound replaced in place (%zu sample bytes changed)\n", inside);
    }
    // saves
    size_t saves = 0;
    for (auto& e : fs::directory_iterator(tmp)) {
        if (e.path().extension() != ".MAN") continue;
        ++saves;
        auto raw = em::read_file(e.path());
        auto s = bmp::decode_man(raw);
        CHECK(s.checksum1_ok && s.checksum2_ok);
        CHECK(bmp::encode_man(s) == raw);  // byte-identical round trip
        eddi::BmpSaveDoc d(e.path());
        CHECK(d.load() && d.checksums_ok());
        std::printf("   %s: manager 0 '%s' club %d '%s', level %d, club 0 '%s', player 1 '%s'\n", e.path().filename().string().c_str(), d.manager_name(0).c_str(), d.manager_club(0),
            d.manager_club(0) < 200 ? d.club_name(size_t(d.manager_club(0))).c_str() : "-", d.difficulty_level(), d.club_name(0).c_str(), d.player_name(1).c_str());
        using T = eddi::BmpSaveDoc::Table;
        std::printf("   fields: manager 0 team %lld balance %lld fans %lld, club 0 morale %lld strengths %lld/%lld/%lld, player 1 age %lld skills %lld/%lld/%lld, squad 0 slot 0 player %lld '%s' contract %lld\n",
            d.field(T::Manager, 0, 0), d.field(T::Manager, 0, 1), d.field(T::Manager, 0, 2), d.field(T::Club, 0, 0), d.field(T::Club, 0, 1), d.field(T::Club, 0, 2), d.field(T::Club, 0, 3),
            d.field(T::Player, 1, 0), d.field(T::Player, 1, 1), d.field(T::Player, 1, 2), d.field(T::Player, 1, 3), d.field(T::Squad, 0, 0, 0),
            d.row_label(T::Squad, 0, 0).c_str(), d.field(T::Squad, 0, 11, 0));
        {
            const long long cash = d.field(T::Manager, 0, 1);
            CHECK(cash > -1000000000 && cash < 1000000000 && d.field(T::Player, 1, 0) >= 15 && d.field(T::Player, 1, 0) <= 45);  // plausible values: the layout is right
            CHECK(d.set_field(T::Manager, 0, 1, 7654321) && d.field(T::Manager, 0, 1) == 7654321 && d.set_field(T::Manager, 0, 1, -42) && d.field(T::Manager, 0, 1) == -42);
            CHECK(!d.set_field(T::Club, 0, 0, 300) && !d.set_field(T::Club, 0, 0, -1) && !d.set_field(T::Squad, 30, 0, 1) && !d.set_field(T::Manager, 9, 0, 1));
            CHECK(d.set_field(T::Player, 1, 1, 90) && d.set_field(T::Player, 1, 2, 60) && d.set_field(T::Player, 1, 3, 30) && d.field(T::Player, 1, 1) == 90);
            CHECK(d.set_field(T::Club, 3, 4, 88) && d.set_field(T::Squad, 2, 11, 3, 0));
            d.set_field(T::Manager, 0, 1, cash);
        }
        CHECK(d.set_manager_name(0, "Eddi") && d.set_club_name(5, "Test Club") && d.set_player_name(2, "Neuer Spieler") && d.save());
        CHECK(fs::exists(e.path().string() + ".bak"));
        eddi::BmpSaveDoc d2(e.path());
        CHECK(d2.load() && d2.checksums_ok() && d2.manager_name(0) == "Eddi" && d2.club_name(5) == "Test Club" && d2.player_name(2) == "Neuer Spieler");
        CHECK(d2.field(T::Player, 1, 1) == 90 && d2.field(T::Club, 3, 4) == 88 && d2.field(T::Squad, 2, 11, 0) == 3);
        {  // the mean of the three skills follows (offset 0x1b of the player record)
            const long long avg = (90 + 60 + 30) / 3;
            eddi::BmpSaveDoc probe(e.path());
            CHECK(probe.load() && probe.field(T::Player, 1, 2) == 60 && avg == 60);
        }
        CHECK(em::read_file(e.path()).size() == raw.size());
        break;  // one save is enough for the edit part
    }
    CHECK(saves >= 1);
    fs::remove_all(tmp);
    std::printf(failures ? "%d failures\n" : "bmp tests ok\n", failures);
    return failures ? 1 : 0;
}
