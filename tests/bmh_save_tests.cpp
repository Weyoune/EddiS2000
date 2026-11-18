// SPDX-License-Identifier: GPL-3.0-only
// Tests of the BMH savegame editor: pass one or more .FBM files. Each is copied to a temp folder.
#include <cstdio>
#include <filesystem>

#include "core/safe_write.hpp"
#include "editor/bmh_save_doc.hpp"

namespace fs = std::filesystem;
static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

static void test_one(const fs::path& src) {
    std::printf("-- %s\n", src.filename().string().c_str());
    fs::path tmp = fs::temp_directory_path() / "eddi_bmh_save_test";
    fs::remove_all(tmp);
    fs::create_directories(tmp);
    fs::path f = tmp / src.filename();
    fs::copy_file(src, f);
    auto orig = em::read_file(f);

    // container round trip: decode + encode gives the identical file
    bmh::SaveFile s = bmh::decode_savegame(orig);
    CHECK(s.checksum_ok);
    CHECK(bmh::encode_savegame(s) == orig);

    eddi::BmhSaveDoc doc(f);
    CHECK(doc.load());
    CHECK(doc.manager_count() >= 1 && doc.manager_count() <= 5);
    CHECK(!doc.manager_name(0).empty());
    CHECK(doc.club_count() == 419 && !doc.club_name(0).empty());
    std::printf("   manager 0: %s, club %d (%s), balance %d EU\n", doc.manager_name(0).c_str(), doc.manager_club(0),
                doc.manager_club(0) >= 0 ? doc.club_name(size_t(doc.manager_club(0))).c_str() : "-", doc.balance(0));

    // sanity of the decoded players: all values inside the original ranges
    size_t bad = 0;
    for (size_t id = 0; id < doc.player_count(); ++id) {
        auto v = doc.player(id);
        if (!eddi::check_player(v).empty()) ++bad;
    }
    CHECK(bad == 0);
    size_t owned = 0;
    for (int c = 0; c < 138; ++c) owned += doc.players_of(c).size();
    CHECK(owned > 138 * 10);

    // unchanged save keeps the file identical
    CHECK(doc.save());
    CHECK(em::read_file(f) == orig);

    // edits: balance, manager name, player
    int old_balance = doc.balance(0);
    CHECK(doc.set_balance(0, old_balance + 1000000));
    CHECK(doc.set_manager_name(0, "EDDI TESTER"));
    size_t id = doc.players_of(doc.manager_club(0) >= 0 ? doc.manager_club(0) : 0).front();
    auto v = doc.player(id);
    v.name = "NEUER NAME";
    v.technique = 99;
    v.condition = 98;
    CHECK(doc.set_player(id, v));
    auto bad_v = v;
    bad_v.technique = 120;
    CHECK(!doc.set_player(id, bad_v));
    CHECK(doc.dirty() && doc.save() && !doc.dirty());
    CHECK(fs::exists(fs::path(f.string() + ".bak")));
    CHECK(em::read_file(fs::path(f.string() + ".bak")) == orig);

    eddi::BmhSaveDoc re(f);
    CHECK(re.load() && re.checksum_was_ok());
    CHECK(re.balance(0) == old_balance + 1000000);
    CHECK(re.manager_name(0) == "EDDI TESTER");
    auto w = re.player(id);
    CHECK(w.name == "NEUER NAME" && w.technique == 99 && w.condition == 98);
    // names of referees and stadiums, swap of two players between AI clubs
    {
        eddi::BmhSaveDoc n(f);
        CHECK(n.load());
        CHECK(n.set_name(eddi::NameKind::Stadium, 1, "TEST ARENA"));
        int human = n.manager_club(0);
        int c1 = -1, c2 = -1;
        for (int c = 0; c < 138 && c2 < 0; ++c)
            if (!n.club_is_human(c) && !n.players_of(c).empty()) (c1 < 0 ? c1 : c2) = c;
        size_t pa = n.players_of(c1).front(), pb = n.players_of(c2).front();
        CHECK(n.swap_players(pa, pb) && n.club_of(pa) == c2 && n.club_of(pb) == c1);
        if (human >= 0) CHECK(!n.swap_players(n.players_of(human).front(), pb));
        CHECK(n.save());
        eddi::BmhSaveDoc m(f);
        CHECK(m.load() && m.name(eddi::NameKind::Stadium, 1) == "TEST ARENA" && m.club_of(pa) == c2 && m.club_of(pb) == c1);
        CHECK(m.balance(0) == old_balance + 1000000);
    }
    // money fields, league table figures and raw access
    {
        eddi::BmhSaveDoc n(f);
        CHECK(n.load());
        int fd = n.fixed_deposit(0), st = n.stocks(0);
        CHECK(n.set_fixed_deposit(0, fd + 5) && n.set_stocks(0, st + 7));
        if (n.has_records()) {
            auto r = n.record(3);
            r.points += 4;
            r.goals_for += 2;
            CHECK(n.set_record(3, r));
            r.points = 70000;
            CHECK(!n.set_record(3, r));
        }
        int bd = n.club_badge(3);
        auto bcells = n.badge_cells();
        CHECK(bcells.size() == 419 && bcells[3] == bd);
        CHECK(n.set_club_badge(3, 20) && n.club_badge(3) == 20 && !n.set_club_badge(3, 600) && !n.set_club_badge(-1, 1));
        auto blocks = n.block_list();
        CHECK(blocks.size() > 100);
        size_t seed = 0;
        for (size_t i = 0; i < blocks.size(); ++i)
            if (blocks[i].address == 0xbd8f4) seed = i;
        CHECK(n.write_raw(seed, 0, 4, 0x12345678));
        CHECK(!n.write_raw(seed, 2, 4, 1) && !n.write_raw(seed, 0, 1, 300));
        CHECK(n.save());
        eddi::BmhSaveDoc m(f);
        CHECK(m.load() && m.fixed_deposit(0) == fd + 5 && m.stocks(0) == st + 7);
        CHECK(m.club_badge(3) == 20 && m.club_badge(4) == n.club_badge(4));
        if (m.has_records()) {
            std::printf("   league records present: team 3 points %d\n", m.record(3).points);
            CHECK(m.record(3).points == n.record(3).points);
        }
        auto mb = m.block_bytes(seed);
        CHECK(mb[0] == 0x78 && mb[3] == 0x12);
    }
    // nothing else changed: a second player is identical to the original file's
    eddi::BmhSaveDoc base(src);
    CHECK(base.load());
    size_t other = id == 0 ? 1 : 0;
    CHECK(base.player(other).name == re.player(other).name && base.player(other).technique == re.player(other).technique);
    CHECK(base.club_name(5) == re.club_name(5));
    fs::remove_all(tmp);
}

int main(int argc, char** argv) {
    if (argc < 2) {
        std::printf("bmh_save_tests skipped (no savegame given)\n");
        return 0;
    }
    for (int i = 1; i < argc; ++i)
        if (fs::exists(argv[i])) test_one(argv[i]);
    std::printf(failures ? "%d failures\n" : "bmh save tests ok\n", failures);
    return failures ? 1 : 0;
}
