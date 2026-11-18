// SPDX-License-Identifier: GPL-3.0-only
#include "editor/bmp_scene_doc.hpp"

#include <algorithm>
#include <cctype>
#include <tuple>

#include "core/safe_write.hpp"
#include "editor/bm98_db_doc.hpp"   // character conversion

namespace fs = std::filesystem;

namespace eddi {

bool BmpSceneDoc::load() {
    files_.clear();
    std::error_code ec;
    if (!fs::is_directory(dir_, ec)) {
        status_ = "Der Ordner TORE fehlt";
        return false;
    }
    for (const auto& e : fs::directory_iterator(dir_, ec)) {
        if (!e.is_regular_file(ec)) continue;
        std::string n = e.path().filename().string();
        std::transform(n.begin(), n.end(), n.begin(), [](unsigned char c) { return char(std::toupper(c)); });
        // <number>.T or .V with an optional E or J
        size_t d = 0;
        while (d < n.size() && std::isdigit(static_cast<unsigned char>(n[d]))) ++d;
        if (d == 0 || d + 2 > n.size() || n[d] != '.' || (n[d + 1] != 'T' && n[d + 1] != 'V') || n.size() > d + 3 || (n.size() == d + 3 && n[d + 2] != 'E' && n[d + 2] != 'J')) continue;
        File f;
        f.path = e.path();
        f.name = n;
        files_.push_back(std::move(f));
    }
    auto key = [](const std::string& n) {
        size_t d = 0;
        while (std::isdigit(static_cast<unsigned char>(n[d]))) ++d;
        return std::make_tuple(std::atoi(n.c_str()), n[d + 1], n.size() > d + 2 ? n[d + 2] : ' ');
    };
    std::sort(files_.begin(), files_.end(), [&](const File& a, const File& b) { return key(a.name) < key(b.name); });
    status_ = std::to_string(files_.size()) + " Torszenen in TORE";
    return true;
}

std::string BmpSceneDoc::description(size_t i) const {
    const std::string& n = files_.at(i).name;
    const bool goal = n.find(".T") != std::string::npos;
    std::string d = goal ? "Tor" : "Chance vergeben";
    if (n.back() == 'E') d += " (Elfmeter)";
    if (n.back() == 'J') d += " (Scherz)";
    return d;
}

bool BmpSceneDoc::ensure(size_t i) {
    File& f = files_.at(i);
    if (f.tried) return f.ok;
    f.tried = true;
    try {
        f.original_bytes = em::read_file(f.path);
        f.scene = bmp::parse_scene(f.original_bytes);
        f.orig = f.scene;
        f.ok = true;
    } catch (const std::exception& e) {
        status_ = f.name + ": " + e.what();
    }
    return f.ok;
}

bool BmpSceneDoc::readable(size_t i) { return ensure(i); }

const bmp::Scene& BmpSceneDoc::scene(size_t i) {
    ensure(i);
    return files_.at(i).scene;
}

bmp::Scene& BmpSceneDoc::edit(size_t i) {
    ensure(i);
    return files_.at(i).scene;
}

bool BmpSceneDoc::changed(size_t i) const {
    const File& f = files_.at(i);
    return f.ok && bmp::serialize_scene(f.scene) != bmp::serialize_scene(f.orig);
}

bool BmpSceneDoc::dirty() const {
    for (size_t i = 0; i < files_.size(); ++i)
        if (changed(i)) return true;
    return false;
}

void BmpSceneDoc::reset(size_t i) {
    File& f = files_.at(i);
    if (f.ok) f.scene = f.orig;
}

bool BmpSceneDoc::set_object(size_t i, size_t frame, size_t j, int x, int y, int sprite) {
    if (!ensure(i) || frame >= files_[i].scene.frames.size() || j >= bmp::kObjects || x < 0 || x > 65535 || y < 0 || y > 255 || sprite < 0 || sprite > 65535) {
        status_ = "Wert außerhalb des Bereichs (x 0 bis 65535, y 0 bis 255, Figur 0 bis 65535)";
        return false;
    }
    bmp::SceneObject& o = files_[i].scene.frames[frame].obj[j];
    o.x = uint16_t(x);
    o.y = uint8_t(y);
    o.sprite = uint16_t(sprite);
    return true;
}

bool BmpSceneDoc::set_camera(size_t i, size_t frame, int cx, int cy) {
    if (!ensure(i) || frame >= files_[i].scene.frames.size() || cx < 0 || cx > 255 || cy < 0 || cy > 255) {
        status_ = "Kamera 0 bis 255";
        return false;
    }
    files_[i].scene.frames[frame].camera_x = uint8_t(cx);
    files_[i].scene.frames[frame].camera_y = uint8_t(cy);
    return true;
}

bool BmpSceneDoc::set_sound(size_t i, size_t k, int frame) {
    if (!ensure(i) || k >= 4 || frame < 0 || frame > 255) {
        status_ = "Bildnummer 0 bis 126, 255 = nie";
        return false;
    }
    files_[i].scene.sound[k] = uint8_t(frame);
    return true;
}

bool BmpSceneDoc::duplicate_frame(size_t i, size_t frame) {
    if (!ensure(i) || frame >= files_[i].scene.frames.size() || files_[i].scene.frames.size() >= 127) {
        status_ = "Höchstens 127 Bilder";
        return false;
    }
    auto& fr = files_[i].scene.frames;
    fr.insert(fr.begin() + long(frame) + 1, fr[frame]);
    for (uint8_t& s : files_[i].scene.sound)
        if (s != 0xFF && s > frame) ++s;  // later sound triggers move with their frames
    return true;
}

bool BmpSceneDoc::delete_frame(size_t i, size_t frame) {
    if (!ensure(i) || frame >= files_[i].scene.frames.size() || files_[i].scene.frames.size() <= 1) {
        status_ = "Mindestens ein Bild muss bleiben";
        return false;
    }
    auto& fr = files_[i].scene.frames;
    fr.erase(fr.begin() + long(frame));
    for (uint8_t& s : files_[i].scene.sound) {
        if (s == 0xFF) continue;
        if (s == frame) s = 0xFF;
        else if (s > frame) --s;
    }
    return true;
}

bool BmpSceneDoc::set_author(size_t i, const std::string& text) {
    std::string raw;
    if (!ensure(i) || !Bm98DbDoc::from_utf8(text, raw) || raw.size() > 20) {
        status_ = "Autor: höchstens 20 Zeichen (ASCII, Ä Ö Ü ä ö ü ß)";
        return false;
    }
    bmp::Scene& s = files_[i].scene;
    s.author.assign(raw.begin(), raw.end());
    s.author.push_back(0);
    s.author_len = uint8_t(s.author.size());
    return true;
}

bool BmpSceneDoc::save() {
    size_t n = 0;
    try {
        for (size_t i = 0; i < files_.size(); ++i) {
            if (!changed(i)) continue;
            File& f = files_[i];
            bmp::Bytes out = bmp::serialize_scene(f.scene);
            bmp::Scene check = bmp::parse_scene(out);  // must read back
            if (bmp::serialize_scene(check) != out) throw WriteError("Kodierung stimmt nicht");
            safe_write(f.path, out);
            f.original_bytes = out;
            f.orig = f.scene;
            ++n;
        }
    } catch (const std::exception& e) {
        status_ = std::string("Speichern fehlgeschlagen: ") + e.what();
        return false;
    }
    status_ = std::to_string(n) + " Torszenen gespeichert";
    return true;
}

void BmpSceneDoc::object_rect(const bmp::SceneObject& o, int& x, int& y, int& w, int& h) {
    x = o.x;
    y = o.y + 0x23;
    w = o.sprite >= 0x8e && o.sprite < 1000 ? 4 : kCellW;
    h = kCellH;
    if (o.sprite >= 1000) {
        x = o.sprite == 1000 ? 0 : 0x128;
        y = 0x36;
        w = o.sprite == 1000 ? 24 : 23;
        h = 20;
    }
}

namespace {
// transparent blit with the clipping of the game (index 0 is skipped)
void blit(const std::vector<uint8_t>& src, int sw, int sh, int sx, int sy, std::vector<uint8_t>& dst, int dw, int dh, int dx, int dy, int w, int h) {
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const int ux = sx + x, uy = sy + y, tx = dx + x, ty = dy + y;
            if (ux < 0 || uy < 0 || ux >= sw || uy >= sh || tx < 0 || ty < 0 || tx >= dw || ty >= dh) continue;
            const uint8_t p = src[size_t(uy) * size_t(sw) + size_t(ux)];
            if (p) dst[size_t(ty) * size_t(dw) + size_t(tx)] = p;
        }
}
} // namespace

std::vector<uint8_t> BmpSceneDoc::render(size_t i, size_t frame, BmpPicDoc& pics) {
    if (!ensure(i) || frame >= files_[i].scene.frames.size()) return {};
    const int p26 = pics.index_of_id(26), p27 = pics.index_of_id(27), p29 = pics.index_of_id(29);
    if (p26 < 0 || p27 < 0 || p29 < 0 || !pics.readable(size_t(p26)) || !pics.readable(size_t(p27)) || !pics.readable(size_t(p29))) return {};
    if (pics.width(size_t(p26)) != kCanvasW || pics.height(size_t(p26)) != kCanvasH) return {};
    std::vector<uint8_t> canvas(size_t(kCanvasW) * size_t(kCanvasH));
    for (int y = 0; y < kCanvasH; ++y)
        for (int x = 0; x < kCanvasW; ++x) canvas[size_t(y) * size_t(kCanvasW) + size_t(x)] = uint8_t(pics.pixel(size_t(p26), x, y));
    auto sheet = [&](size_t pi) {
        std::vector<uint8_t> v(size_t(pics.width(pi)) * size_t(pics.height(pi)));
        for (int y = 0; y < pics.height(pi); ++y)
            for (int x = 0; x < pics.width(pi); ++x) v[size_t(y) * size_t(pics.width(pi)) + size_t(x)] = uint8_t(pics.pixel(pi, x, y));
        return v;
    };
    const std::vector<uint8_t> sprites = sheet(size_t(p27)), goals = sheet(size_t(p29));
    const int sw = pics.width(size_t(p27)), sh = pics.height(size_t(p27)), gw = pics.width(size_t(p29)), gh = pics.height(size_t(p29));
    const bmp::SceneFrame& fr = files_[i].scene.frames[frame];
    for (const bmp::SceneObject& o : fr.obj) {
        if (o.sprite > 999) {
            if (o.sprite == 1000) blit(goals, gw, gh, 0, 0, canvas, kCanvasW, kCanvasH, 0, 0x36, 24, 20);
            else blit(goals, gw, gh, 0x18, 0, canvas, kCanvasW, kCanvasH, 0x128, 0x36, 23, 20);
        } else {
            const bool ball = o.sprite >= 0x8e;
            blit(sprites, sw, sh, (o.sprite % 24) * kCellW + (ball ? 4 : 0), (o.sprite / 24) * kCellH, canvas, kCanvasW, kCanvasH, o.x, o.y + 0x23, ball ? 4 : kCellW, kCellH);
        }
    }
    return canvas;
}

} // namespace eddi
