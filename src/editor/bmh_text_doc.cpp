// SPDX-License-Identifier: GPL-3.0-only
#include "editor/bmh_text_doc.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>

#include "core/safe_write.hpp"

namespace fs = std::filesystem;

namespace eddi {

bool BmhTextDoc::load() {
    fs::path p = folder_ / "TEXTD.BLK";
    std::error_code ec;
    if (!fs::is_regular_file(p, ec)) p = folder_ / "TEXTE.BLK";
    if (!fs::is_regular_file(p, ec)) p = folder_ / "TEXT" / "TEXTD.BLK";  // BM97/BM98
    try {
        em::Bytes d = em::read_file(p);
        if (d.size() < 8) throw em::FormatError("Datei zu kurz");
        header_.assign(d.begin(), d.begin() + 7);
        buffer_size_ = em::le16(d, 1);
        strings_.clear();
        tail_.clear();
        size_t at = 7;
        while (at < d.size()) {
            size_t end = at;
            while (end < d.size() && d[end] != 0) ++end;
            if (end >= d.size()) {  // no terminator: keep the rest as it is
                tail_.assign(reinterpret_cast<const char*>(d.data() + at), d.size() - at);
                break;
            }
            strings_.emplace_back(reinterpret_cast<const char*>(d.data() + at), end - at);
            at = end + 1;
        }
        if (strings_.size() < 1382) throw em::FormatError("weniger als 1382 Texte");
    } catch (const std::exception& e) {
        status_ = p.filename().string() + ": " + e.what();
        return false;
    }
    file_ = p.filename().string();
    original_ = strings_;
    undo_.clear();
    redo_.clear();
    dirty_ = false;
    revision_++;
    status_ = file_ + " geladen: " + std::to_string(strings_.size()) + " Texte";
    return true;
}

size_t BmhTextDoc::data_size() const {
    size_t n = tail_.size();
    for (const auto& s : strings_) n += s.size() + 1;
    return n;
}

size_t BmhTextDoc::changed_count() const {
    size_t n = 0;
    for (size_t i = 0; i < strings_.size(); ++i) n += strings_[i] != original_[i];
    return n;
}

bool BmhTextDoc::save() {
    em::Bytes out = header_;
    for (const auto& s : strings_) {
        out.insert(out.end(), s.begin(), s.end());
        out.push_back(0);
    }
    out.insert(out.end(), tail_.begin(), tail_.end());
    // The game reserves the buffer size of the header for the texts: make it at least as big as the data
    size_t data = out.size() - 7;
    size_t buffer = std::max(buffer_size_, data);
    if (buffer > 65535) {
        status_ = "Die Texte sind zu lang: der Puffer hat nur 16 Bit (höchstens 65535 Bytes)";
        return false;
    }
    out[1] = uint8_t(buffer);
    out[2] = uint8_t(buffer >> 8);
    try {
        if (em::read_file(folder_ / file_) == out) {  // nothing to write
            original_ = strings_;
            dirty_ = false;
            revision_++;
            status_ = file_ + " unverändert";
            return true;
        }
        safe_write(folder_ / file_, out);
    } catch (const std::exception& e) {
        status_ = std::string("Speichern fehlgeschlagen: ") + e.what();
        return false;
    }
    buffer_size_ = buffer;
    header_.assign(out.begin(), out.begin() + 7);
    original_ = strings_;
    dirty_ = false;
    revision_++;
    status_ = file_ + " gespeichert";
    return true;
}

std::string BmhTextDoc::to_display(const std::string& bytes, TextCodec codec) {
    std::string out;
    if (codec == TextCodec::Cp437) {
        for (unsigned char c : bytes) {
            switch (c) {
            case 0x84: out += "ä"; break;
            case 0x94: out += "ö"; break;
            case 0x81: out += "ü"; break;
            case 0xE1: out += "ß"; break;
            case 0x8E: out += "Ä"; break;
            case 0x99: out += "Ö"; break;
            case 0x9A: out += "Ü"; break;
            case 0x5C: out += "\\\\"; break;
            case 10: out += "\\n"; break;
            case 13: out += "\\r"; break;
            default:
                if (c < 32 || c >= 127) {
                    char b[8];
                    std::snprintf(b, sizeof b, "\\x%02X", c);
                    out += b;
                } else {
                    out.push_back(char(c));
                }
            }
        }
        return out;
    }
    for (unsigned char c : bytes) {
        switch (c) {
        case '[': out += "\xC3\x84"; break;   // Ä
        case '\\': out += "\xC3\x96"; break;  // Ö
        case ']': out += "\xC3\x9C"; break;   // Ü
        case '{': out += "\xC3\xA4"; break;   // ä
        case '|': out += "\xC3\xB6"; break;   // ö
        case '}': out += "\xC3\xBC"; break;   // ü
        case '~': out += "\xC3\x9F"; break;   // ß
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        default:
            if (c < 32 || c >= 127) {
                char b[8];
                std::snprintf(b, sizeof b, "\\x%02X", c);
                out += b;
            } else {
                out.push_back(char(c));
            }
        }
    }
    return out;
}

bool BmhTextDoc::from_display(const std::string& s, std::string& out, std::string& why, TextCodec codec) {
    out.clear();
    const bool cp = codec == TextCodec::Cp437;
    for (size_t i = 0; i < s.size();) {
        unsigned char c = static_cast<unsigned char>(s[i]);
        if (c == '\\') {  // escape
            if (i + 1 >= s.size()) {
                why = "Ein Text darf nicht auf einem Rückstrich enden";
                return false;
            }
            char n = s[i + 1];
            if (n == 'n') out.push_back('\n'), i += 2;
            else if (n == 'r') out.push_back('\r'), i += 2;
            else if (n == '\\') out.push_back('\\'), i += 2;  // a literal 0x5C (the game's Ö) can also be typed as the letter
            else if (n == 'x' && i + 3 < s.size() + 0 && std::isxdigit(static_cast<unsigned char>(s[i + 2])) && std::isxdigit(static_cast<unsigned char>(s[i + 3]))) {
                int v = std::stoi(s.substr(i + 2, 2), nullptr, 16);
                if (v == 0) {
                    why = "Das Zeichen \\x00 beendet einen Text und ist nicht erlaubt";
                    return false;
                }
                out.push_back(char(v));
                i += 4;
            } else {
                why = "Unbekannte Schreibweise nach dem Rückstrich (erlaubt: \\n, \\r, \\xNN, \\\\)";
                return false;
            }
            continue;
        }
        if (c < 0x80) {
            if (c < 32) {
                why = "Steuerzeichen bitte als \\n, \\r oder \\xNN schreiben";
                return false;
            }
            // the seven slots of ISO 646-DE can only be typed as the German letters
            if (!cp && (c == '[' || c == ']' || c == '{' || c == '|' || c == '}' || c == '~')) {
                why = std::string("Das Zeichen ") + char(c) + " gibt es im Spiel nicht, dort steht der Umlaut (Ä Ö Ü ä ö ü ß)";
                return false;
            }
            out.push_back(char(c));
            ++i;
            continue;
        }
        if (c == 0xC3 && i + 1 < s.size()) {
            unsigned char n = static_cast<unsigned char>(s[i + 1]);
            char v = 0;
            switch (n) {
            case 0x84: v = cp ? char(0x8E) : '['; break;
            case 0x96: v = cp ? char(0x99) : '\\'; break;
            case 0x9C: v = cp ? char(0x9A) : ']'; break;
            case 0xA4: v = cp ? char(0x84) : '{'; break;
            case 0xB6: v = cp ? char(0x94) : '|'; break;
            case 0xBC: v = cp ? char(0x81) : '}'; break;
            case 0x9F: v = cp ? char(0xE1) : '~'; break;
            }
            if (v) {
                out.push_back(v);
                i += 2;
                continue;
            }
        }
        why = "Dieses Zeichen gibt es im Spiel nicht (nur ASCII und Ä Ö Ü ä ö ü ß)";
        return false;
    }
    return true;
}

bool BmhTextDoc::set_text(size_t i, const std::string& edited) {
    if (i >= strings_.size()) {
        status_ = "Text außerhalb des Bereichs";
        return false;
    }
    std::string bytes, why;
    if (!from_display(edited, bytes, why, codec_)) {
        status_ = why;
        return false;
    }
    if (bytes == strings_[i]) return true;
    undo_.push_back({i, strings_[i]});
    redo_.clear();
    strings_[i] = std::move(bytes);
    touch();
    return true;
}

bool BmhTextDoc::reset(size_t i) {
    if (i >= strings_.size() || strings_[i] == original_[i]) return false;
    undo_.push_back({i, strings_[i]});
    redo_.clear();
    strings_[i] = original_[i];
    touch();
    return true;
}

bool BmhTextDoc::undo() {
    if (undo_.empty()) return false;
    Step s = undo_.back();
    undo_.pop_back();
    redo_.push_back({s.index, strings_[s.index]});
    strings_[s.index] = s.before;
    touch();
    return true;
}

bool BmhTextDoc::redo() {
    if (redo_.empty()) return false;
    Step s = redo_.back();
    redo_.pop_back();
    undo_.push_back({s.index, strings_[s.index]});
    strings_[s.index] = s.before;
    touch();
    return true;
}

} // namespace eddi

namespace eddi {

bool BmhTextDoc::load_reference(const std::filesystem::path& file) {
    try {
        em::Bytes d = em::read_file(file);
        if (d.size() < 8) throw em::FormatError("Datei zu kurz");
        std::vector<std::string> v;
        size_t at = 7;
        while (at < d.size()) {
            size_t end = at;
            while (end < d.size() && d[end] != 0) ++end;
            if (end >= d.size()) break;
            v.emplace_back(reinterpret_cast<const char*>(d.data() + at), end - at);
            at = end + 1;
        }
        if (v.size() < 1382) throw em::FormatError("weniger als 1382 Texte");
        reference_ = std::move(v);
        reference_file_ = file.filename().string();
    } catch (const std::exception& e) {
        status_ = file.filename().string() + ": " + e.what();
        return false;
    }
    revision_++;
    return true;
}

} // namespace eddi
