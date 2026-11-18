// SPDX-License-Identifier: GPL-3.0-only
#pragma once
// Document logic of the BMH text editor for TEXTD.BLK (German) and TEXTE.BLK (English edition): the 1382 (DIAMOND: 1383)
// strings of the game, indexed by their running number. Format (OpenBMH docs/formats/TEXTD.md): a 7 byte header (u8
// identifier, u16 buffer size, u32 unknown) and the NUL-terminated strings back to back. The game scans the strings into a
// pointer table, so a text may become longer or shorter; the buffer size of the header grows with the data when needed.
// No user interface.
//
// Editing form: a text is shown and typed as UTF-8. The seven ISO 646-DE slots hold the German special characters
// ([ \ ] { | } ~ = Ä Ö Ü ä ö ü ß), so those are shown as the letters. Bytes the editor cannot show (control characters and
// codes of 127 and above, such as the line break 10) are written as \n, \r or \xNN; a typed backslash starts such an escape.
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "formats/binary.hpp"

namespace eddi {

// Character code of the texts: Bundesliga Manager Hattrick uses ISO 646-DE (the slots [ \ ] { | } ~ hold the umlauts), the Windows
// games BM97/BM98 a CP437 style code (ä = 0x84, ö = 0x94, ü = 0x81, ß = 0xE1, Ä = 0x8E, Ö = 0x99, Ü = 0x9A).
enum class TextCodec { Iso646De, Cp437 };

class BmhTextDoc {
public:
    explicit BmhTextDoc(const std::filesystem::path& game_folder, TextCodec codec = TextCodec::Iso646De) : folder_(game_folder), codec_(codec) {}

    bool load();    // TEXTD.BLK, or TEXTE.BLK if there is none
    bool save();    // with one-time .bak; the header's buffer size grows if the texts got longer
    void revert() { load(); }
    bool dirty() const { return dirty_; }
    unsigned revision() const { return revision_; }
    const std::string& status() const { return status_; }
    const std::string& file_name() const { return file_; }

    size_t count() const { return strings_.size(); }
    const std::string& bytes(size_t i) const { return strings_.at(i); }      // raw ISO 646-DE bytes
    std::string display(size_t i) const { return to_display(strings_.at(i), codec_); }
    std::string original_display(size_t i) const { return to_display(original_.at(i), codec_); }
    bool changed(size_t i) const { return strings_.at(i) != original_.at(i); }
    size_t changed_count() const;

    // A second file (for example the English TEXTE.BLK) for a side by side look; read only
    bool load_reference(const std::filesystem::path& file);
    bool has_reference() const { return !reference_.empty(); }
    std::string reference_display(size_t i) const { return i < reference_.size() ? to_display(reference_[i], codec_) : std::string(); }
    const std::string& reference_name() const { return reference_file_; }

    // Sets a text from its editing form; false and status() if it contains characters the game cannot show
    bool set_text(size_t i, const std::string& edited);
    bool reset(size_t i);       // back to the text of the file as it was loaded
    bool undo();
    bool redo();
    bool can_undo() const { return !undo_.empty(); }
    bool can_redo() const { return !redo_.empty(); }

    // Buffer: the game reserves `buffer_size()` bytes for all texts; the data takes `data_size()`
    size_t buffer_size() const { return buffer_size_; }
    size_t data_size() const;

    static std::string to_display(const std::string& bytes, TextCodec codec = TextCodec::Iso646De);
    static bool from_display(const std::string& edited, std::string& bytes, std::string& why, TextCodec codec = TextCodec::Iso646De);

private:
    std::filesystem::path folder_;
    TextCodec codec_ = TextCodec::Iso646De;
    std::filesystem::path path_;   // the file that was loaded
    std::string file_;
    em::Bytes header_;   // 7 bytes
    std::vector<std::string> strings_, original_;
    std::vector<std::string> reference_;
    std::string reference_file_;
    std::string tail_;   // bytes after the last NUL (normally none)
    size_t buffer_size_ = 0;
    bool dirty_ = false;
    unsigned revision_ = 0;
    std::string status_;
    struct Step {
        size_t index;
        std::string before;
    };
    std::vector<Step> undo_, redo_;
    void touch() { dirty_ = true; revision_++; }
};

} // namespace eddi
