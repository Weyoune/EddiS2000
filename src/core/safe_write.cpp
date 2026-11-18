// SPDX-License-Identifier: GPL-3.0-only
#include "core/safe_write.hpp"

#include <fstream>
#include <system_error>

namespace eddi {
namespace fs = std::filesystem;

void safe_write(const fs::path& path, const std::vector<uint8_t>& data) {
    std::error_code ec;
    fs::path bak = path;
    bak += ".bak";
    if (fs::exists(path, ec) && !fs::exists(bak, ec)) {
        fs::copy_file(path, bak, ec);
        if (ec) throw WriteError("backup failed: " + bak.string());
    }
    fs::path tmp = path;
    tmp += ".tmp";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out) throw WriteError("cannot create " + tmp.string());
        out.write(reinterpret_cast<const char*>(data.data()), std::streamsize(data.size()));
        out.flush();
        if (!out) {
            out.close();
            fs::remove(tmp, ec);
            throw WriteError("write failed: " + tmp.string());
        }
    }
    // rename over an existing file is not atomic with std::filesystem on every platform, but
    // replacing via rename keeps the old file intact until the new one is complete.
    fs::rename(tmp, path, ec);
    if (ec) {
        // Windows refuses to rename over a read-only/locked target: remove and retry once.
        fs::remove(path, ec);
        fs::rename(tmp, path, ec);
        if (ec) {
            fs::remove(tmp, ec);
            throw WriteError("cannot replace " + path.string());
        }
    }
}

} // namespace eddi
