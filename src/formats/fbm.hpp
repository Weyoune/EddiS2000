// SPDX-License-Identifier: GPL-3.0-only
#pragma once
// BMH savegame (.FBM): plain header + magic, stream encrypted with a rolling key, checksum byte.
// decode + encode round-trips byte-identically. Layout: see fbm.cpp and OpenBMH docs/formats/FBM.md.
#include <cstdint>
#include <vector>

#include "formats/binary.hpp"
#include "formats/m3d.hpp"

namespace bmh {

struct SaveBlock {
    uint32_t address = 0;  // address of the global in BMH.exe V2.24 (names the block)
    bool heap = false;
    size_t offset = 0;     // inside SaveFile::state
    size_t size = 0;
};

struct SaveFile {
    Bytes prefix;          // everything before the encrypted stream (plain header, magic, ids, version, key)
    uint8_t key = 0;
    uint8_t checksum = 0;
    bool checksum_ok = false;
    Bytes state;           // the 125 blocks, decrypted, fixed length
    Bytes pools[4];        // trailer: clubs, players, referees, stadiums (same as M3D.MAN)
    Bytes tail;            // OpenBMH extension behind the trailer, kept as is
    std::vector<SaveBlock> blocks;

    const SaveBlock& block(uint32_t address) const;
    uint8_t* data(uint32_t address) { return state.data() + block(address).offset; }
    const uint8_t* data(uint32_t address) const { return state.data() + block(address).offset; }
};

void fbm_decrypt(uint8_t* data, size_t n, uint8_t key);
void fbm_encrypt(uint8_t* data, size_t n, uint8_t key);

SaveFile decode_savegame(const Bytes& file, const DbCounts& counts = {});
Bytes encode_savegame(const SaveFile& s);  // recomputes the checksum

} // namespace bmh
