#pragma once
// Sharper textures: the game's are 64 to 256 pixels for several yards of ground. Two to four times the size, worked out from the picture itself
// (surface.cpp runs this in the background, map_cache.cpp keeps the results; when Upscale makes other pictures, raise kBigVersion there).
//   * Doubled with a soft filter, then the detail it lacks is put back: for every small patch, the place nearby in the original which looks the same
//     one size down, and what that has more than its own soft version (after Freedman and Fattal, "Image and video upscaling from local
//     self-examples", 2011). Edges stay thin and stones get stones' grain; nothing comes from outside the texture.
//   * Brought back to the original afterwards: made small again it is the same picture, so from afar nothing changes.
//   * Only brightness gets detail. Colours are smoothed: the 4 x 4 blocks of the packed originals would be drawn four times as large.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

#include <emmintrin.h>

#include "surface_maps.h"

struct BigTexture { int w = 0, h = 0; bool alpha = false; std::vector<std::vector<uint8_t>> levels; };   // DXT1, or DXT5 with alpha

namespace upscale {

using Plane = std::vector<float>;
struct Size { int w, h; bool wrapX, wrapY; };
inline int At(int i, int n, bool wrap) { return wrap ? ((i % n) + n) % n : std::clamp(i, 0, n - 1); }

inline Plane Half(const Plane& p, int w, int h) {
    const int W = w / 2, H = h / 2;
    Plane o((size_t)W * H);
    for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) {
        const float* a = &p[(size_t)y * 2 * w + x * 2];
        o[(size_t)y * W + x] = (a[0] + a[1] + a[w] + a[w + 1]) * 0.25f;
    }
    return o;
}

// twice the size, cubic; sharp: 0.5 Catmull-Rom, 0 a smooth spline-like one
inline Plane Twice(const Plane& p, const Size& s, float a = -0.5f) {
    auto k = [a](float t) { t = std::fabs(t); return t < 1 ? ((a + 2) * t - (a + 3)) * t * t + 1 : t < 2 ? ((a * t - 5 * a) * t + 8 * a) * t - 4 * a : 0.0f; };
    float c[2][4];
    for (int o = 0; o < 2; ++o) for (int i = 0; i < 4; ++i) c[o][i] = k((o ? 0.25f : 0.75f) - (i - 1));
    const int W = s.w * 2, H = s.h * 2;
    Plane t((size_t)W * s.h), out((size_t)W * H);
    for (int y = 0; y < s.h; ++y) {
        const float* r = &p[(size_t)y * s.w];
        for (int x = 0; x < W; ++x) {
            const int b = (x & 1) ? x / 2 : x / 2 - 1;
            const float* q = c[x & 1];
            float v = 0;
            for (int i = 0; i < 4; ++i) v += q[i] * r[At(b + i - 1, s.w, s.wrapX)];
            t[(size_t)y * W + x] = v;
        }
    }
    for (int y = 0; y < H; ++y) {
        const int b = (y & 1) ? y / 2 : y / 2 - 1;
        const float* q = c[y & 1];
        const float* r[4];
        for (int i = 0; i < 4; ++i) r[i] = &t[(size_t)At(b + i - 1, s.h, s.wrapY) * W];
        float* o = &out[(size_t)y * W];
        for (int x = 0; x < W; ++x) o[x] = q[0] * r[0][x] + q[1] * r[1][x] + q[2] * r[2][x] + q[3] * r[3][x];
    }
    return out;
}

// a picture with a border of its own repeated (or last) pixels, so the search below needs no edges
inline Plane Pad(const Plane& p, const Size& s, int b) {
    const int W = s.w + 2 * b, H = s.h + 2 * b;
    Plane o((size_t)W * H);
    for (int y = 0; y < H; ++y) {
        const float* r = &p[(size_t)At(y - b, s.h, s.wrapY) * s.w];
        for (int x = 0; x < W; ++x) o[(size_t)y * W + x] = r[At(x - b, s.w, s.wrapX)];
    }
    return o;
}

// made (0..1): letters, cloth, boards: the detail stays within what is around it, so edges get thin and nothing gets scratches or bright rims
inline Plane Double(const Plane& in, const Size& s, float gain, float made) {
    const int W = s.w * 2, H = s.h * 2;
    Plane U = Twice(in, s);
    if (s.w < 8 || s.h < 8) return U;
    Plane low = Twice(Half(in, s.w, s.h), {s.w / 2, s.h / 2, s.wrapX, s.wrapY}), high(in.size());
    for (size_t i = 0; i < in.size(); ++i) high[i] = in[i] - low[i];
    constexpr int R = 2, S = 3, B = R + S + 1, n = 2 * R + 1;   // patch radius, how far it is looked for, border
    const int lw = s.w + 2 * B, uw = W + 2 * B;
    const Plane pl = Pad(low, s, B), ph = Pad(high, s, B), pu = Pad(U, {W, H, s.wrapX, s.wrapY}, B);
    static const float g[n] = {0.25f, 0.7f, 1.0f, 0.7f, 0.25f};
    Plane sum((size_t)uw * (H + 2 * B), 0.0f), wgt = sum;
    for (int y = 0; y < H; y += 2) for (int x = 0; x < W; x += 2) {
        const float* u = &pu[(size_t)(y + B - R) * uw + x + B - R];
        float best = 1e30f;
        const float* from = nullptr;
        for (int j = -S; j <= S; ++j) for (int i = -S; i <= S; ++i) {
            const size_t at = (size_t)(y / 2 + j + B - R) * lw + x / 2 + i + B - R;
            const float* l = &pl[at];
            __m128 s1 = _mm_setzero_ps(), s2 = s1, r1 = s1, r2 = s1;   // the differences and their squares; r: the fifth column
            for (int b = 0; b < n; ++b) {
                const float *p = u + b * uw, *q = l + b * lw;
                const __m128 e = _mm_sub_ps(_mm_loadu_ps(p), _mm_loadu_ps(q)), f = _mm_sub_ss(_mm_load_ss(p + 4), _mm_load_ss(q + 4));
                s1 = _mm_add_ps(s1, e); s2 = _mm_add_ps(s2, _mm_mul_ps(e, e));
                r1 = _mm_add_ss(r1, f); r2 = _mm_add_ss(r2, _mm_mul_ss(f, f));
            }
            auto all = [](__m128 v, __m128 r) { v = _mm_add_ps(v, _mm_movehl_ps(v, v)); return _mm_cvtss_f32(_mm_add_ss(_mm_add_ss(v, _mm_shuffle_ps(v, v, 1)), r)); };
            const float d1 = all(s1, r1), d2 = all(s2, r2);
            const float e = d2 - d1 * d1 * (0.8f / (n * n)) + 1e-6f * (i * i + j * j);   // mostly its shape, a little its brightness
            if (e < best) { best = e; from = &ph[at]; }
        }
        for (int b = 0; b < n; ++b) {
            float *o = &sum[(size_t)(y + b + B - R) * uw + x + B - R], *v = &wgt[(size_t)(y + b + B - R) * uw + x + B - R];
            for (int a = 0; a < n; ++a) { const float k = g[a] * g[b]; o[a] += from[b * lw + a] * k; v[a] += k; }
        }
    }
    Plane out((size_t)W * H);
    for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) {
        const size_t i = (size_t)(y + B) * uw + x + B;
        out[(size_t)y * W + x] = U[(size_t)y * W + x] + gain * sum[i] / std::max(wgt[i], 1e-3f);
    }
    for (int k = 0; k < 2; ++k) {   // made small again it is the original
        Plane d = Half(out, W, H);
        for (size_t i = 0; i < d.size(); ++i) d[i] = in[i] - d[i];
        d = Twice(d, s);
        for (size_t i = 0; i < out.size(); ++i) out[i] += d[i];
        if (made < 0.05f) continue;
        for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) {   // between the darkest and the brightest of the original round it
            float lo = 1e9f, hi = -1e9f;
            for (int b = -1; b <= 1; ++b) for (int a = -1; a <= 1; ++a) { const float v = in[(size_t)At(y / 2 + b, s.h, s.wrapY) * s.w + At(x / 2 + a, s.w, s.wrapX)]; lo = std::min(lo, v); hi = std::max(hi, v); }
            float& v = out[(size_t)y * W + x];
            v += (std::clamp(v, lo, hi) - v) * made;
        }
    }
    return out;
}

// ---- packing: DXT1 / DXT5 ------------------------------------------------------------------------------------------------
inline uint16_t To565(const float* c) {
    auto q = [](float v, int m) { return (unsigned)std::clamp((int)std::lround(v * m / 255.0f), 0, m); };
    return (uint16_t)(q(c[0], 31) << 11 | q(c[1], 63) << 5 | q(c[2], 31));
}
inline void PackColour(const float px[16][3], uint8_t* out) {
    float m[3] = {}, c[6] = {};
    for (int i = 0; i < 16; ++i) for (int k = 0; k < 3; ++k) m[k] += px[i][k] / 16;
    for (int i = 0; i < 16; ++i) {
        const float r = px[i][0] - m[0], g = px[i][1] - m[1], b = px[i][2] - m[2];
        c[0] += r * r; c[1] += r * g; c[2] += r * b; c[3] += g * g; c[4] += g * b; c[5] += b * b;
    }
    float ax[3] = {0.5f, 0.7f, 0.5f};   // the line through the block's colours
    for (int k = 0; k < 4; ++k) {
        const float x = c[0] * ax[0] + c[1] * ax[1] + c[2] * ax[2], y = c[1] * ax[0] + c[3] * ax[1] + c[4] * ax[2], z = c[2] * ax[0] + c[4] * ax[1] + c[5] * ax[2];
        const float l = std::sqrt(x * x + y * y + z * z);
        if (l < 1e-3f) break;
        ax[0] = x / l; ax[1] = y / l; ax[2] = z / l;
    }
    float lo = 1e9f, hi = -1e9f;
    for (int i = 0; i < 16; ++i) { const float t = (px[i][0] - m[0]) * ax[0] + (px[i][1] - m[1]) * ax[1] + (px[i][2] - m[2]) * ax[2]; lo = std::min(lo, t); hi = std::max(hi, t); }
    const float in = (hi - lo) / 32;
    lo += in; hi -= in;
    float e[2][3];
    for (int k = 0; k < 3; ++k) { e[0][k] = m[k] + ax[k] * hi; e[1][k] = m[k] + ax[k] * lo; }
    uint16_t a = To565(e[0]), b = To565(e[1]);
    if (a < b) std::swap(a, b);
    uint32_t bits = 0;
    if (a != b) {
        uint32_t pal[4];
        uint16_t ab[2] = {a, b};
        surface_detail::Colours565((const uint8_t*)ab, pal, true);
        for (int i = 0; i < 16; ++i) {
            float best = 1e30f;
            uint32_t w = 0;
            for (uint32_t k = 0; k < 4; ++k) {
                const float r = px[i][0] - ((pal[k] >> 16) & 255), g = px[i][1] - ((pal[k] >> 8) & 255), q = px[i][2] - (pal[k] & 255), d = r * r * 0.6f + g * g + q * q * 0.4f;
                if (d < best) { best = d; w = k; }
            }
            bits |= w << (2 * i);
        }
    }
    std::memcpy(out, &a, 2); std::memcpy(out + 2, &b, 2); std::memcpy(out + 4, &bits, 4);
}
inline void PackAlpha(const float a[16], uint8_t* out) {
    int lo = 255, hi = 0, v[16];
    for (int i = 0; i < 16; ++i) { v[i] = std::clamp((int)std::lround(a[i]), 0, 255); lo = std::min(lo, v[i]); hi = std::max(hi, v[i]); }
    out[0] = (uint8_t)hi; out[1] = (uint8_t)lo;
    uint64_t bits = 0;
    if (hi > lo) for (int i = 0; i < 16; ++i) {
        const int k = ((hi - v[i]) * 14 + (hi - lo)) / (2 * (hi - lo));   // 0..7 from the top down
        bits |= (uint64_t)(k == 0 ? 0 : k == 7 ? 1 : k + 1) << (3 * i);
    }
    std::memcpy(out + 2, &bits, 6);
}

inline bool Repeats(const Plane& p, int w, int h, bool x) {   // do its two edges fit together?
    float in = 0, over = 0;
    const int n = x ? h : w;
    for (int i = 0; i < n; ++i) {
        auto at = [&](int k) { return x ? p[(size_t)i * w + k] : p[(size_t)k * w + i]; };
        const int m = x ? w : h;
        over += std::fabs(at(0) - at(m - 1));
        in += (std::fabs(at(0) - at(1)) + std::fabs(at(m - 1) - at(m - 2)) + std::fabs(at(m / 2) - at(m / 2 - 1))) / 3;
    }
    return over < in * 2.5f + n * 2.0f;
}

// levels: how many the original has; the larger ones come on top of as many
inline BigTexture Make(const SurfacePicture& in, int levels, float made) {
    BigTexture out;
    const int most = std::max(in.w, in.h), steps = most <= 128 ? 2 : most <= 256 ? 1 : 0;
    if (!steps || in.w < 8 || in.h < 8 || (in.w & 3) || (in.h & 3) || in.px.size() < (size_t)in.w * in.h) return out;
    const size_t n = (size_t)in.w * in.h;
    Plane ch[4];   // brightness, red and blue against it, alpha
    for (Plane& p : ch) p.resize(n);
    std::vector<uint8_t> known(n);
    Plane rgb[3];
    for (Plane& p : rgb) p.resize(n);
    size_t clear = 0;
    for (size_t i = 0; i < n; ++i) {
        const uint32_t c = in.px[i];
        for (int k = 0; k < 3; ++k) rgb[k][i] = (float)((c >> (16 - 8 * k)) & 255);
        ch[3][i] = (float)(c >> 24);
        if ((c >> 24) < 250) out.alpha = true;
        known[i] = (c >> 24) >= 8;
        clear += !known[i];
    }
    // (are the clear parts one plain colour? else it is a picture with something else in its alpha, a shine or a mask, and stays as it is)
    double m1 = 0, m2 = 0;
    for (size_t i = 0; i < n; ++i) if (!known[i]) { const double v = rgb[0][i] * 0.3 + rgb[1][i] * 0.59 + rgb[2][i] * 0.11; m1 += v; m2 += v * v; }
    if (clear && m2 / clear - (m1 / clear) * (m1 / clear) > 36) clear = 0;
    if (clear && clear < n) for (int k = 0; k < 6; ++k) {   // the colour next to a hole reaches into it: black there would give every leaf a dark rim
        const std::vector<uint8_t> was = known;
        for (int y = 0; y < in.h; ++y) for (int x = 0; x < in.w; ++x) {
            const size_t i = (size_t)y * in.w + x;
            if (was[i]) continue;
            float s[3] = {}; int c = 0;
            for (int b = -1; b <= 1; ++b) for (int a = -1; a <= 1; ++a) {
                const size_t j = (size_t)At(y + b, in.h, true) * in.w + At(x + a, in.w, true);
                if (was[j]) { ++c; for (int q = 0; q < 3; ++q) s[q] += rgb[q][j]; }
            }
            if (c) { for (int q = 0; q < 3; ++q) rgb[q][i] = s[q] / c; known[i] = 1; }
        }
    }
    for (size_t i = 0; i < n; ++i) {
        ch[0][i] = rgb[0][i] * 0.3f + rgb[1][i] * 0.59f + rgb[2][i] * 0.11f;
        ch[1][i] = rgb[0][i] - ch[0][i];
        ch[2][i] = rgb[2][i] - ch[0][i];
    }
    Size s{in.w, in.h, Repeats(ch[0], in.w, in.h, true), Repeats(ch[0], in.w, in.h, false)};
    std::vector<Plane> pyramid[4];   // largest last
    for (int k = 0; k < 4; ++k) pyramid[k].push_back(ch[k]);
    for (int step = 0; step < steps; ++step) {
        for (int k = 0; k < 4; ++k) {
            if (k == 3 && !out.alpha) { pyramid[3].emplace_back((size_t)s.w * s.h * 4, 255.0f); continue; }
            pyramid[k].push_back(k ? Twice(pyramid[k].back(), s, k == 3 ? -0.5f : -0.25f) : Double(pyramid[0].back(), s, (step ? 1.1f : 1.2f) * (1 - (step ? 0.75f : 0.5f) * made), made));
        }
        s.w *= 2; s.h *= 2;
    }
    out.w = s.w; out.h = s.h;
    int w = s.w, h = s.h;
    Plane cur[4];
    for (int l = 0; l < levels + steps; ++l) {
        for (int k = 0; k < 4; ++k) {
            if (l <= steps) cur[k] = pyramid[k][steps - l];
            else {
                const int pw = std::max(w * 2, 1), ph = std::max(h * 2, 1);
                Plane q((size_t)w * h);
                const int qw = (int)(cur[k].size() / (cur[k].size() / (size_t)std::max(pw, 1))), qh = (int)(cur[k].size() / qw);
                for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) {
                    const int x0 = std::min(x * 2, qw - 1), x1 = std::min(x * 2 + 1, qw - 1), y0 = std::min(y * 2, qh - 1), y1 = std::min(y * 2 + 1, qh - 1);
                    q[(size_t)y * w + x] = (cur[k][(size_t)y0 * qw + x0] + cur[k][(size_t)y0 * qw + x1] + cur[k][(size_t)y1 * qw + x0] + cur[k][(size_t)y1 * qw + x1]) * 0.25f;
                }
                (void)ph;
                cur[k].swap(q);
            }
        }
        const int bw = (w + 3) / 4, bh = (h + 3) / 4, bytes = out.alpha ? 16 : 8;
        std::vector<uint8_t> lv((size_t)bw * bh * bytes);
        for (int by = 0; by < bh; ++by) for (int bx = 0; bx < bw; ++bx) {
            float px[16][3], al[16];
            for (int i = 0; i < 16; ++i) {
                const size_t at = (size_t)std::min(by * 4 + i / 4, h - 1) * w + std::min(bx * 4 + i % 4, w - 1);
                const float y = cur[0][at], r = y + cur[1][at], b = y + cur[2][at], g = (y - 0.3f * r - 0.11f * b) / 0.59f;
                px[i][0] = std::clamp(r, 0.0f, 255.0f); px[i][1] = std::clamp(g, 0.0f, 255.0f); px[i][2] = std::clamp(b, 0.0f, 255.0f);
                al[i] = cur[3][at];
            }
            uint8_t* o = &lv[((size_t)by * bw + bx) * bytes];
            if (out.alpha) { PackAlpha(al, o); o += 8; }
            PackColour(px, o);
        }
        out.levels.push_back(std::move(lv));
        if (w == 1 && h == 1) break;
        w = std::max(w / 2, 1); h = std::max(h / 2, 1);
    }
    return out;
}

}  // namespace upscale
