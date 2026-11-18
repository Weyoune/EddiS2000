// SPDX-License-Identifier: GPL-3.0-only
#pragma once
// BMH.exe (DOS/4GW "LE" linear executable) as a data file: load_le() loads every object at its link address
// and applies the internal fixups, so addresses are the "LE addresses" used in the OpenBMH docs (e.g. 0xa3357).
// Ported from OpenBMH (src/formats/le.*) without the rule base patching, because the editor only reads
// graphics tables from it.
#include <cstdint>
#include <filesystem>
#include <string>

#include "formats/binary.hpp"

namespace bmh {

class LeImage {
public:
    uint32_t base() const { return base_; }
    uint32_t size() const { return uint32_t(bytes_.size()); }
    bool contains(uint32_t address) const { return address >= base_ && address - base_ < bytes_.size(); }
    uint8_t u8(uint32_t address) const { return bytes_.at(address - base_); }
    uint16_t u16(uint32_t address) const { return uint16_t(u8(address) | u8(address + 1) << 8); }
    uint32_t u32(uint32_t address) const { return uint32_t(u16(address)) | uint32_t(u16(address + 2)) << 16; }
    std::string cstring(uint32_t address) const;  // NUL terminated, ISO 646-DE bytes
    friend LeImage load_le(const std::filesystem::path& path);

private:
    uint32_t base_ = 0;
    em::Bytes bytes_;
};

// Throws em::FormatError for files that are not LE executables or use external fixups.
LeImage load_le(const std::filesystem::path& path);

}  // namespace bmh
