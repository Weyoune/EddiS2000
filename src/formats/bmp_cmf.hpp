// SPDX-License-Identifier: GPL-3.0-only
#pragma once
// Creative Music Files (*.CMF) of Bundesliga Manager Professional (SOUND\BM2TITLE.CMF). Format as documented in docs/re/cmf.md of the MIT licensed port
// "bundesliga-manager-rs": "CTMF" header (u16 offsets of the instrument block (+6) and of the music block (+8), ticks per second (+0x0c), instrument count (+0x24)),
// 16 byte FM instrument records, then a MIDI track body without the "MTrk" header (variable length delta time before every event, running status allowed).
// The parser keeps every detail needed to write an unmodified file back byte for byte.
#include <array>
#include <cstdint>
#include <vector>

#include "formats/binary.hpp"

namespace bmp {

using em::Bytes;

struct CmfEvent {
    uint32_t delta = 0;     // ticks since the previous event
    Bytes delta_raw;        // the delta as stored (kept while the delta is not edited)
    uint8_t status = 0;     // full status byte (also when the file used running status)
    bool explicit_status = true;   // the file stored the status byte (false = running status)
    Bytes data;             // channel messages: data bytes; meta events: type, length (varlen), payload; sysex: length (varlen), payload
    bool is_channel() const { return status >= 0x80 && status < 0xF0; }
    int type() const { return status >> 4; }          // 8 note off, 9 note on, 0xB controller, 0xC program ...
    int channel() const { return status & 15; }
    bool is_end() const { return status == 0xFF && !data.empty() && data[0] == 0x2F; }
};

struct Cmf {
    Bytes header;                                  // bytes 0 .. instrument block (header, strings)
    std::vector<std::array<uint8_t, 16>> instruments;
    Bytes between;                                 // bytes between the instrument block and the music block (normally empty)
    std::vector<CmfEvent> events;
    Bytes tail;                                    // anything behind the end-of-track event
    int ticks_per_second() const { return em::le16(header, 0x0c); }
    void set_ticks_per_second(int v) { header[0x0c] = uint8_t(v); header[0x0d] = uint8_t(v >> 8); }
    uint64_t total_ticks() const;                  // sum of all deltas
};

Cmf parse_cmf(const Bytes& file);          // throws em::FormatError
Bytes serialize_cmf(const Cmf& c);         // byte-identical for an unmodified file
Bytes encode_varlen(uint32_t v);

} // namespace bmp
