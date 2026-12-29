#pragma once

#include <emmintrin.h>

#include <algorithm>
#include <cstdint>
#include <vector>

// A 4:2:0 picture (BT.601, 16..235) to 32-bit BGRX rows. The colour planes are interpolated, not doubled: MPEG-2 puts a
// colour sample level with every other pixel across, and half way between two rows. Width: a multiple of 16.
inline void YuvToBgrx(const uint8_t* y, const uint8_t* u, const uint8_t* v, int w, int h, uint8_t* dst, int pitch) {
    const int cw = w / 2, ch = h / 2;
    std::vector<int16_t> rows((size_t)(cw + 1) * 2);
    int16_t *ru = rows.data(), *rv = ru + cw + 1;
    const __m128i zero = _mm_setzero_si128(), mid = _mm_set1_epi16(1024), low = _mm_set1_epi16(16), half = _mm_set1_epi16(8);
    const __m128i ky = _mm_set1_epi16(9539), kr = _mm_set1_epi16(13075), kgu = _mm_set1_epi16(-3209),
                  kgv = _mm_set1_epi16(-6660), kb = _mm_set1_epi16(16525);   // the usual factors x 8192
    const __m128i full = _mm_set1_epi8(-1);
    for (int row = 0; row < h; ++row, dst += pitch) {
        const int near_ = row / 2, far_ = std::clamp(row & 1 ? near_ + 1 : near_ - 1, 0, ch - 1);
        auto blend = [&](const uint8_t* plane, int16_t* out) {
            const uint8_t *a = plane + (size_t)near_ * cw, *b = plane + (size_t)far_ * cw;
            for (int i = 0; i < cw; ++i) out[i] = (int16_t)(a[i] * 3 + b[i]);
            out[cw] = out[cw - 1];
        };
        blend(u, ru);
        blend(v, rv);
        const uint8_t* py = y + (size_t)row * w;
        for (int x = 0; x < w; x += 16) {
            const __m128i ys = _mm_loadu_si128((const __m128i*)(py + x));
            auto spread = [&](const int16_t* c, __m128i (&out)[2]) {   // 8 samples to 16 pixels, minus the middle, x 128
                const __m128i a = _mm_loadu_si128((const __m128i*)(c + x / 2)), b = _mm_loadu_si128((const __m128i*)(c + x / 2 + 1));
                const __m128i even = _mm_add_epi16(a, a), odd = _mm_add_epi16(a, b);
                out[0] = _mm_slli_epi16(_mm_sub_epi16(_mm_unpacklo_epi16(even, odd), mid), 4);
                out[1] = _mm_slli_epi16(_mm_sub_epi16(_mm_unpackhi_epi16(even, odd), mid), 4);
            };
            __m128i cu[2], cv[2], r[2], g[2], b[2];
            spread(ru, cu);
            spread(rv, cv);
            for (int k = 0; k < 2; ++k) {
                __m128i l = k ? _mm_unpackhi_epi8(ys, zero) : _mm_unpacklo_epi8(ys, zero);
                l = _mm_add_epi16(_mm_mulhi_epi16(_mm_slli_epi16(_mm_sub_epi16(l, low), 7), ky), half);
                r[k] = _mm_srai_epi16(_mm_add_epi16(l, _mm_mulhi_epi16(cv[k], kr)), 4);
                g[k] = _mm_srai_epi16(_mm_add_epi16(l, _mm_add_epi16(_mm_mulhi_epi16(cu[k], kgu), _mm_mulhi_epi16(cv[k], kgv))), 4);
                b[k] = _mm_srai_epi16(_mm_add_epi16(l, _mm_mulhi_epi16(cu[k], kb)), 4);
            }
            const __m128i R = _mm_packus_epi16(r[0], r[1]), G = _mm_packus_epi16(g[0], g[1]), B = _mm_packus_epi16(b[0], b[1]);
            const __m128i bg0 = _mm_unpacklo_epi8(B, G), bg1 = _mm_unpackhi_epi8(B, G);
            const __m128i ra0 = _mm_unpacklo_epi8(R, full), ra1 = _mm_unpackhi_epi8(R, full);
            __m128i* o = (__m128i*)(dst + (size_t)x * 4);
            _mm_storeu_si128(o, _mm_unpacklo_epi16(bg0, ra0));
            _mm_storeu_si128(o + 1, _mm_unpackhi_epi16(bg0, ra0));
            _mm_storeu_si128(o + 2, _mm_unpacklo_epi16(bg1, ra1));
            _mm_storeu_si128(o + 3, _mm_unpackhi_epi16(bg1, ra1));
        }
    }
}
