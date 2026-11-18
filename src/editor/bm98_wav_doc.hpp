// SPDX-License-Identifier: GPL-3.0-only
#pragma once
// Sound files of Bundesliga Manager 97/98: plain RIFF/WAVE files in SOUNDS\ (effects), KOMMENT\ (commentator) and CDSOUND\
// (crowd/atmosphere). The editor lists them, shows their format and replaces a file with another WAVE file (the old one is kept
// once as <name>.bak). No user interface.
#include <filesystem>
#include <string>
#include <vector>

namespace eddi {

struct WavInfo {
    std::filesystem::path path;
    uint64_t bytes = 0;
    bool valid = false;       // RIFF/WAVE with a readable fmt and data chunk
    int format = 0;           // 1 = PCM
    int channels = 0, rate = 0, bits = 0;
    double seconds = 0;
};

// Reads the header of a WAVE file held in memory (no file access).
WavInfo parse_wav(const std::vector<uint8_t>& data, uint64_t file_size = 0);

class Bm98WavDoc {
public:
    static const std::vector<std::string>& folders();  // "SOUNDS", "KOMMENT", "CDSOUND"
    explicit Bm98WavDoc(const std::filesystem::path& game_folder) : root_(game_folder) {}
    bool load(size_t folder);                      // scans the folder; false if it does not exist
    size_t count() const { return files_.size(); }
    const WavInfo& at(size_t i) const { return files_.at(i); }
    // Replaces file i with the WAVE file `source`. Only PCM files are accepted; the sample format of the original need not match,
    // but a different one is reported in the status (the game plays all files through the same driver).
    bool replace(size_t i, const std::filesystem::path& source);
    bool changed(size_t i) const;                  // a .bak exists
    const std::string& status() const { return status_; }

private:
    std::filesystem::path root_;
    std::vector<WavInfo> files_;
    std::string status_;
};

} // namespace eddi
