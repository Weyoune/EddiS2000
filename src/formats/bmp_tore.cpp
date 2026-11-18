// SPDX-License-Identifier: GPL-3.0-only
#include "formats/bmp_tore.hpp"

#include <cstring>

namespace bmp {
namespace {
const char kSignature[12] = {'B', 'M', '-', 'E', 'd', '1', '.', '3', '-', 'W', 'K', 0};
}

std::string Scene::author_text() const {
    size_t n = 0;
    while (n < author.size() && author[n]) ++n;
    return std::string(reinterpret_cast<const char*>(author.data()), n);
}

Scene parse_scene(const Bytes& f) {
    if (f.size() < 17 + kFrameSize + 1 || std::memcmp(f.data(), kSignature, 12) != 0) throw em::FormatError("Torszene: Kennung fehlt");
    Scene s;
    for (size_t k = 0; k < 4; ++k) s.sound[k] = f[12 + k];
    const uint8_t last = f[16];
    if (last >= 0x80) throw em::FormatError("Torszene: ungültiger Index des letzten Bildes");
    const size_t frames = size_t(last) + 1;
    size_t at = 17;
    if (at + frames * kFrameSize + 1 > f.size()) throw em::FormatError("Torszene: Bilder abgeschnitten");
    s.frames.resize(frames);
    for (SceneFrame& fr : s.frames) {
        fr.camera_x = f[at];
        fr.camera_y = f[at + 1];
        for (size_t j = 0; j < kObjects; ++j) {
            const size_t o = at + 2 + j * 6;
            fr.obj[j].x = em::le16(f, o);
            fr.obj[j].y = f[o + 2];
            fr.obj[j].pad = f[o + 3];
            fr.obj[j].sprite = em::le16(f, o + 4);
        }
        at += kFrameSize;
    }
    s.author_len = f[at++];
    if (s.author_len >= 0x80 || at + s.author_len > f.size()) throw em::FormatError("Torszene: Autorenblock abgeschnitten");
    s.author.assign(f.begin() + long(at), f.begin() + long(at + s.author_len));
    at += s.author_len;
    s.tail.assign(f.begin() + long(at), f.end());
    return s;
}

Bytes serialize_scene(const Scene& s) {
    if (s.frames.empty() || s.frames.size() > 127) throw em::FormatError("Torszene: 1 bis 127 Bilder");
    Bytes out(kSignature, kSignature + 12);
    out.insert(out.end(), s.sound.begin(), s.sound.end());
    out.push_back(uint8_t(s.frames.size() - 1));
    for (const SceneFrame& fr : s.frames) {
        out.push_back(fr.camera_x);
        out.push_back(fr.camera_y);
        for (const SceneObject& o : fr.obj) {
            out.push_back(uint8_t(o.x));
            out.push_back(uint8_t(o.x >> 8));
            out.push_back(o.y);
            out.push_back(o.pad);
            out.push_back(uint8_t(o.sprite));
            out.push_back(uint8_t(o.sprite >> 8));
        }
    }
    out.push_back(uint8_t(s.author.size()));
    out.insert(out.end(), s.author.begin(), s.author.end());
    out.insert(out.end(), s.tail.begin(), s.tail.end());
    return out;
}

} // namespace bmp
