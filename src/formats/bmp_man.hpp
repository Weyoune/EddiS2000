// SPDX-License-Identifier: GPL-3.0-only
#pragma once
// Save games (*.MAN) of Bundesliga Manager Professional. Format as documented in the (MIT licensed) port
// "bundesliga-manager-rs" (docs/re/savegame.md, reconstructed from BMMAIN.EXE) and verified here on real files:
//   0x00 25 bytes signature "WeRnEr_krahe~&~JeNs_onnen", 0x19 ">V2\0", 0x1d u32 save id, 0x21 pad byte, 0x22 start key K0,
//   0x23 .. 0x6d65 encrypted blocks, 0x6d66 raw checksum #1, 0x6d67 .. 0x863f encrypted blocks, 0x8640 raw checksum #2, 12 raw tail bytes.
//   Cipher per plaintext byte p: c = K + (K xor p), K += 0xd7 (decryption p = (c - K) xor K); the checksums are K0 + sum of the plaintext
//   (#1 up to 0x6d65, #2 over everything) and are not part of the key stream.
// Only the fixed size (34381 bytes, empty string table) is supported. Blocks that are not interpreted stay as they are.
#include <cstdint>

#include "formats/binary.hpp"

namespace bmp {

using em::Bytes;

constexpr size_t kManSize = 34381, kChecksum1 = 0x6d66, kChecksum2 = 0x8640, kStreamStart = 0x23;

struct ManSave {
    Bytes header;        // bytes 0 .. 0x22 as in the file (signature, version, save id, pad byte, K0)
    uint8_t key0 = 0;
    Bytes plain;         // decrypted blocks; index p corresponds to file offset p + 0x23 (before checksum #1) or p + 0x24 (behind it)
    Bytes tail;          // 12 raw bytes behind checksum #2
    bool checksum1_ok = false, checksum2_ok = false;

    // file offset -> index in `plain`
    static size_t index_of(size_t file_offset) { return file_offset < kChecksum1 ? file_offset - kStreamStart : file_offset - kStreamStart - 1; }
    uint8_t* at(size_t file_offset) { return plain.data() + index_of(file_offset); }
    const uint8_t* at(size_t file_offset) const { return plain.data() + index_of(file_offset); }
};

ManSave decode_man(const Bytes& file);   // throws em::FormatError
Bytes encode_man(const ManSave& s);      // recomputes both checksums

} // namespace bmp
