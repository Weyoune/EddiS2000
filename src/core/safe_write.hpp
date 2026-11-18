// SPDX-License-Identifier: GPL-3.0-only
#pragma once
// Safe file writing for every EddiS2000 module: the original file is copied once to "<file>.bak"
// (an existing .bak is never overwritten), the new content goes to a temporary file next to the
// target and replaces it by rename, so a crash cannot leave a half-written game file.
#include <cstdint>
#include <filesystem>
#include <stdexcept>
#include <vector>

namespace eddi {

struct WriteError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

// Writes `data` to `path`. Creates the .bak first if `path` exists and has no .bak yet.
// Throws WriteError (original untouched) if anything fails.
void safe_write(const std::filesystem::path& path, const std::vector<uint8_t>& data);

} // namespace eddi
