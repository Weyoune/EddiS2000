// SPDX-License-Identifier: GPL-3.0-only
// Tests of the EddiS2000 core: game detection and safe writing (no game data needed).
#include <cstdio>
#include <filesystem>
#include <fstream>

#include "core/game_module.hpp"
#include "core/safe_write.hpp"

namespace fs = std::filesystem;
static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); ++failures; } } while (0)

static void touch(const fs::path& p) { fs::create_directories(p.parent_path()); std::ofstream(p, std::ios::binary) << "x"; }

int main() {
    fs::path root = fs::temp_directory_path() / "eddi_core_test";
    fs::remove_all(root);

    // detection
    touch(root / "em" / "EM.EXE");
    CHECK(eddi::detect_game(root / "em").id == eddi::GameId::None);  // KB missing
    fs::create_directories(root / "em" / "KB");
    auto em = eddi::detect_game(root / "em");
    CHECK(em.id == eddi::GameId::EishockeyManager);
    CHECK(!em.pages.empty());
    touch(root / "bmh" / "BMH.EXE");
    touch(root / "bmh" / "M3D.MAN");
    CHECK(eddi::detect_game(root / "bmh").id == eddi::GameId::BundesligaManagerHattrick);
    fs::create_directories(root / "parent");
    CHECK(eddi::find_game(root / "parent").id == eddi::GameId::None);
    touch(root / "parent" / "BMH" / "BMH.EXE");
    touch(root / "parent" / "BMH" / "M3D.MAN");
    CHECK(eddi::find_game(root / "parent").id == eddi::GameId::BundesligaManagerHattrick);

    // safe write: first write makes a .bak of the original, later writes keep that .bak
    fs::path f = root / "file.bin";
    eddi::safe_write(f, {1, 2, 3});                 // new file: no .bak
    CHECK(!fs::exists(root / "file.bin.bak"));
    eddi::safe_write(f, {4, 5});                    // existing: .bak = {1,2,3}
    CHECK(fs::exists(root / "file.bin.bak") && fs::file_size(root / "file.bin.bak") == 3);
    eddi::safe_write(f, {6});                       // .bak must stay the very first state
    CHECK(fs::file_size(root / "file.bin.bak") == 3 && fs::file_size(f) == 1);
    CHECK(!fs::exists(root / "file.bin.tmp"));

    fs::remove_all(root);
    std::printf(failures ? "%d failures\n" : "core tests ok\n", failures);
    return failures ? 1 : 0;
}
