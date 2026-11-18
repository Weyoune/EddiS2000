// SPDX-License-Identifier: GPL-3.0-only
#include "editor/bmp_sound_doc.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "core/safe_write.hpp"

namespace fs = std::filesystem;

namespace eddi {
namespace {

constexpr size_t kSlotLength[5] = {7018, 16080, 29084, 22331, 15813};
const char* const kNames[6] = {"Pfiff (Karten)", "Torjubel", "Publikum (Schleife)", "Verletzung", "Chance vergeben", "Titelmusik"};

void put16(em::Bytes& b, size_t v) {
    b.push_back(uint8_t(v));
    b.push_back(uint8_t(v >> 8));
}
void put32(em::Bytes& b, size_t v) {
    put16(b, v & 0xFFFF);
    put16(b, v >> 16);
}

} // namespace

bool read_wav_pcm(const em::Bytes& d, std::vector<float>& mono, int& rate) {
    if (d.size() < 44 || std::memcmp(d.data(), "RIFF", 4) != 0 || std::memcmp(d.data() + 8, "WAVE", 4) != 0) return false;
    size_t at = 12;
    int format = 0, channels = 0, bits = 0;
    rate = 0;
    const uint8_t* data = nullptr;
    size_t data_len = 0;
    while (at + 8 <= d.size()) {
        size_t len = size_t(em::le32(d, at + 4));
        if (std::memcmp(d.data() + at, "fmt ", 4) == 0 && len >= 16 && at + 24 <= d.size()) {
            format = em::le16(d, at + 8);
            channels = em::le16(d, at + 10);
            rate = int(em::le32(d, at + 12));
            bits = em::le16(d, at + 22);
        } else if (std::memcmp(d.data() + at, "data", 4) == 0) {
            data = d.data() + at + 8;
            data_len = std::min(len, d.size() - (at + 8));
        }
        at += 8 + len + (len & 1);
    }
    if (format != 1 || (channels != 1 && channels != 2) || (bits != 8 && bits != 16) || rate <= 0 || !data) return false;
    const size_t frame = size_t(channels) * size_t(bits / 8);
    const size_t n = data_len / frame;
    mono.assign(n, 0.f);
    for (size_t i = 0; i < n; ++i) {
        float sum = 0;
        for (int c = 0; c < channels; ++c) {
            const uint8_t* p = data + i * frame + size_t(c) * size_t(bits / 8);
            sum += bits == 8 ? (float(p[0]) - 128.f) / 128.f : float(int16_t(p[0] | p[1] << 8)) / 32768.f;
        }
        mono[i] = sum / float(channels);
    }
    return n > 0;
}

bool BmpSoundDoc::parse_voc() {
    size_t at = 0;
    for (size_t s = 0; s < kVoices; ++s) {
        Slot& sl = slot_[s];
        sl.begin = at;
        sl.length = kSlotLength[s];
        if (at + sl.length > voc_.size() || std::memcmp(voc_.data() + at, "Creative Voice File\x1a", 20) != 0) return false;
        size_t p = at + em::le16(voc_, at + 0x14);   // first block
        bool found = false;
        while (p < at + sl.length) {
            const uint8_t type = voc_[p];
            if (type == 0) break;
            if (p + 4 > at + sl.length) return false;
            const size_t len = size_t(voc_[p + 1]) | size_t(voc_[p + 2]) << 8 | size_t(voc_[p + 3]) << 16;
            if (type == 1 && !found) {
                if (len < 2 || voc_[p + 5] != 0) return false;  // only 8 bit PCM
                sl.rate = int(1000000 / (256 - voc_[p + 4]));
                sl.data = p + 6;
                sl.count = len - 2;
                found = true;
            }
            p += 4 + len;
        }
        if (!found || sl.data + sl.count > at + sl.length) return false;
        at += sl.length;
    }
    return at == voc_.size();
}

bool BmpSoundDoc::load() {
    voc_ok_ = cmf_ok_ = false;
    std::error_code ec;
    status_.clear();
    if (fs::is_regular_file(dir_ / "DIGI.VOC", ec)) {
        try {
            voc_ = em::read_file(dir_ / "DIGI.VOC");
            voc_orig_ = voc_;
            voc_ok_ = parse_voc();
            if (!voc_ok_) status_ = "DIGI.VOC hat nicht den bekannten Aufbau (fünf Töne mit festen Längen)";
        } catch (const std::exception& e) {
            status_ = std::string("DIGI.VOC: ") + e.what();
        }
    }
    if (fs::is_regular_file(dir_ / "BM2TITLE.CMF", ec)) {
        try {
            cmf_ = em::read_file(dir_ / "BM2TITLE.CMF");
            cmf_orig_ = cmf_;
            cmf_ok_ = cmf_.size() > 0x28 && std::memcmp(cmf_.data(), "CTMF", 4) == 0;
        } catch (const std::exception&) {
        }
    }
    if (status_.empty()) status_ = std::to_string(count()) + " Töne in SOUND";
    return count() > 0;
}

std::string BmpSoundDoc::name(size_t i) const { return i < 6 ? kNames[i] : std::string(); }
int BmpSoundDoc::rate(size_t i) const { return i < kVoices ? slot_[i].rate : 0; }
size_t BmpSoundDoc::samples(size_t i) const { return i < kVoices ? slot_[i].count : cmf_.size(); }
double BmpSoundDoc::seconds(size_t i) const { return i < kVoices && slot_[i].rate ? double(slot_[i].count) / slot_[i].rate : 0.0; }

std::string BmpSoundDoc::info(size_t i) const {
    if (i < kVoices) return std::to_string(slot_[i].rate) + " Hz, 8 Bit mono, " + std::to_string(slot_[i].count) + " Werte";
    return "FM-Musik (CMF), " + std::to_string(em::le16(cmf_, 0x24)) + " Instrumente, " + std::to_string(em::le16(cmf_, 0x0c)) + " Ticks je Sekunde, " + std::to_string(cmf_.size()) + " Byte";
}

bool BmpSoundDoc::changed(size_t i) const {
    if (i >= kVoices) return cmf_ != cmf_orig_;
    return !std::equal(voc_.begin() + long(slot_[i].begin), voc_.begin() + long(slot_[i].begin + slot_[i].length), voc_orig_.begin() + long(slot_[i].begin));
}

bool BmpSoundDoc::dirty() const { return voc_ != voc_orig_ || cmf_ != cmf_orig_; }

em::Bytes BmpSoundDoc::voice_wav(size_t i) const {
    em::Bytes w;
    if (i >= kVoices) return w;
    const Slot& s = slot_[i];
    w.insert(w.end(), {'R', 'I', 'F', 'F'});
    put32(w, 36 + s.count);
    w.insert(w.end(), {'W', 'A', 'V', 'E', 'f', 'm', 't', ' '});
    put32(w, 16);
    put16(w, 1);
    put16(w, 1);
    put32(w, size_t(s.rate));
    put32(w, size_t(s.rate));
    put16(w, 1);
    put16(w, 8);
    w.insert(w.end(), {'d', 'a', 't', 'a'});
    put32(w, s.count);
    w.insert(w.end(), voc_.begin() + long(s.data), voc_.begin() + long(s.data + s.count));
    return w;
}

bool BmpSoundDoc::replace_voice_from_wav(size_t i, const em::Bytes& wav) {
    std::vector<float> in;
    int in_rate = 0;
    if (i >= kVoices || !read_wav_pcm(wav, in, in_rate)) {
        status_ = "Nur WAV-Dateien (PCM, 8 oder 16 Bit, Mono oder Stereo)";
        return false;
    }
    const Slot& s = slot_[i];
    // resample to the rate of the slot (linear interpolation), fit to the slot length
    const double step = double(in_rate) / double(s.rate);
    const size_t available = size_t(double(in.size()) / step);
    for (size_t k = 0; k < s.count; ++k) {
        uint8_t v = 0x80;  // silence behind the end of the new sound
        if (k < available) {
            const double pos = double(k) * step;
            const size_t a = std::min(in.size() - 1, size_t(pos)), b = std::min(in.size() - 1, a + 1);
            const double f = pos - double(a);
            const double x = in[a] * (1.0 - f) + in[b] * f;
            v = uint8_t(std::clamp(int(std::lround(x * 127.0)) + 128, 0, 255));
        }
        voc_[s.data + k] = v;
    }
    status_ = "Ton ersetzt (auf " + std::to_string(s.rate) + " Hz und " + std::to_string(s.count) + " Werte gebracht" +
              (available > s.count ? ", der Rest wurde abgeschnitten" : available < s.count ? ", der Rest ist Stille" : "") + ")";
    return true;
}

bool BmpSoundDoc::replace_music(const em::Bytes& cmf) {
    if (cmf.size() < 0x28 || std::memcmp(cmf.data(), "CTMF", 4) != 0 || em::le16(cmf, 6) >= cmf.size() || em::le16(cmf, 8) >= cmf.size()) {
        status_ = "Das ist keine CMF-Datei (Kennung CTMF fehlt)";
        return false;
    }
    cmf_ = cmf;
    cmf_ok_ = true;
    status_ = "Titelmusik ersetzt";
    return true;
}

void BmpSoundDoc::reset(size_t i) {
    if (i >= kVoices) {
        cmf_ = cmf_orig_;
        return;
    }
    std::copy(voc_orig_.begin() + long(slot_[i].begin), voc_orig_.begin() + long(slot_[i].begin + slot_[i].length), voc_.begin() + long(slot_[i].begin));
}

bool BmpSoundDoc::save() {
    size_t n = 0;
    try {
        if (voc_ != voc_orig_) {
            if (voc_.size() != voc_orig_.size()) throw WriteError("Die Länge von DIGI.VOC darf sich nicht ändern");
            safe_write(dir_ / "DIGI.VOC", voc_);
            voc_orig_ = voc_;
            ++n;
        }
        if (cmf_ != cmf_orig_) {
            safe_write(dir_ / "BM2TITLE.CMF", cmf_);
            cmf_orig_ = cmf_;
            ++n;
        }
    } catch (const std::exception& e) {
        status_ = std::string("Speichern fehlgeschlagen: ") + e.what();
        return false;
    }
    status_ = std::to_string(n) + " Tondateien gespeichert";
    return true;
}

} // namespace eddi
