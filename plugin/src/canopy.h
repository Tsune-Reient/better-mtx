// Sunlight through a crown of leaves, as a picture that repeats (0 shade .. 1 sun), for the pockets of light in the woods (PS_SunlitAll, PS_Dapple).
// User 2026-12-28: "why does the light pockets look like blobs on forests (eg: redwood)? can we make it varied as if it came from leaves and tree leaf
// canopies". It was a handful of soft ellipses. Now sprays of leaves are laid over each other, thick in some places and thin in others: ragged
// openings with leaves in their edges, and small round suns where hardly any light gets through (every tiny gap throws a picture of the sun).
#pragma once
#include <algorithm>
#include <cmath>
#include <vector>

namespace canopy {

struct Rnd {
    unsigned s;
    float operator()() { s = s * 1664525u + 1013904223u; return (s >> 8) / 16777216.0f; }
};

// soft noise of `cells` x `cells` that repeats, added to out
inline void Noise(std::vector<float>& out, int n, int cells, float amount, Rnd& rnd) {
    std::vector<float> g((size_t)cells * cells);
    for (float& v : g) v = rnd() * 2 - 1;
    std::vector<int> i0(n), i1(n);
    std::vector<float> f(n);
    for (int i = 0; i < n; ++i) {
        const float p = (float)i * cells / n, t = p - std::floor(p);
        i0[i] = (int)p % cells; i1[i] = (i0[i] + 1) % cells; f[i] = t * t * (3 - 2 * t);
    }
    for (int y = 0; y < n; ++y) {
        const float *a = &g[(size_t)i0[y] * cells], *b = &g[(size_t)i1[y] * cells];
        for (int x = 0; x < n; ++x) {
            const float p = a[i0[x]] + (a[i1[x]] - a[i0[x]]) * f[x], q = b[i0[x]] + (b[i1[x]] - b[i0[x]]) * f[x];
            out[(size_t)y * n + x] += (p + (q - p) * f[y]) * amount;
        }
    }
}

// a leaf: pointed at both ends, from its stalk at x, y towards dx, dy
inline void Leaf(std::vector<float>& sky, int n, float x, float y, float dx, float dy, float len, float half) {
    const float ex = x + dx * len, ey = y + dy * len, r = half + 1.5f;
    const int x0 = (int)std::floor(std::min(x, ex) - r), x1 = (int)std::ceil(std::max(x, ex) + r);
    const int y0 = (int)std::floor(std::min(y, ey) - r), y1 = (int)std::ceil(std::max(y, ey) + r);
    for (int v = y0; v <= y1; ++v) for (int u = x0; u <= x1; ++u) {
        const float px = u - x, py = v - y, along = (px * dx + py * dy) / len;
        if (along <= 0 || along >= 1) continue;
        const float wide = half * 4.0f * along * (1 - along), side = std::fabs(py * dx - px * dy);
        const float in = std::clamp(wide - side + 0.5f, 0.0f, 1.0f);
        if (in <= 0) continue;
        float& s = sky[(size_t)(v & (n - 1)) * n + (u & (n - 1))];
        s = std::min(s, 1 - in);
    }
}

inline void Blur(std::vector<float>& a, int n, int r) {   // box, across then down
    std::vector<float> t(a.size());
    const float k = 1.0f / (2 * r + 1);
    for (int pass = 0; pass < 2; ++pass) {
        for (int y = 0; y < n; ++y) {
            const float* in = &a[(size_t)y * n];
            float s = 0;
            for (int i = -r; i <= r; ++i) s += in[i & (n - 1)];
            for (int x = 0; x < n; ++x) { t[(size_t)x * n + y] = s * k; s += in[(x + r + 1) & (n - 1)] - in[(x - r) & (n - 1)]; }   // (turned over: the second pass goes down)
        }
        a.swap(t);
    }
}

// n a power of two
inline std::vector<float> Make(int n) {
    Rnd rnd{20271228};
    const size_t all = (size_t)n * n;
    std::vector<float> thick(all, 0.68f), sky(all, 1.0f);
    Noise(thick, n, 5, 0.62f, rnd); Noise(thick, n, 17, 0.50f, rnd); Noise(thick, n, 37, 0.42f, rnd);   // (user 2026-12-28: "too dense": wide shade, the openings in groups)
    const float px = n / 1024.0f;   // sizes below are for 1024
    for (int k = 0; k < 22000; ++k) {   // sprays: a bent twig with leaves on both sides
        float x = rnd() * n, y = rnd() * n, a = rnd() * 6.2832f;
        const float big = 0.55f + rnd() * rnd() * 0.8f, bend = (rnd() - 0.5f) * 0.5f, keep = rnd();
        const int pairs = 4 + (int)(rnd() * 5);
        if (keep > std::clamp(thick[((size_t)y & (n - 1)) * n + ((size_t)x & (n - 1))] * 2.0f - 0.62f, 0.015f, 1.0f)) continue;
        for (int i = 0; i < pairs; ++i) {
            const float taper = 1 - 0.55f * i / pairs, step = (4 + rnd() * 5) * big * px;
            x += std::cos(a) * step; y += std::sin(a) * step; a += bend;
            for (int side = -1; side <= 1; side += 2) {
                if (rnd() < 0.2f) continue;
                const float b = a + side * (0.3f + rnd() * 1.4f), len = (7 + rnd() * 9) * big * taper * px;
                Leaf(sky, n, x + (rnd() - 0.5f) * 5 * px, y + (rnd() - 0.5f) * 5 * px, std::cos(b), std::sin(b), len, len * (0.16f + rnd() * 0.14f));
            }
        }
        Leaf(sky, n, x, y, std::cos(a), std::sin(a), 10 * big * px, 2 * big * px);
    }
    // The sun is no point: what hangs high up has a soft edge, the low branches a sharper one
    std::vector<float> high = sky;
    const int half = n / 2;
    for (int y = 0; y < n; ++y) for (int x = 0; x < n; ++x)   // (another part of the same crown, turned)
        high[(size_t)y * n + x] = sky[(size_t)((x + half / 2) & (n - 1)) * n + ((y + half) & (n - 1))];
    Blur(high, n, std::max(1, (int)(5 * px))); Blur(high, n, std::max(1, (int)(4 * px)));
    Blur(sky, n, 1); Blur(sky, n, 2);
    for (size_t i = 0; i < all; ++i) {
        const float h = std::clamp((high[i] - 0.10f) * 2.4f, 0.0f, 1.0f), l = std::clamp((sky[i] - 0.14f) * 1.5f, 0.0f, 1.0f);
        const float open = std::clamp((0.50f - thick[i]) * 2.2f, 0.0f, 1.0f);   // a real hole in the crown: only the low leaves in front of it
        const float deep = std::clamp((0.98f - thick[i]) * 2.0f, 0.04f, 1.0f);   // under the thickest parts only a glimmer
        sky[i] = l * (h + (1 - h) * open) * deep;
    }
    return sky;
}

}  // namespace canopy
