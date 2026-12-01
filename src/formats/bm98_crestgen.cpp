// SPDX-License-Identifier: GPL-3.0-only
#include "formats/bm98_crestgen.hpp"

#include <algorithm>
#include <cmath>

namespace bm98 {

Rgba crop_to_content(const Rgba& in) {
    int x0 = in.w, y0 = in.h, x1 = -1, y1 = -1;
    for (int y = 0; y < in.h; ++y)
        for (int x = 0; x < in.w; ++x)
            if (in.at(x, y)[3] >= 128) x0 = std::min(x0, x), y0 = std::min(y0, y), x1 = std::max(x1, x), y1 = std::max(y1, y);
    if (x1 < 0) return in;
    Rgba out(x1 - x0 + 1, y1 - y0 + 1);
    for (int y = 0; y < out.h; ++y)
        std::copy_n(in.at(x0, y0 + y), size_t(out.w) * 4, out.at(0, y));
    return out;
}

Rgba fit_in_box(const Rgba& in, int box_w, int box_h, int cw, int ch) {
    Rgba out(cw, ch);
    if (in.w <= 0 || in.h <= 0) return out;
    const double sc = std::min(double(box_w) / in.w, double(box_h) / in.h);
    const double tw = in.w * sc, th = in.h * sc;
    const double ox = (cw - tw) / 2, oy = (ch - th) / 2;
    for (int y = 0; y < ch; ++y)
        for (int x = 0; x < cw; ++x) {
            // source area covered by the destination pixel
            const double sx0 = (x - ox) / sc, sx1 = (x + 1 - ox) / sc, sy0 = (y - oy) / sc, sy1 = (y + 1 - oy) / sc;
            const double ax0 = std::max(sx0, 0.0), ax1 = std::min(sx1, double(in.w)), ay0 = std::max(sy0, 0.0), ay1 = std::min(sy1, double(in.h));
            if (ax1 <= ax0 || ay1 <= ay0) continue;
            double r = 0, g = 0, b = 0, a = 0, wsum = 0;
            for (int iy = int(std::floor(ay0)); iy < int(std::ceil(ay1)) && iy < in.h; ++iy)
                for (int ix = int(std::floor(ax0)); ix < int(std::ceil(ax1)) && ix < in.w; ++ix) {
                    const double wx = std::min(ax1, ix + 1.0) - std::max(ax0, double(ix));
                    const double wy = std::min(ay1, iy + 1.0) - std::max(ay0, double(iy));
                    const double wgt = wx * wy;
                    const uint8_t* s = in.at(ix, iy);
                    const double al = s[3] / 255.0;
                    b += s[0] * al * wgt, g += s[1] * al * wgt, r += s[2] * al * wgt, a += al * wgt, wsum += wgt;
                }
            // the destination pixel may be only partly covered by the picture (borders): count the missing part as transparent
            const double full = (sx1 - sx0) * (sy1 - sy0);
            uint8_t* d = out.at(x, y);
            if (a > 0 && full > 0) {
                d[0] = uint8_t(std::lround(b / a)), d[1] = uint8_t(std::lround(g / a)), d[2] = uint8_t(std::lround(r / a));
                d[3] = uint8_t(std::lround(255.0 * std::min(1.0, a / full)));
            }
            (void)wsum;
        }
    return out;
}

namespace {

struct Pm { float r, g, b, a; };  // premultiplied

Pm sample(const Rgba& t, double x, double y) {  // bilinear, x/y in pixels (pixel centres at +0.5)
    x -= 0.5, y -= 0.5;
    const int x0 = int(std::floor(x)), y0 = int(std::floor(y));
    const double fx = x - x0, fy = y - y0;
    Pm o{0, 0, 0, 0};
    for (int j = 0; j < 2; ++j)
        for (int i = 0; i < 2; ++i) {
            const int xx = x0 + i, yy = y0 + j;
            if (xx < 0 || yy < 0 || xx >= t.w || yy >= t.h) continue;
            const double wgt = (i ? fx : 1 - fx) * (j ? fy : 1 - fy);
            const uint8_t* s = t.at(xx, yy);
            const double a = s[3] / 255.0 * wgt;
            o.r += float(s[2] * a), o.g += float(s[1] * a), o.b += float(s[0] * a), o.a += float(a);
        }
    return o;
}

} // namespace

std::vector<Rgba> spin_frames(const Rgba& logo_in, const SpinParams& p) {
    // the logo at 4 x the frame resolution, aspect kept, centred in a square
    const int hi = 4;
    const Rgba logo_front = fit_in_box(crop_to_content(logo_in), int(p.box * hi), int(p.box * hi), int(p.box * hi), int(p.box * hi));
    Rgba logo_flipped = logo_front;
    for (int y = 0; y < logo_flipped.h; ++y)
        for (int x = 0; x < logo_flipped.w; ++x) std::copy_n(logo_front.at(logo_front.w - 1 - x, y), 4, logo_flipped.at(x, y));
    const double half = p.box / 2;             // half size of the square the logo lives in (frame pixels)
    const double h = p.half_thickness, D = p.distance, f = D - h;
    const int ss = std::max(1, p.samples);
    std::vector<Rgba> frames;
    for (int fi = 0; fi < p.frames; ++fi) {
        Rgba out(p.size, p.size);
        const double th = -2 * 3.14159265358979323846 * fi / double(std::max(1, p.frames));
        const double c = std::cos(th), s = std::sin(th);
        const Rgba& logo = (c < 0 && !p.mirror_back) ? logo_flipped : logo_front;   // the original shows the back unmirrored
        const double ox = D * s, oz = -D * c;   // camera in object space (turned back by -th)
        for (int py = 0; py < p.size; ++py)
            for (int pxl = 0; pxl < p.size; ++pxl) {
                double R = 0, G = 0, B = 0, A = 0;
                for (int sy = 0; sy < ss; ++sy)
                    for (int sx = 0; sx < ss; ++sx) {
                        const double dx = (pxl + (sx + 0.5) / ss - p.size / 2.0) / f, dy = (py + (sy + 0.5) / ss - p.size / 2.0) / f;
                        const double ddx = dx * c - s, ddz = dx * s + c;  // ray direction in object space
                        if (std::fabs(ddz) < 1e-9) continue;
                        double t1 = (-h - oz) / ddz, t2 = (h - oz) / ddz;
                        if (t1 > t2) std::swap(t1, t2);
                        if (t2 <= 0) continue;
                        auto alpha_at = [&](double t, Pm* col) {
                            const double u = ox + t * ddx, v = dy * t;
                            if (std::fabs(u) >= half || std::fabs(v) >= half) return false;
                            const Pm q = sample(logo, (u + half) * hi, (v + half) * hi);
                            if (col) *col = q;
                            return q.a >= 0.5f;
                        };
                        Pm q{0, 0, 0, 0};
                        const int steps = 48;
                        double hit = -1;
                        double prev = std::max(t1, 0.0);
                        if (alpha_at(prev, &q)) hit = prev;
                        else
                            for (int k = 1; k <= steps && hit < 0; ++k) {
                                const double t = std::max(t1, 0.0) + (t2 - std::max(t1, 0.0)) * k / steps;
                                if (alpha_at(t, nullptr)) {
                                    double lo = prev, hi_ = t;  // bisect to the surface
                                    for (int it = 0; it < 6; ++it) {
                                        const double mid = (lo + hi_) / 2;
                                        (alpha_at(mid, nullptr) ? hi_ : lo) = mid;
                                    }
                                    hit = hi_;
                                    break;
                                }
                                prev = t;
                            }
                        if (hit < 0) continue;
                        if (hit <= std::max(t1, 0.0) + 1e-9) {  // face: the logo's own colour
                            alpha_at(hit, &q);
                            const double inv = q.a > 0 ? 1.0 / q.a : 0;
                            double glint = 0;
                            if (p.gloss > 0) {  // a soft band that crosses the face as it turns
                                const double u = (ox + hit * ddx) / half, centre = -1.3 * std::sin(th * 2);
                                glint = p.gloss * 110.0 * std::max(0.0, 1.0 - std::fabs(u - centre) / 0.35);
                            }
                            R += std::min(255.0, q.r * inv + glint), G += std::min(255.0, q.g * inv + glint), B += std::min(255.0, q.b * inv + glint), A += 1;
                        } else {                                  // edge of the slab: silver, darker towards the back
                            const double shade = 0.92 + 0.08 * std::fabs(std::cos(th));
                            R += p.edge_r * shade, G += p.edge_g * shade, B += p.edge_b * shade, A += 1;
                        }
                    }
                uint8_t* d = out.at(pxl, py);
                if (A > 0) {
                    d[0] = uint8_t(std::lround(B / A)), d[1] = uint8_t(std::lround(G / A)), d[2] = uint8_t(std::lround(R / A));
                    d[3] = uint8_t(std::lround(255.0 * A / (ss * ss)));
                }
            }
        frames.push_back(std::move(out));
    }
    return frames;
}

uint16_t to_rgb565(const uint8_t b[4], uint16_t key) {
    if (b[3] < 128) return key;
    unsigned v = unsigned(b[2] >> 3) << 11 | unsigned(b[1] >> 2) << 5 | unsigned(b[0] >> 3);
    if (v == key) v ^= 1;
    return uint16_t(v);
}

uint16_t to_rgb555(const uint8_t b[4], uint16_t key) {
    if (b[3] < 128) return key;
    unsigned v = unsigned(b[2] >> 3) << 10 | unsigned(b[1] >> 3) << 5 | unsigned(b[0] >> 3);
    if (v == key) v ^= 1;
    return uint16_t(v);
}

} // namespace bm98
