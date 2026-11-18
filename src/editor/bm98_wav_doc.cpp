// SPDX-License-Identifier: GPL-3.0-only
#include "editor/bm98_wav_doc.hpp"

#include <algorithm>
#include <cstring>
#include <fstream>

#include "core/safe_write.hpp"
#include "formats/binary.hpp"

namespace fs = std::filesystem;

namespace eddi {

WavInfo parse_wav(const std::vector<uint8_t>& d, uint64_t file_size) {
    WavInfo w;
    if (file_size == 0) file_size = d.size();
    w.bytes = file_size;
    if (d.size() < 12 || std::memcmp(d.data(), "RIFF", 4) != 0 || std::memcmp(d.data() + 8, "WAVE", 4) != 0) return w;
    size_t at = 12;
    size_t data_bytes = 0;
    bool fmt = false, data = false;
    while (at + 8 <= d.size()) {
        size_t len = size_t(em::le32(d, at + 4));
        if (std::memcmp(d.data() + at, "fmt ", 4) == 0 && len >= 16 && at + 8 + 16 <= d.size()) {
            w.format = em::le16(d, at + 8);
            w.channels = em::le16(d, at + 10);
            w.rate = int(em::le32(d, at + 12));
            w.bits = em::le16(d, at + 22);
            fmt = true;
        } else if (std::memcmp(d.data() + at, "data", 4) == 0) {
            data_bytes = size_t(std::min<uint64_t>(len, file_size - (at + 8)));  // tolerate a data length larger than the file
            data = true;
        }
        at += 8 + len + (len & 1);
    }
    w.valid = fmt && data && w.channels > 0 && w.rate > 0 && w.bits > 0;
    if (w.valid) w.seconds = double(data_bytes) / (double(w.rate) * w.channels * (w.bits / 8.0));
    return w;
}

const std::vector<std::string>& Bm98WavDoc::folders() {
    static const std::vector<std::string> f = {"SOUNDS", "KOMMENT", "CDSOUND"};
    return f;
}

bool Bm98WavDoc::load(size_t folder) {
    files_.clear();
    if (folder >= folders().size()) return false;
    fs::path dir = root_ / folders()[folder];
    std::error_code ec;
    if (!fs::is_directory(dir, ec)) {
        status_ = folders()[folder] + " gibt es in diesem Spiel nicht";
        return false;
    }
    std::vector<fs::path> paths;
    for (const auto& e : fs::directory_iterator(dir, ec)) {
        std::string ext = e.path().extension().string();
        std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return char(std::tolower(c)); });
        if (e.is_regular_file(ec) && ext == ".wav") paths.push_back(e.path());
    }
    std::sort(paths.begin(), paths.end());
    for (const auto& p : paths) {
        WavInfo w;
        try {
            // only the header is needed: read the first 4 KB
            std::ifstream in(p, std::ios::binary);
            em::Bytes head(4096);
            in.read(reinterpret_cast<char*>(head.data()), std::streamsize(head.size()));
            head.resize(size_t(in.gcount()));
            w = parse_wav(head, fs::file_size(p));
        } catch (const std::exception&) {
        }
        w.path = p;
        files_.push_back(w);
    }
    status_ = std::to_string(files_.size()) + " Dateien in " + folders()[folder];
    return true;
}

bool Bm98WavDoc::replace(size_t i, const fs::path& source) {
    if (i >= files_.size()) {
        status_ = "Datei außerhalb des Bereichs";
        return false;
    }
    try {
        em::Bytes data = em::read_file(source);
        WavInfo n = parse_wav(data);
        if (!n.valid || n.format != 1) {
            status_ = "Das ist keine unkomprimierte WAV-Datei (PCM)";
            return false;
        }
        safe_write(files_[i].path, data);
        n.path = files_[i].path;
        const WavInfo old = files_[i];
        files_[i] = n;
        status_ = "Ersetzt";
        if (old.valid && (old.rate != n.rate || old.bits != n.bits || old.channels != n.channels))
            status_ += " (anderes Format als das Original: " + std::to_string(old.rate) + " Hz " + std::to_string(old.bits) + " Bit " + std::to_string(old.channels) + " Kanal/Kanäle)";
    } catch (const std::exception& e) {
        status_ = std::string("Ersetzen fehlgeschlagen: ") + e.what();
        return false;
    }
    return true;
}

bool Bm98WavDoc::changed(size_t i) const {
    std::error_code ec;
    return i < files_.size() && fs::exists(files_[i].path.string() + ".bak", ec);
}

} // namespace eddi
