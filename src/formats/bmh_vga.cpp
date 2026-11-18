// SPDX-License-Identifier: GPL-3.0-only
#include "formats/bmh_vga.hpp"

#include <algorithm>
#include <cstring>

namespace bmh {
namespace {

using em::le16;
using em::le32;

void put16(Bytes& b, size_t at, uint32_t v) {
    b[at] = uint8_t(v);
    b[at + 1] = uint8_t(v >> 8);
}
void put32(Bytes& b, size_t at, uint32_t v) {
    for (int i = 0; i < 4; ++i) b[at + size_t(i)] = uint8_t(v >> (8 * i));
}

} // namespace

VgaFile decode_bmh_vga(const Bytes& d) {
    if (d.size() < 9) throw FormatError("VGA: Datei zu kurz");
    int w = le16(d, 0), h = le16(d, 2);
    size_t len = le32(d, 4);
    if (w <= 0 || h <= 0 || 8 + len > d.size() || len < 1) throw FormatError("VGA: ungültiger Kopf");
    VgaFile f;
    f.image = Image(w, h, 0);
    size_t n = size_t(w) * size_t(h), di = 0, si = 8, end = 8 + len;
    while (di < n) {
        if (si >= end) throw FormatError("VGA: Datenstrom endet zu früh");
        uint8_t c = d[si++];
        if (c >= 0x80) {
            if (si >= end) throw FormatError("VGA: Datenstrom endet zu früh");
            uint8_t v = d[si++];
            for (int k = 0; k < c - 0x7F && di < n; ++k) f.image.pixels[di++] = v;
        } else {
            for (int k = 0; k <= c && di < n; ++k) {
                if (si >= end) throw FormatError("VGA: Datenstrom endet zu früh");
                f.image.pixels[di++] = d[si++];
            }
        }
    }
    if (si + 1 != end) throw FormatError("VGA: Endemarke fehlt");
    size_t extra = d.size() - end;
    if (extra >= 768) {
        f.has_palette = true;
        std::copy(d.begin() + long(end), d.begin() + long(end) + 768, f.palette.begin());
    }
    return f;
}

Bytes encode_bmh_vga(const Image& im, const std::array<uint8_t, 768>* palette) {
    Bytes out(8, 0);
    const uint8_t* p = im.pixels.data();
    size_t n = im.pixels.size(), i = 0;
    while (i < n) {
        size_t run = 1;
        while (i + run < n && p[i + run] == p[i] && run < 128) ++run;
        if (run >= 3) {
            out.push_back(uint8_t(0x7F + run));
            out.push_back(p[i]);
            i += run;
            continue;
        }
        // literal: until the next run of >= 3 or 128 bytes
        size_t j = i, lit = 0;
        while (j < n && lit < 128) {
            size_t r = 1;
            while (j + r < n && p[j + r] == p[j] && r < 3) ++r;
            if (r >= 3) break;
            ++j;
            ++lit;
        }
        if (lit == 0) lit = 1;  // cannot happen, safety
        out.push_back(uint8_t(lit - 1));
        out.insert(out.end(), p + i, p + i + lit);
        i += lit;
    }
    out.push_back(0x80);  // end marker
    put16(out, 0, uint32_t(im.width));
    put16(out, 2, uint32_t(im.height));
    put32(out, 4, uint32_t(out.size() - 8));
    if (palette) out.insert(out.end(), palette->begin(), palette->end());
    return out;
}

Colors decode_colors(const Bytes& d) {
    if (d.size() < 768) throw FormatError("M3PC.COL: Datei zu kurz");
    Colors c;
    std::copy(d.begin(), d.begin() + 768, c.raw.begin());
    return c;
}

Bytes encode_colors(const Colors& c, const Bytes& original) {
    Bytes out = original;
    if (out.size() < 768) out.resize(768);
    std::copy(c.raw.begin(), c.raw.end(), out.begin());
    return out;
}

// ---- Sound banks ----------------------------------------------------------------------------------

SoundBank decode_sound_bank(const Bytes& d) {
    if (d.size() < 16 || std::memcmp(d.data(), "FORM", 4) != 0 || std::memcmp(d.data() + 8, "ALPTRAUM", 8) != 0)
        throw FormatError("Klangdatei: Kennung FORM/ALPTRAUM fehlt");
    SoundBank b;
    b.bytes = d;
    b.form_len_delta = int32_t(le32(d, 4)) - int32_t(d.size() - 8);
    size_t pos = 16;
    bool found = false;
    while (pos + 8 <= d.size()) {
        size_t len = le32(d, pos + 4);
        if (pos + 8 + len > d.size()) throw FormatError("Klangdatei: Block überschreitet die Datei");
        if (std::memcmp(d.data() + pos, "SAMP", 4) == 0) {
            b.samp_payload_at = pos + 8;
            b.samp_payload_size = len;
            found = true;
        }
        pos += 8 + len;
    }
    if (pos != d.size()) throw FormatError("Klangdatei: Blöcke enden nicht am Dateiende");
    if (!found) return b;  // no samples (should not happen)
    const uint8_t* s = d.data() + b.samp_payload_at;
    size_t size = b.samp_payload_size;
    if (size < 4) throw FormatError("SAMP: zu kurz");
    b.samp_word0 = uint16_t(s[0] | s[1] << 8);
    size_t n = size_t(s[2] | s[3] << 8);
    if (n > 256 || 4 + 16 * n > size) throw FormatError("SAMP: Beschreibungen passen nicht");
    const uint8_t* data = s + 4 + 16 * n;
    size_t data_size = size - 4 - 16 * n;
    size_t running = 0;
    b.contiguous = true;
    for (size_t i = 0; i < n; ++i) {
        const uint8_t* ds = s + 4 + 16 * i;
        size_t start = size_t(ds[0] | ds[1] << 8), length = size_t(ds[2] | ds[3] << 8);
        if (start + length > data_size) throw FormatError("SAMP: Probe außerhalb der Daten");
        SoundSample sm;
        std::copy(ds, ds + 16, sm.descriptor.begin());
        sm.rate = uint16_t(ds[8] | ds[9] << 8);
        sm.pcm.assign(data + start, data + start + length);
        if (start != running) b.contiguous = false;
        running += length;
        b.samples.push_back(std::move(sm));
    }
    if (running != data_size) b.contiguous = false;
    return b;
}

Bytes encode_sound_bank(const SoundBank& b) {
    if (!b.contiguous) throw FormatError("Diese Klangdatei hat Lücken oder Überlappungen und wird nicht neu zusammengesetzt");
    size_t n = b.samples.size();
    Bytes payload(4 + 16 * n, 0);
    put16(payload, 0, b.samp_word0);
    put16(payload, 2, uint32_t(n));
    size_t start = 0;
    for (size_t i = 0; i < n; ++i) {
        const SoundSample& s = b.samples[i];
        if (start > 65535 || s.pcm.size() > 65535) throw FormatError("Die Samples sind zu groß: Anfang und Länge haben nur 16 Bit");
        uint8_t* ds = payload.data() + 4 + 16 * i;
        std::copy(s.descriptor.begin(), s.descriptor.end(), ds);
        ds[0] = uint8_t(start), ds[1] = uint8_t(start >> 8);
        ds[2] = uint8_t(s.pcm.size()), ds[3] = uint8_t(s.pcm.size() >> 8);
        ds[8] = uint8_t(s.rate), ds[9] = uint8_t(s.rate >> 8);
        start += s.pcm.size();
    }
    for (const SoundSample& s : b.samples) payload.insert(payload.end(), s.pcm.begin(), s.pcm.end());
    Bytes out(b.bytes.begin(), b.bytes.begin() + long(b.samp_payload_at));
    size_t tail_at = b.samp_payload_at + b.samp_payload_size;
    out.insert(out.end(), payload.begin(), payload.end());
    out.insert(out.end(), b.bytes.begin() + long(tail_at), b.bytes.end());
    put32(out, b.samp_payload_at - 4, uint32_t(payload.size()));
    put32(out, 4, uint32_t(int64_t(out.size()) - 8 + b.form_len_delta));
    return out;
}

Bytes make_wav(const SoundSample& s) {
    Bytes w(44, 0);
    auto p32 = [&](size_t at, uint32_t v) { put32(w, at, v); };
    std::memcpy(w.data(), "RIFF", 4);
    p32(4, uint32_t(36 + s.pcm.size()));
    std::memcpy(w.data() + 8, "WAVEfmt ", 8);
    p32(16, 16);
    put16(w, 20, 1);  // PCM
    put16(w, 22, 1);  // mono
    p32(24, s.rate);
    p32(28, s.rate);  // byte rate (8 bit mono)
    put16(w, 32, 1);
    put16(w, 34, 8);
    std::memcpy(w.data() + 36, "data", 4);
    p32(40, uint32_t(s.pcm.size()));
    w.insert(w.end(), s.pcm.begin(), s.pcm.end());
    return w;
}

Bytes pcm_from_wav(const Bytes& w, uint16_t target_rate) {
    if (w.size() < 44 || std::memcmp(w.data(), "RIFF", 4) != 0 || std::memcmp(w.data() + 8, "WAVE", 4) != 0) throw FormatError("Keine WAV-Datei");
    size_t pos = 12;
    int fmt_tag = 0, channels = 0, bits = 0;
    uint32_t rate = 0;
    const uint8_t* data = nullptr;
    size_t data_len = 0;
    while (pos + 8 <= w.size()) {
        size_t len = le32(w, pos + 4);
        if (std::memcmp(w.data() + pos, "fmt ", 4) == 0 && pos + 8 + 16 <= w.size()) {
            fmt_tag = le16(w, pos + 8);
            channels = le16(w, pos + 10);
            rate = le32(w, pos + 12);
            bits = le16(w, pos + 22);
        } else if (std::memcmp(w.data() + pos, "data", 4) == 0) {
            data = w.data() + pos + 8;
            data_len = std::min(len, w.size() - pos - 8);
        }
        pos += 8 + len + (len & 1);
    }
    if (fmt_tag != 1 || (bits != 8 && bits != 16) || channels < 1 || rate == 0 || !data) throw FormatError("WAV: nur PCM mit 8 oder 16 Bit wird unterstützt");
    size_t frames = data_len / (size_t(channels) * size_t(bits / 8));
    if (frames == 0) throw FormatError("WAV: keine Daten");
    auto at = [&](size_t f) {  // mono sample in -1..1
        double sum = 0;
        for (int c = 0; c < channels; ++c) {
            size_t o = (f * size_t(channels) + size_t(c)) * size_t(bits / 8);
            sum += bits == 8 ? (data[o] - 128) / 128.0 : int16_t(data[o] | data[o + 1] << 8) / 32768.0;
        }
        return sum / channels;
    };
    size_t out_n = std::max<size_t>(1, size_t(double(frames) * target_rate / rate));
    Bytes out(out_n);
    for (size_t i = 0; i < out_n; ++i) {
        double pos_f = double(i) * rate / target_rate;
        size_t i0 = std::min(frames - 1, size_t(pos_f)), i1 = std::min(frames - 1, i0 + 1);
        double fr = pos_f - double(i0);
        double v = at(i0) * (1 - fr) + at(i1) * fr;
        int q = int(v * 128.0 + 128.5);
        out[i] = uint8_t(std::clamp(q, 0, 255));
    }
    return out;
}

} // namespace bmh
