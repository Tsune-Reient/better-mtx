#pragma once
// Surface Detail: a texture's bumps, shine and metal, worked out from its own picture (surface.cpp runs this in the background). Whatever texture
// the game has loaded, a mod's too, gets its map. They are kept on the disk (map_cache.cpp): when Build makes other maps, raise kVersion there.
//   r, g  slope along u and v, 128 = flat, 32 a slope of 1:2 (height in texels over a texel, so it stays right at any size)
//   b     0..127 shine of what isn't metal, 128..255 shine of metal
//   a     height, 128 = the middle
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

struct SurfacePicture { int w = 0, h = 0; std::vector<uint32_t> px; };   // 0xAARRGGBB
struct SurfaceStats { float sat = 0, lum = 0, sigma = 0, noise = 0, stripes = 0, holes = 0, print = 0, green = 0, metal = 0, bump = 0, gloss = 0, grain = 0, made = 0; };   // made: by people (painted, sewn, forged, sawn), not dirt, rock or plants
struct SurfaceMap { int w = 0, h = 0; std::vector<std::vector<uint32_t>> levels; SurfaceStats stats; bool cut = false; };   // cut: leaves, people: cut out, drawn over each other many times

namespace surface_detail {

inline float Step(float a, float b, float x) { x = std::clamp((x - a) / (b - a), 0.0f, 1.0f); return x * x * (3 - 2 * x); }

inline void Colours565(const uint8_t* b, uint32_t c[4], bool four) {
    uint16_t q[2];
    std::memcpy(q, b, 4);
    int v[4][3];
    for (int i = 0; i < 2; ++i) { v[i][0] = ((q[i] >> 11) & 31) * 255 / 31; v[i][1] = ((q[i] >> 5) & 63) * 255 / 63; v[i][2] = (q[i] & 31) * 255 / 31; }
    const bool opaque = four || q[0] > q[1];
    for (int k = 0; k < 3; ++k) {
        v[2][k] = opaque ? (2 * v[0][k] + v[1][k]) / 3 : (v[0][k] + v[1][k]) / 2;
        v[3][k] = opaque ? (v[0][k] + 2 * v[1][k]) / 3 : 0;
    }
    for (int i = 0; i < 4; ++i) c[i] = (i == 3 && !opaque ? 0u : 0xFF000000u) | v[i][0] << 16 | v[i][1] << 8 | v[i][2];
}

// kind 1, 3, 5: DXT. pitch: bytes a row of blocks
inline void DecodeDxt(const uint8_t* src, int pitch, int kind, SurfacePicture& out) {
    const int step = kind == 1 ? 8 : 16;
    for (int y = 0; y < out.h; y += 4) for (int x = 0; x < out.w; x += 4) {
        const uint8_t* b = src + (size_t)(y / 4) * pitch + (size_t)(x / 4) * step;
        uint8_t alpha[16];
        std::memset(alpha, 255, sizeof alpha);
        if (kind == 3) for (int i = 0; i < 16; ++i) alpha[i] = (uint8_t)(((b[i / 2] >> (i & 1 ? 4 : 0)) & 15) * 17);
        if (kind == 5) {
            int a[8] = {b[0], b[1]};
            for (int i = 1; i < 7; ++i) a[i + 1] = a[0] > a[1] ? ((7 - i) * a[0] + i * a[1]) / 7 : i < 5 ? ((5 - i) * a[0] + i * a[1]) / 5 : i == 5 ? 0 : 255;
            uint64_t bits = 0;
            std::memcpy(&bits, b + 2, 6);
            for (int i = 0; i < 16; ++i) alpha[i] = (uint8_t)a[(bits >> (3 * i)) & 7];
        }
        const uint8_t* cb = kind == 1 ? b : b + 8;
        uint32_t c[4], ix;
        Colours565(cb, c, kind != 1);
        std::memcpy(&ix, cb + 4, 4);
        for (int i = 0; i < 16; ++i) {
            const int px = x + (i & 3), py = y + (i >> 2);
            if (px >= out.w || py >= out.h) continue;
            uint32_t v = c[(ix >> (2 * i)) & 3];
            if (kind != 1) v = (v & 0xFFFFFF) | (uint32_t)alpha[i] << 24;
            out.px[(size_t)py * out.w + px] = v;
        }
    }
}

using Plane = std::vector<float>;
inline void Blur(Plane& p, int w, int h, int r) {   // a box, twice, over the texture's own edges (they repeat)
    if (r < 1) return;
    Plane t(p.size());
    const float k = 1.0f / (2 * r + 1);
    for (int pass = 0; pass < 2; ++pass) {
        for (int y = 0; y < h; ++y) {
            float s = 0;
            const float* row = &p[(size_t)y * w];
            for (int i = -r; i <= r; ++i) s += row[((i % w) + w) % w];
            for (int x = 0; x < w; ++x) { t[(size_t)y * w + x] = s * k; s += row[(x + r + 1) % w] - row[(((x - r) % w) + w) % w]; }
        }
        for (int x = 0; x < w; ++x) {
            float s = 0;
            for (int i = -r; i <= r; ++i) s += t[(size_t)(((i % h) + h) % h) * w + x];
            for (int y = 0; y < h; ++y) { p[(size_t)y * w + x] = s * k; s += t[(size_t)((y + r + 1) % h) * w + x] - t[(size_t)((((y - r) % h) + h) % h) * w + x]; }
        }
    }
}

inline float Hash(int x, int y, unsigned seed) {   // -1..1
    unsigned n = (unsigned)x * 374761393u + (unsigned)y * 668265263u + seed * 2246822519u;
    n = (n ^ (n >> 13)) * 1274126177u;
    return ((n ^ (n >> 16)) & 0xFFFF) / 32767.5f - 1.0f;
}

// Of a texture with holes: how much is hole, how coloured the rest, and how far its holes repeat in rows or columns (a fence, a net: near 1)
struct Shape { float holes = 0, sat = 0, green = 0, order = 0; };
inline Shape ShapeOf(const SurfacePicture& p) {
    Shape s;
    const int w = p.w, h = p.h;
    const size_t n = (size_t)w * h;
    if (w < 8 || h < 8 || p.px.size() < n) return s;
    Plane a(n);
    float in = 0;
    for (size_t i = 0; i < n; ++i) {
        const uint32_t c = p.px[i];
        const float r = ((c >> 16) & 255) / 255.0f, g = ((c >> 8) & 255) / 255.0f, b = (c & 255) / 255.0f, hi = std::max(r, std::max(g, b)), lo = std::min(r, std::min(g, b));
        a[i] = (c >> 24) >= 96 ? 1.0f : 0.0f;
        in += a[i]; s.sat += a[i] * (hi - lo) / (hi + 0.06f);
        if (g > r * 1.02f && g > b * 1.08f) s.green += a[i];
    }
    s.holes = 1 - in / n;
    s.sat /= std::max(in, 1.0f); s.green /= std::max(in, 1.0f);
    const float mean = in / n, var = mean * (1 - mean);
    if (var < 0.01f) return s;
    for (int axis = 0; axis < 2; ++axis) {   // the picture against itself, moved: past its first dip, how alike does it get again
        const int len = axis ? h : w;
        bool dip = false;
        for (int m = 2; m <= len / 2; ++m) {
            float sum = 0;
            for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) sum += (a[(size_t)y * w + x] - mean) * (a[(size_t)(axis ? (y + m) % h : y) * w + (axis ? x : (x + m) % w)] - mean);
            const float like = sum / n / var;
            if (like < 0.25f) dip = true;
            if (dip) s.order = std::max(s.order, like);
        }
    }
    return s;
}

inline SurfaceMap Build(const SurfacePicture& in) {
    SurfaceMap out;
    int w = in.w, h = in.h;
    const size_t n = (size_t)w * h;
    if (w < 4 || h < 4 || in.px.size() < n) return out;
    SurfaceStats& s = out.stats;
    Plane L(n), sat(n);
    double sumL = 0, sumS = 0, sumC = 0, green = 0;
    for (size_t i = 0; i < n; ++i) {
        const uint32_t c = in.px[i];
        const float r = ((c >> 16) & 255) / 255.0f, g = ((c >> 8) & 255) / 255.0f, b = (c & 255) / 255.0f, a = (c >> 24) >= 96 ? 1.0f : 0.0f;
        const float hi = std::max(r, std::max(g, b)), lo = std::min(r, std::min(g, b));
        L[i] = r * 0.3f + g * 0.59f + b * 0.11f;
        sat[i] = (hi - lo) / (hi + 0.06f);
        sumL += L[i] * a; sumS += sat[i] * a; sumC += a;
        if (g > r * 1.02f && g > b * 1.08f) green += a;
    }
    s.holes = 1.0f - (float)(sumC / n);
    sumC = std::max(sumC, 1.0);
    s.lum = (float)(sumL / sumC);
    s.sat = (float)(sumS / sumC);
    s.green = (float)(green / sumC);
    for (size_t i = 0; i < n; ++i) if ((in.px[i] >> 24) < 96) L[i] = s.lum;   // a hole's edge is no bump
    Plane D = L;
    Blur(D, w, h, std::max(2, std::min(w, h) / 10));
    double var = 0, lap = 0, lap2 = 0, gx2 = 0, gy2 = 0, flat = 0, satVar = 0;
    for (size_t i = 0; i < n; ++i) { D[i] = L[i] - D[i]; var += D[i] * D[i]; satVar += (sat[i] - s.sat) * (sat[i] - s.sat); }
    s.sigma = (float)std::sqrt(var / n);
    for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) {
        const float c = L[(size_t)y * w + x], l = L[(size_t)y * w + (x + w - 1) % w], r = L[(size_t)y * w + (x + 1) % w], u = L[(size_t)((y + h - 1) % h) * w + x], d = L[(size_t)((y + 1) % h) * w + x];
        const float q = std::fabs(c - (l + r + u + d) * 0.25f);
        lap += q;
        lap2 += q * q;
        flat += q < 0.012f;
        gx2 += (r - l) * (r - l);
        gy2 += (d - u) * (d - u);
    }
    s.noise = (float)(lap / n) / (s.sigma + 0.01f);
    s.stripes = (float)(std::fabs(gx2 - gy2) / (gx2 + gy2 + 1e-9));
    // a sign, a banner, a painted board: even areas with hard edges, or many colours
    s.print = std::max(Step(0.42f, 0.7f, (float)(flat / n)) * Step(0.05f, 0.11f, s.sigma), Step(0.2f, 0.3f, (float)std::sqrt(satVar / n)));
    const float grey = 1 - Step(0.11f, 0.24f, s.sat), leaves = Step(0.12f, 0.3f, s.holes) * Step(0.25f, 0.5f, s.green), smooth = 1 - Step(0.22f, 0.5f, s.noise), lines = Step(0.55f, 0.8f, s.stripes);
    // metal: grey, not dark, not plain, and polished, ribbed (sheds, pipes) or a frame with holes in it (girders, grandstands, fences). Rock, asphalt,
    // tyres, worn wood and dark cloth are grey too, but grainy or dark (looked through on three levels' textures, test option surfdump).
    s.metal = grey * Step(0.20f, 0.36f, s.lum) * Step(0.008f, 0.025f, s.sigma) * std::max({1 - Step(0.19f, 0.33f, s.noise), lines, Step(0.25f, 0.45f, s.holes)}) * (1 - s.print) > 0.5f ? 1.0f : 0.0f;
    out.cut = s.metal <= 0 && s.holes > 0.25f;
    // Dirt, rock, bark and leaves are busy all over; letters, cloth and boards are calm with a few hard edges (how even the detail is: 0.72 and more
    // against 0.61 to 0.72, looked at on 55 of the game's textures).
    const float even = (float)((lap / n) / (std::sqrt(lap2 / n) + 1e-6));
    s.made = std::max({1 - Step(0.68f, 0.76f, even), 1 - Step(0.20f, 0.28f, s.noise), s.print, s.metal, Step(0.55f, 0.8f, s.stripes)}) * (1 - leaves);
    s.bump = (0.62f - 0.40f * std::max(s.print, leaves)) * (1 - 0.45f * s.metal) * Step(0.004f, 0.02f, s.sigma);
    s.gloss = s.metal > 0 ? 0.72f : 0.08f * s.made + (0.24f + 0.26f * smooth) * (1 - 0.45f * std::max(s.green, leaves)) + 0.16f * s.print + 0.14f * lines * (1 - s.green);   // (painted ribbed iron)
    s.grain = (1 - s.metal) * (1 - s.print) * (1 - leaves) * (0.35f + 0.65f * Step(0.2f, 0.5f, s.noise)) * 0.5f;

    const float gain = std::min(1.0f / (s.sigma + 0.015f), 16.0f);
    for (float& v : D) { v *= gain; v /= 1 + std::fabs(v) * 0.35f; }
    // small textures are drawn far larger than they are: twice the size, with finer grain than they hold
    int up = 1;
    if (std::max(w, h) <= 128) {
        up = 2;
        const int W = w * 2, H = h * 2;
        Plane U((size_t)W * H), S2((size_t)W * H);
        for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) {
            const float fx = (x + 0.5f) * 0.5f - 0.5f + w, fy = (y + 0.5f) * 0.5f - 0.5f + h;
            const int x0 = (int)fx, y0 = (int)fy;
            float tx = fx - x0, ty = fy - y0;
            tx = tx * tx * (3 - 2 * tx) * 0.5f + tx * 0.5f; ty = ty * ty * (3 - 2 * ty) * 0.5f + ty * 0.5f;
            auto at = [&](const Plane& p) {
                const float a = p[(size_t)(y0 % h) * w + x0 % w], b = p[(size_t)(y0 % h) * w + (x0 + 1) % w], c = p[(size_t)((y0 + 1) % h) * w + x0 % w], d = p[(size_t)((y0 + 1) % h) * w + (x0 + 1) % w];
                return (a + (b - a) * tx) * (1 - ty) + (c + (d - c) * tx) * ty;
            };
            U[(size_t)y * W + x] = at(D);
            S2[(size_t)y * W + x] = at(sat);
        }
        D.swap(U); sat.swap(S2);
        w = W; h = H;
    }
    if (s.grain > 0.02f) {
        Plane g((size_t)w * h);
        for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) g[(size_t)y * w + x] = Hash(x, y, 7);
        for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x)
            D[(size_t)y * w + x] += s.grain * (g[(size_t)y * w + x] * 0.45f + (g[(size_t)y * w + (x + 1) % w] + g[(size_t)((y + 1) % h) * w + x] + g[(size_t)((y + 1) % h) * w + (x + 1) % w]) * 0.25f);
    }
    const size_t m = (size_t)w * h;
    Plane X(m), Y(m), G(m), V(m, 0.0f);
    for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) {
        const size_t i = (size_t)y * w + x;
        const float k = s.bump * 0.5f * up;
        float sx = (D[(size_t)y * w + (x + 1) % w] - D[(size_t)y * w + (x + w - 1) % w]) * k, sy = (D[(size_t)((y + 1) % h) * w + x] - D[(size_t)((y + h - 1) % h) * w + x]) * k;
        const float e = 1 / std::sqrt(1 + (sx * sx + sy * sy) * 0.35f);   // eases towards the steepest
        X[i] = sx * e; Y[i] = sy * e;
        float g = s.gloss;
        if (s.metal > 0) g *= (1 + 0.22f * D[i]) * (1 - 0.75f * Step(0.25f, 0.5f, sat[i]));   // polished where bright, dull where rusty
        else g *= 1 - (0.16f + 0.24f * s.made) * D[i];                                                        // damp and worn where dark
        G[i] = std::clamp(g, 0.02f, 0.98f);
    }
    for (float& v : D) v = std::clamp(v * 0.16f, -0.5f, 0.5f);
    out.w = w; out.h = h;
    for (;;) {
        std::vector<uint32_t> lv((size_t)w * h);
        for (size_t i = 0; i < lv.size(); ++i) {
            auto b = [](float v) { return (uint32_t)std::clamp((int)std::lround(v), 0, 255); };
            const float g = G[i] / (1 + 2.5f * V[i]);   // what is rough smaller than a texel shines less, not nowhere
            lv[i] = b(128 + D[i] * 255) << 24 | b(128 + X[i] * 64) << 16 | b(128 + Y[i] * 64) << 8 | (s.metal > 0 ? 128 + b(g * 127) : b(g * 127));
        }
        out.levels.push_back(std::move(lv));
        if (w == 1 && h == 1) break;
        const int W = std::max(w / 2, 1), H = std::max(h / 2, 1);
        Plane x2((size_t)W * H), y2 = x2, g2 = x2, v2 = x2, d2 = x2;
        for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) {
            const int xa = std::min(x * 2, w - 1), xb = std::min(x * 2 + 1, w - 1), ya = std::min(y * 2, h - 1), yb = std::min(y * 2 + 1, h - 1);
            const size_t q[4] = {(size_t)ya * w + xa, (size_t)ya * w + xb, (size_t)yb * w + xa, (size_t)yb * w + xb}, o = (size_t)y * W + x;
            float sq = 0;
            for (size_t i : q) { x2[o] += X[i] * 0.25f; y2[o] += Y[i] * 0.25f; g2[o] += G[i] * 0.25f; d2[o] += D[i] * 0.25f; sq += (X[i] * X[i] + Y[i] * Y[i] + V[i]) * 0.25f; }
            v2[o] = std::max(sq - x2[o] * x2[o] - y2[o] * y2[o], 0.0f);
        }
        X.swap(x2); Y.swap(y2); G.swap(g2); V.swap(v2); D.swap(d2);
        w = W; h = H;
    }
    return out;
}

// The fine grain for what is rough (sSfGrain): dust in three sizes and small stones, 256 x 256, repeating. r, g slope as above, b height.
inline std::vector<uint32_t> Grain(int n) {
    Plane D((size_t)n * n, 0.0f);
    for (int oct = 0; oct < 3; ++oct) {
        const int cell = 8 >> oct;
        const float amp = oct == 0 ? 0.55f : oct == 1 ? 0.4f : 0.3f;
        for (int y = 0; y < n; ++y) for (int x = 0; x < n; ++x) {
            const int cx = x / cell, cy = y / cell, m = n / cell;
            float tx = (float)(x % cell) / cell, ty = (float)(y % cell) / cell;
            tx = tx * tx * (3 - 2 * tx); ty = ty * ty * (3 - 2 * ty);
            const float a = Hash(cx, cy, 31 + oct), b = Hash((cx + 1) % m, cy, 31 + oct), c = Hash(cx, (cy + 1) % m, 31 + oct), d = Hash((cx + 1) % m, (cy + 1) % m, 31 + oct);
            D[(size_t)y * n + x] += amp * ((a + (b - a) * tx) * (1 - ty) + (c + (d - c) * tx) * ty);
        }
    }
    for (int i = 0; i < 260; ++i) {   // stones
        const int cx = (int)((Hash(i, 1, 5) * 0.5f + 0.5f) * (n - 1)), cy = (int)((Hash(i, 2, 5) * 0.5f + 0.5f) * (n - 1));
        const float r = 2.0f + 4.0f * (Hash(i, 3, 5) * 0.5f + 0.5f) * (Hash(i, 4, 5) * 0.5f + 0.5f), e = 0.7f + 0.3f * Hash(i, 6, 5), t = Hash(i, 7, 5) * 3.1f, ct = std::cos(t), st = std::sin(t);
        for (int v = -8; v <= 8; ++v) for (int u = -8; u <= 8; ++u) {
            const float p = (u * ct + v * st) / r, q = (v * ct - u * st) / (r * e), k = 1 - p * p - q * q;
            if (k > 0) { float& h = D[(size_t)((cy + v + n) % n) * n + (cx + u + n) % n]; h = std::max(h, 0.35f + 1.25f * std::sqrt(k)); }
        }
    }
    std::vector<uint32_t> px((size_t)n * n);
    auto b = [](float v) { return (uint32_t)std::clamp((int)std::lround(v), 0, 255); };
    for (int y = 0; y < n; ++y) for (int x = 0; x < n; ++x) {
        const float sx = (D[(size_t)y * n + (x + 1) % n] - D[(size_t)y * n + (x + n - 1) % n]) * 0.42f, sy = (D[(size_t)((y + 1) % n) * n + x] - D[(size_t)((y + n - 1) % n) * n + x]) * 0.42f;
        px[(size_t)y * n + x] = 0xFF000000u | b(128 + sx * 64) << 16 | b(128 + sy * 64) << 8 | b(128 + D[(size_t)y * n + x] * 60);
    }
    return px;
}

// A dug up track (sSfClod), 256 x 256 for 56 inches, repeating: hard-edged lumps over each other, crumbs, soft hollows between.
inline std::vector<uint32_t> Clods(int n) {
    Plane D((size_t)n * n, 0.0f);
    auto u = [](int i, int k) { return Hash(i, k, 91) * 0.5f + 0.5f; };
    for (int i = 0; i < 5200; ++i) {
        const bool big = i > 4700, mid = i > 3600;   // crumbs first, the big ones over them
        const float r = big ? 9 + 11 * u(i, 3) * u(i, 4) : mid ? 5 + 4 * u(i, 3) : 2 + 2.5f * u(i, 3), tall = (big ? 0.85f : mid ? 0.55f : 0.30f) * (0.55f + 0.45f * u(i, 5));
        const float cx = u(i, 1) * n, cy = u(i, 2) * n;
        float a[6][3];
        for (int k = 0; k < 6; ++k) { const float t = (k + 0.7f * u(i, 10 + k)) * 1.0472f, s = 0.75f + 0.6f * u(i, 20 + k); a[k][0] = std::cos(t) * s; a[k][1] = std::sin(t) * s; a[k][2] = 0; }
        const float lx = (u(i, 6) - 0.5f) * 0.7f, ly = (u(i, 7) - 0.5f) * 0.7f;   // its top lies askew
        const int R = (int)(r * 1.5f) + 1;
        for (int y = -R; y <= R; ++y) for (int x = -R; x <= R; ++x) {
            const float px = x / r, py = y / r;
            float e = 0;
            for (const auto& q : a) e = std::max(e, px * q[0] + py * q[1]);
            if (e >= 1) continue;
            const float h = tall * std::min((1 - e) * 2.4f, 1.0f) * (0.82f + lx * px + ly * py);
            float& o = D[(size_t)(((int)cy + y + n) % n) * n + ((int)cx + x + n) % n];
            o = std::max(o, h);
        }
    }
    Plane W = D;
    Blur(W, n, n, 26);   // hollows: not the same height everywhere
    for (size_t i = 0; i < D.size(); ++i) D[i] = std::clamp(D[i] * 0.9f + 0.05f, 0.0f, 1.0f);
    Plane near_ = D;
    Blur(near_, n, n, 7);
    std::vector<uint32_t> px((size_t)n * n);
    auto b = [](float v) { return (uint32_t)std::clamp((int)std::lround(v), 0, 255); };
    const float k = 2.6f / (2 * 56.0f / n) * 0.55f;   // inches an inch, eased: straight walls only flicker
    for (int y = 0; y < n; ++y) for (int x = 0; x < n; ++x) {
        const size_t i = (size_t)y * n + x;
        const float sx = (D[(size_t)y * n + (x + 1) % n] - D[(size_t)y * n + (x + n - 1) % n]) * k, sy = (D[(size_t)((y + 1) % n) * n + x] - D[(size_t)((y + n - 1) % n) * n + x]) * k;
        px[i] = b((0.6f + (D[i] - near_[i]) * 1.5f) * 255) << 24 | b(128 + sx * 32) << 16 | b(128 + sy * 32) << 8 | b(D[i] * 255);
    }
    return px;
}

}  // namespace surface_detail
