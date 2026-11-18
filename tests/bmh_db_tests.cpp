// SPDX-License-Identifier: GPL-3.0-only
// Tests of the BMH database editor against a real M3D.MAN: pass the BMH game folder as argument.
// The file is copied to a temp folder first; the original is never touched.
#include <cstdio>
#include <filesystem>
#include <set>

#include "editor/bmh_db_doc.hpp"

namespace fs = std::filesystem;
static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

int main(int argc, char** argv) {
    if (argc < 2 || !fs::exists(fs::path(argv[1]) / "M3D.MAN")) {
        std::printf("bmh_db_tests skipped (no M3D.MAN folder given)\n");
        return 0;
    }
    fs::path tmp = fs::temp_directory_path() / "eddi_bmh_db_test";
    fs::remove_all(tmp);
    fs::create_directories(tmp);
    fs::copy_file(fs::path(argv[1]) / "M3D.MAN", tmp / "M3D.MAN");
    auto orig = em::read_file(tmp / "M3D.MAN");

    // The format round-trips byte-identically.
    CHECK(bmh::encode_database(bmh::decode_database(orig)) == orig);

    eddi::BmhDbDoc doc(tmp);
    CHECK(doc.load());
    CHECK(doc.club_count() == 419 && doc.player_count() == 2574);
    CHECK(!doc.dirty());

    // Squad ownership: every league club has players and no player is owned twice.
    size_t owned = 0;
    for (int c = 0; c < 138; ++c) owned += doc.players_of(c).size();
    CHECK(owned > 138 * 11);
    std::set<size_t> seen;
    for (int c = 0; c < 138; ++c)
        for (size_t id : doc.players_of(c)) CHECK(seen.insert(id).second);

    // Unchanged save leaves the file identical; no .bak is made for a new/unchanged state? (it is, once)
    CHECK(doc.save());
    CHECK(em::read_file(tmp / "M3D.MAN") == orig);

    // Edit a player: values survive save + reload, unknown bits stay.
    size_t id = doc.players_of(0).front();
    auto before = doc.database().players[id];
    eddi::PlayerValues v = doc.player(id);
    v.name = "TESTER";
    v.age = 30;
    v.form = 50;
    v.technique = 70;
    v.condition = 80;
    v.skills[2] = 3;
    v.position = 3;
    CHECK(doc.set_player(id, v));
    CHECK(doc.dirty());
    eddi::PlayerValues bad = v;
    bad.age = 99;
    CHECK(!doc.set_player(id, bad));
    CHECK(doc.save());
    CHECK(fs::exists(tmp / "M3D.MAN.bak"));
    eddi::BmhDbDoc re(tmp);
    CHECK(re.load());
    auto w = re.player(id);
    CHECK(w.name == "TESTER" && w.age == 30 && w.form == 50 && w.technique == 70 && w.condition == 80 && w.skills[2] == 3 && w.position == 3);
    CHECK((re.database().players[id].w35c & ~0x1FFFFFu) == (before.w35c & ~0x1FFFFFu));
    CHECK(re.club_of(id) == 0);

    // Umlaut name goes through ISO 646-DE
    v.name = "M\xC3\x9CLLER";
    CHECK(re.set_player(id, v) && re.player(id).name == v.name);

    // Club edit incl. short name
    CHECK(re.set_club(0, re.club_name(0), 5, 0, 3));
    CHECK(re.club_kit(0) == 5 && re.club_short_name(0).size() == 3);
    CHECK(!re.set_club(0, "X", 5, 0, 3));  // short range longer than the name

    // Move a player to another club and back by swapping
    size_t other = re.players_of(1).front();
    CHECK(re.move_player(id, 1, int(other)));
    CHECK(re.club_of(id) == 1 && re.club_of(other) == 0);
    CHECK(re.save());
    eddi::BmhDbDoc again(tmp);
    CHECK(again.load() && again.club_of(id) == 1);

    fs::remove_all(tmp);
    std::printf(failures ? "%d failures\n" : "bmh db tests ok\n", failures);
    return failures ? 1 : 0;
}
