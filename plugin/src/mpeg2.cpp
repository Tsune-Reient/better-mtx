// See mpeg2.h. Table numbers are those of ISO/IEC 13818-2, annex B.
#include "mpeg2.h"

#include <emmintrin.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>

namespace {

const uint8_t kZigzag[64] = {0,  1,  8,  16, 9,  2,  3,  10, 17, 24, 32, 25, 18, 11, 4,  5,  12, 19, 26, 33, 40, 48,
                             41, 34, 27, 20, 13, 6,  7,  14, 21, 28, 35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23,
                             30, 37, 44, 51, 58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63};
const uint8_t kIntraQuant[64] = {8,  16, 19, 22, 26, 27, 29, 34, 16, 16, 22, 24, 27, 29, 34, 37, 19, 22, 26, 27, 29, 34,
                                 34, 38, 22, 22, 26, 27, 29, 34, 37, 40, 22, 26, 27, 29, 32, 35, 40, 48, 26, 27, 29, 32,
                                 35, 40, 48, 58, 26, 27, 29, 34, 38, 46, 56, 69, 27, 29, 35, 38, 46, 56, 69, 83};
// quantiser_scale for q_scale_type 1
const uint8_t kQScale1[32] = {0,  1,  2,  3,  4,  5,  6,  7,  8,  10, 12, 14, 16, 18, 20,  22,
                              24, 28, 32, 36, 40, 44, 48, 52, 56, 64, 72, 80, 88, 96, 104, 112};

struct Code { const char* bits; int value; };

// B-1: macroblock_address_increment
const Code kAddr[] = {{"1", 1}, {"011", 2}, {"010", 3}, {"0011", 4}, {"0010", 5}, {"00011", 6}, {"00010", 7},
    {"0000111", 8}, {"0000110", 9}, {"00001011", 10}, {"00001010", 11}, {"00001001", 12}, {"00001000", 13},
    {"00000111", 14}, {"00000110", 15}, {"0000010111", 16}, {"0000010110", 17}, {"0000010101", 18}, {"0000010100", 19},
    {"0000010011", 20}, {"0000010010", 21}, {"00000100011", 22}, {"00000100010", 23}, {"00000100001", 24},
    {"00000100000", 25}, {"00000011111", 26}, {"00000011110", 27}, {"00000011101", 28}, {"00000011100", 29},
    {"00000011011", 30}, {"00000011010", 31}, {"00000011001", 32}, {"00000011000", 33}, {"00000001000", 34 /* escape */}};

// B-2 to B-4: macroblock_type
enum { kQuant = 1, kForward = 2, kBackward = 4, kPattern = 8, kIntra = 16 };
const Code kTypeI[] = {{"1", kIntra}, {"01", kIntra | kQuant}};
const Code kTypeP[] = {{"1", kForward | kPattern}, {"01", kPattern}, {"001", kForward}, {"00011", kIntra},
    {"00010", kForward | kPattern | kQuant}, {"00001", kPattern | kQuant}, {"000001", kIntra | kQuant}};
const Code kTypeB[] = {{"10", kForward | kBackward}, {"11", kForward | kBackward | kPattern}, {"010", kBackward},
    {"011", kBackward | kPattern}, {"0010", kForward}, {"0011", kForward | kPattern}, {"00011", kIntra},
    {"00010", kForward | kBackward | kPattern | kQuant}, {"000011", kForward | kPattern | kQuant},
    {"000010", kBackward | kPattern | kQuant}, {"000001", kIntra | kQuant}};

// B-9: coded_block_pattern
const Code kCbp[] = {{"111", 60}, {"1101", 4}, {"1100", 8}, {"1011", 16}, {"1010", 32}, {"10011", 12}, {"10010", 48},
    {"10001", 20}, {"10000", 40}, {"01111", 28}, {"01110", 44}, {"01101", 52}, {"01100", 56}, {"01011", 1}, {"01010", 61},
    {"01001", 2}, {"01000", 62}, {"001111", 24}, {"001110", 36}, {"001101", 3}, {"001100", 63}, {"0010111", 5},
    {"0010110", 9}, {"0010101", 17}, {"0010100", 33}, {"0010011", 6}, {"0010010", 10}, {"0010001", 18}, {"0010000", 34},
    {"00011111", 7}, {"00011110", 11}, {"00011101", 19}, {"00011100", 35}, {"00011011", 13}, {"00011010", 49},
    {"00011001", 21}, {"00011000", 41}, {"00010111", 14}, {"00010110", 50}, {"00010101", 22}, {"00010100", 42},
    {"00010011", 15}, {"00010010", 51}, {"00010001", 23}, {"00010000", 43}, {"00001111", 25}, {"00001110", 37},
    {"00001101", 26}, {"00001100", 38}, {"00001011", 29}, {"00001010", 45}, {"00001001", 53}, {"00001000", 57},
    {"00000111", 30}, {"00000110", 46}, {"00000101", 54}, {"00000100", 58}, {"000000111", 31}, {"000000110", 47},
    {"000000101", 55}, {"000000100", 59}, {"000000011", 27}, {"000000010", 39}, {"000000001", 0}};

// B-10: motion_code, without its sign
const Code kMotion[] = {{"1", 0}, {"01", 1}, {"001", 2}, {"0001", 3}, {"000011", 4}, {"0000101", 5}, {"0000100", 6},
    {"0000011", 7}, {"000001011", 8}, {"000001010", 9}, {"000001001", 10}, {"0000010001", 11}, {"0000010000", 12},
    {"0000001111", 13}, {"0000001110", 14}, {"0000001101", 15}, {"0000001100", 16}};

// B-12 and B-13: dct_dc_size
const Code kDcLuma[] = {{"100", 0}, {"00", 1}, {"01", 2}, {"101", 3}, {"110", 4}, {"1110", 5}, {"11110", 6}, {"111110", 7},
    {"1111110", 8}, {"11111110", 9}, {"111111110", 10}, {"111111111", 11}};
const Code kDcChroma[] = {{"00", 0}, {"01", 1}, {"10", 2}, {"110", 3}, {"1110", 4}, {"11110", 5}, {"111110", 6},
    {"1111110", 7}, {"11111110", 8}, {"111111110", 9}, {"1111111110", 10}, {"1111111111", 11}};

// B-14 and B-15: run and level, without the sign. RL(64, 0) ends a block, RL(65, 0) is the escape.
constexpr int RL(int run, int level) { return run << 8 | level; }
const Code kDctShared[] = {   // the long codes, the same in both tables
    {"0000000010110", RL(1, 6)}, {"0000000010101", RL(1, 7)}, {"0000000010100", RL(2, 5)}, {"0000000010011", RL(3, 4)},
    {"0000000010010", RL(5, 3)}, {"0000000010001", RL(9, 2)}, {"0000000010000", RL(10, 2)}, {"0000000011111", RL(22, 1)},
    {"0000000011110", RL(23, 1)}, {"0000000011101", RL(24, 1)}, {"0000000011100", RL(25, 1)}, {"0000000011011", RL(26, 1)},
    {"00000000011111", RL(0, 16)}, {"00000000011110", RL(0, 17)}, {"00000000011101", RL(0, 18)},
    {"00000000011100", RL(0, 19)}, {"00000000011011", RL(0, 20)}, {"00000000011010", RL(0, 21)},
    {"00000000011001", RL(0, 22)}, {"00000000011000", RL(0, 23)}, {"00000000010111", RL(0, 24)},
    {"00000000010110", RL(0, 25)}, {"00000000010101", RL(0, 26)}, {"00000000010100", RL(0, 27)},
    {"00000000010011", RL(0, 28)}, {"00000000010010", RL(0, 29)}, {"00000000010001", RL(0, 30)},
    {"00000000010000", RL(0, 31)}, {"000000000011000", RL(0, 32)}, {"000000000010111", RL(0, 33)},
    {"000000000010110", RL(0, 34)}, {"000000000010101", RL(0, 35)}, {"000000000010100", RL(0, 36)},
    {"000000000010011", RL(0, 37)}, {"000000000010010", RL(0, 38)}, {"000000000010001", RL(0, 39)},
    {"000000000010000", RL(0, 40)}, {"000000000011111", RL(1, 8)}, {"000000000011110", RL(1, 9)},
    {"000000000011101", RL(1, 10)}, {"000000000011100", RL(1, 11)}, {"000000000011011", RL(1, 12)},
    {"000000000011010", RL(1, 13)}, {"000000000011001", RL(1, 14)}, {"0000000000010011", RL(1, 15)},
    {"0000000000010010", RL(1, 16)}, {"0000000000010001", RL(1, 17)}, {"0000000000010000", RL(1, 18)},
    {"0000000000010100", RL(6, 3)}, {"0000000000011010", RL(11, 2)}, {"0000000000011001", RL(12, 2)},
    {"0000000000011000", RL(13, 2)}, {"0000000000010111", RL(14, 2)}, {"0000000000010110", RL(15, 2)},
    {"0000000000010101", RL(16, 2)}, {"0000000000011111", RL(27, 1)}, {"0000000000011110", RL(28, 1)},
    {"0000000000011101", RL(29, 1)}, {"0000000000011100", RL(30, 1)}, {"0000000000011011", RL(31, 1)},
    {"000000011100", RL(3, 3)}, {"000000010010", RL(4, 3)}, {"000000011110", RL(6, 2)}, {"000000010101", RL(7, 2)},
    {"000000010001", RL(8, 2)}, {"000000011111", RL(17, 1)}, {"000000011010", RL(18, 1)}, {"000000011001", RL(19, 1)},
    {"000000010111", RL(20, 1)}, {"000000010110", RL(21, 1)}, {"000001", RL(65, 0)}};
const Code kDct0[] = {{"10", RL(64, 0)}, {"11", RL(0, 1)}, {"011", RL(1, 1)}, {"0100", RL(0, 2)}, {"0101", RL(2, 1)},
    {"00101", RL(0, 3)}, {"00111", RL(3, 1)}, {"00110", RL(4, 1)}, {"000110", RL(1, 2)}, {"000111", RL(5, 1)},
    {"000101", RL(6, 1)}, {"000100", RL(7, 1)}, {"0000110", RL(0, 4)}, {"0000100", RL(2, 2)}, {"0000111", RL(8, 1)},
    {"0000101", RL(9, 1)}, {"00100110", RL(0, 5)}, {"00100001", RL(0, 6)}, {"00100101", RL(1, 3)}, {"00100100", RL(3, 2)},
    {"00100111", RL(10, 1)}, {"00100011", RL(11, 1)}, {"00100010", RL(12, 1)}, {"00100000", RL(13, 1)},
    {"0000001010", RL(0, 7)}, {"0000001100", RL(1, 4)}, {"0000001011", RL(2, 3)}, {"0000001111", RL(4, 2)},
    {"0000001001", RL(5, 2)}, {"0000001110", RL(14, 1)}, {"0000001101", RL(15, 1)}, {"0000001000", RL(16, 1)},
    {"000000011101", RL(0, 8)}, {"000000011000", RL(0, 9)}, {"000000010011", RL(0, 10)}, {"000000010000", RL(0, 11)},
    {"000000011011", RL(1, 5)}, {"000000010100", RL(2, 4)}, {"0000000011010", RL(0, 12)}, {"0000000011001", RL(0, 13)},
    {"0000000011000", RL(0, 14)}, {"0000000010111", RL(0, 15)}};
const Code kDct1[] = {{"0110", RL(64, 0)}, {"10", RL(0, 1)}, {"010", RL(1, 1)}, {"110", RL(0, 2)}, {"00101", RL(2, 1)},
    {"0111", RL(0, 3)}, {"00111", RL(3, 1)}, {"000110", RL(4, 1)}, {"00110", RL(1, 2)}, {"000111", RL(5, 1)},
    {"0000110", RL(6, 1)}, {"0000100", RL(7, 1)}, {"11100", RL(0, 4)}, {"0000111", RL(2, 2)}, {"0000101", RL(8, 1)},
    {"1111000", RL(9, 1)}, {"11101", RL(0, 5)}, {"000101", RL(0, 6)}, {"1111001", RL(1, 3)}, {"00100110", RL(3, 2)},
    {"1111010", RL(10, 1)}, {"00100001", RL(11, 1)}, {"00100101", RL(12, 1)}, {"00100100", RL(13, 1)},
    {"000100", RL(0, 7)}, {"00100111", RL(1, 4)}, {"11111100", RL(2, 3)}, {"11111101", RL(4, 2)}, {"000000100", RL(5, 2)},
    {"000000101", RL(14, 1)}, {"000000111", RL(15, 1)}, {"0000001101", RL(16, 1)}, {"1111011", RL(0, 8)},
    {"1111100", RL(0, 9)}, {"00100011", RL(0, 10)}, {"00100010", RL(0, 11)}, {"00100000", RL(1, 5)},
    {"0000001100", RL(2, 4)}, {"11111010", RL(0, 12)}, {"11111011", RL(0, 13)}, {"11111110", RL(0, 14)},
    {"11111111", RL(0, 15)}};

struct Entry { int16_t value; uint8_t len; };   // len 0: no such code

template <int N> struct Table {
    Entry e[1 << N] = {};
    template <size_t K> explicit Table(const Code (&codes)[K]) { for (const Code& c : codes) Add(c); }
    void Add(const Code& c) {
        const int len = (int)std::strlen(c.bits);
        int v = 0;
        for (const char* p = c.bits; *p; ++p) v = v * 2 + (*p - '0');
        for (int i = 0; i < 1 << (N - len); ++i) e[(v << (N - len)) + i] = {(int16_t)c.value, (uint8_t)len};
    }
};

// The two DCT tables in two steps: codes that begin with 000000 are the only ones longer than 9 bits.
struct DctTable {
    Entry shortCodes[512] = {}, longCodes[1024] = {};
    template <size_t K> explicit DctTable(const Code (&codes)[K]) {
        for (const Code& c : codes) Add(c);
        for (const Code& c : kDctShared) Add(c);
    }
    void Add(const Code& c) {
        const int len = (int)std::strlen(c.bits);
        int v = 0;
        for (const char* p = c.bits; *p; ++p) v = v * 2 + (*p - '0');
        const Entry entry{(int16_t)c.value, (uint8_t)len};
        const int from = v << (16 - len), to = (v + 1) << (16 - len);
        for (int i = from; i < to && i < 1024; ++i) longCodes[i] = entry;
        if (from >= 1024) for (int i = from >> 7; i < to >> 7; ++i) shortCodes[i] = entry;
    }
    const Entry& Find(uint32_t next16) const { return next16 < 1024 ? longCodes[next16] : shortCodes[next16 >> 7]; }
};

struct Tables {
    Table<11> addr{kAddr};
    Table<6> typeI{kTypeI}, typeP{kTypeP}, typeB{kTypeB};
    Table<9> cbp{kCbp};
    Table<10> motion{kMotion};
    Table<9> dcLuma{kDcLuma};
    Table<10> dcChroma{kDcChroma};
    DctTable dct0{kDct0}, dct1{kDct1};
};
const Tables& T() { static const Tables t; return t; }

// ---- inverse DCT: 8 columns at a time, turned over, and again --------------------------------------------------------
constexpr float C1 = 0.4903926402f, C2 = 0.4619397663f, C3 = 0.4157348062f, C4 = 0.3535533906f, C5 = 0.2777851165f,
                C6 = 0.1913417162f, C7 = 0.0975451610f;   // cos(k pi / 16) / 2

void Columns(__m128* m) {   // m[row]: four columns
    auto k = [](float f) { return _mm_set1_ps(f); };
    const __m128 a = _mm_mul_ps(_mm_add_ps(m[0], m[4]), k(C4)), b = _mm_mul_ps(_mm_sub_ps(m[0], m[4]), k(C4));
    const __m128 c = _mm_add_ps(_mm_mul_ps(m[2], k(C2)), _mm_mul_ps(m[6], k(C6)));
    const __m128 d = _mm_sub_ps(_mm_mul_ps(m[2], k(C6)), _mm_mul_ps(m[6], k(C2)));
    const __m128 e0 = _mm_add_ps(a, c), e3 = _mm_sub_ps(a, c), e1 = _mm_add_ps(b, d), e2 = _mm_sub_ps(b, d);
    auto odd = [&](float p, float q, float r, float s) {
        return _mm_add_ps(_mm_add_ps(_mm_mul_ps(m[1], k(p)), _mm_mul_ps(m[3], k(q))),
                          _mm_add_ps(_mm_mul_ps(m[5], k(r)), _mm_mul_ps(m[7], k(s))));
    };
    const __m128 o0 = odd(C1, C3, C5, C7), o1 = odd(C3, -C7, -C1, -C5), o2 = odd(C5, -C1, C7, C3), o3 = odd(C7, -C5, C3, -C1);
    m[0] = _mm_add_ps(e0, o0); m[7] = _mm_sub_ps(e0, o0);
    m[1] = _mm_add_ps(e1, o1); m[6] = _mm_sub_ps(e1, o1);
    m[2] = _mm_add_ps(e2, o2); m[5] = _mm_sub_ps(e2, o2);
    m[3] = _mm_add_ps(e3, o3); m[4] = _mm_sub_ps(e3, o3);
}

void Transpose(__m128 (&l)[8], __m128 (&r)[8]) {   // l: columns 0-3, r: columns 4-7
    _MM_TRANSPOSE4_PS(l[0], l[1], l[2], l[3]);
    _MM_TRANSPOSE4_PS(l[4], l[5], l[6], l[7]);
    _MM_TRANSPOSE4_PS(r[0], r[1], r[2], r[3]);
    _MM_TRANSPOSE4_PS(r[4], r[5], r[6], r[7]);
    for (int i = 0; i < 4; ++i) std::swap(l[4 + i], r[i]);
}

// Coefficients to 8x8 pixels: written (intra) or added to the prediction.
void PutBlock(const int16_t* coef, bool intra, uint8_t* dst, int stride) {
    __m128 l[8], r[8];
    const __m128i zero = _mm_setzero_si128();
    for (int i = 0; i < 8; ++i) {
        const __m128i row = _mm_load_si128((const __m128i*)(coef + i * 8));
        l[i] = _mm_cvtepi32_ps(_mm_srai_epi32(_mm_unpacklo_epi16(zero, row), 16));
        r[i] = _mm_cvtepi32_ps(_mm_srai_epi32(_mm_unpackhi_epi16(zero, row), 16));
    }
    Columns(l); Columns(r);
    Transpose(l, r);
    Columns(l); Columns(r);
    Transpose(l, r);
    for (int i = 0; i < 8; ++i, dst += stride) {
        __m128i v = _mm_packs_epi32(_mm_cvtps_epi32(l[i]), _mm_cvtps_epi32(r[i]));
        if (!intra) v = _mm_adds_epi16(v, _mm_unpacklo_epi8(_mm_loadl_epi64((const __m128i*)dst), zero));
        _mm_storel_epi64((__m128i*)dst, _mm_packus_epi16(v, v));
    }
}

// ---- motion: a w x h block at half pixel steps -----------------------------------------------------------------------
void MoveBlock(const uint8_t* src, int stride, uint8_t* dst, int w, int h, bool halfX, bool halfY, bool average) {
    const __m128i zero = _mm_setzero_si128();
    const __m128i two = _mm_set1_epi16(2);
    for (int y = 0; y < h; ++y, src += stride, dst += stride) {
        for (int x = 0; x < w; x += 8) {
            auto at = [&](int o) { return _mm_loadl_epi64((const __m128i*)(src + x + o)); };
            __m128i p;
            if (halfX && halfY) {
                const __m128i s = _mm_add_epi16(
                    _mm_add_epi16(_mm_unpacklo_epi8(at(0), zero), _mm_unpacklo_epi8(at(1), zero)),
                    _mm_add_epi16(_mm_unpacklo_epi8(at(stride), zero), _mm_unpacklo_epi8(at(stride + 1), zero)));
                p = _mm_srli_epi16(_mm_add_epi16(s, two), 2);
                p = _mm_packus_epi16(p, p);
            } else if (halfX) p = _mm_avg_epu8(at(0), at(1));
            else if (halfY) p = _mm_avg_epu8(at(0), at(stride));
            else p = at(0);
            if (average) p = _mm_avg_epu8(p, _mm_loadl_epi64((const __m128i*)(dst + x)));
            _mm_storel_epi64((__m128i*)(dst + x), p);
        }
    }
}

}  // namespace

// ---- reading bits ------------------------------------------------------------------------------------------------------
struct Mpeg2Video::Bits {   // the buffer has 8 spare bytes behind its end
    const uint8_t* p;
    size_t pos = 0, end;
    Bits(const uint8_t* d, size_t n) : p(d), end(n * 8) {}
    uint32_t Peek(int n) const {   // 1 to 25
        if (pos > end) return 0;
        uint32_t v;
        std::memcpy(&v, p + (pos >> 3), 4);
        return (_byteswap_ulong(v) << (pos & 7)) >> (32 - n);
    }
    void Skip(int n) { pos += n; }
    uint32_t Get(int n) { const uint32_t v = Peek(n); pos += n; return v; }
    bool Over() const { return pos > end; }
    template <int N> int Read(const Table<N>& t) {   // -1: no such code
        const Entry& e = t.e[Peek(N)];
        if (!e.len) return -1;
        pos += e.len;
        return e.value;
    }
};

Mpeg2Video::Mpeg2Video(Sink sink) : m_sink(std::move(sink)) {
    std::memcpy(m_quant[0], kIntraQuant, 64);
    std::memset(m_quant[1], 16, 64);
}

bool Mpeg2Video::Fail(const char* why) {
    if (m_error.empty()) m_error = why;
    return false;
}

bool Mpeg2Video::Push(const uint8_t* data, size_t n) {
    if (!m_error.empty()) return false;
    m_buf.insert(m_buf.end(), data, data + n);
    size_t from = 0;
    for (;;) {   // each start code ends the unit before it
        const uint8_t* b = m_buf.data();
        size_t i = m_scan;
        while (i + 3 < m_buf.size()) {
            if (b[i + 2] > 1) i += 3;
            else if (b[i] || b[i + 1] || b[i + 2] != 1) ++i;
            else break;
        }
        m_scan = i;
        if (i + 3 >= m_buf.size()) break;
        if (m_started && !Unit(from, i)) return false;
        m_started = true;
        from = i;
        m_scan = i + 3;
    }
    if (from) {
        m_buf.erase(m_buf.begin(), m_buf.begin() + from);
        m_scan -= from;
    }
    return true;
}

bool Mpeg2Video::Finish() {
    if (!m_error.empty()) return false;
    const size_t n = m_buf.size();
    m_buf.insert(m_buf.end(), 8, 0);
    if (m_started && !Unit(0, n)) return false;
    m_buf.clear();
    m_started = false;
    EndFrame();
    if (m_new >= 0) m_sink(m_frames[m_new]);
    m_new = m_old = -1;
    return true;
}

bool Mpeg2Video::Unit(size_t from, size_t to) {
    if (to < from + 4) return true;
    const uint8_t* p = m_buf.data() + from + 4;
    const size_t n = to - from - 4;
    const int code = m_buf[from + 3];
    if (code >= 1 && code <= 0xAF) {
        if (Slice(code - 1, p, n)) return true;
        // Damaged data: the rest of this strip keeps the last picture, and it goes on (TRAVISH.PSS has one such strip on the disc itself).
        // Without its headers or references, or with damage everywhere, it can't be played.
        if (!m_inFrame || ++m_damaged > 200) return false;
        m_error.clear();
        return true;
    }
    if (code == 0xB5) return Extension(p, n);
    EndFrame();
    if (code == 0xB3) return Sequence(p, n);
    if (code == 0x00) return Picture(p, n);
    return true;   // groups of pictures, user data, the end of the sequence
}

bool Mpeg2Video::Sequence(const uint8_t* p, size_t n) {
    if (n < 8) return Fail("short sequence header");
    Bits b(p, n);
    const int w = b.Get(12), h = b.Get(12);
    b.Skip(4);
    static const double kFps[16] = {0, 24000 / 1001.0, 24, 25, 30000 / 1001.0, 30, 50, 60000 / 1001.0, 60};
    const double fps = kFps[b.Get(4)];
    b.Skip(18 + 1 + 10 + 1);
    std::memcpy(m_quant[0], kIntraQuant, 64);
    std::memset(m_quant[1], 16, 64);
    for (int k = 0; k < 2; ++k)
        if (b.Get(1)) for (int i = 0; i < 64; ++i) m_quant[k][kZigzag[i]] = (uint8_t)b.Get(8);
    if (b.Over() || w < 16 || h < 16 || w > 1920 || h > 1152 || fps <= 0) return Fail("bad sequence header");
    m_fps = fps;
    if (m_w && (w != m_w || h != m_h)) return Fail("the size changes");
    if (!m_w) {
        if (w % 16 || h % 16) return Fail("size not a multiple of 16");
        m_w = w; m_h = h; m_mbw = w / 16; m_mbh = h / 16;
        for (Mpeg2Frame& f : m_frames) {
            f.y.assign((size_t)w * h, 16);
            f.u.assign((size_t)w * h / 4, 128);
            f.v.assign((size_t)w * h / 4, 128);
        }
    }
    return true;
}

bool Mpeg2Video::Extension(const uint8_t* p, size_t n) {
    Bits b(p, n);
    const int id = b.Get(4);
    if (id == 1) {   // sequence
        b.Skip(8);
        const bool progressive = b.Get(1) != 0;
        const int chroma = b.Get(2);
        if (!progressive) return Fail("interlaced sequence");
        if (chroma != 1) return Fail("not 4:2:0");
        m_mpeg2 = true;
    } else if (id == 3) {   // quantiser matrices
        for (int k = 0; k < 2; ++k)
            if (b.Get(1)) for (int i = 0; i < 64; ++i) m_quant[k][kZigzag[i]] = (uint8_t)b.Get(8);
    } else if (id == 8) {   // picture coding
        for (auto& dir : m_fcode) for (int& f : dir) f = b.Get(4);
        m_dcPrec = b.Get(2);
        const int structure = b.Get(2);
        b.Skip(1);
        const bool frameOnly = b.Get(1) != 0, concealment = b.Get(1) != 0;
        m_qLinear = b.Get(1) == 0;
        m_vlc1 = b.Get(1) != 0;
        m_altScan = b.Get(1) != 0;
        if (structure != 3 || !frameOnly) return Fail("field pictures or prediction");
        if (concealment) return Fail("concealment vectors");
        if (m_altScan) return Fail("alternate scan");
        m_pictureReady = true;
    }
    return b.Over() ? Fail("short extension") : true;
}

bool Mpeg2Video::Picture(const uint8_t* p, size_t n) {
    Bits b(p, n);
    b.Skip(10);
    m_type = b.Get(3);
    if (b.Over() || m_type < 1 || m_type > 3) return Fail("bad picture type");
    m_pictureReady = false;
    return true;
}

bool Mpeg2Video::BeginFrame() {
    if (!m_w || !m_mpeg2 || !m_pictureReady) return Fail("slice before its headers");
    if ((m_type == 2 && m_new < 0) || (m_type == 3 && (m_old < 0 || m_new < 0))) return Fail("no reference frame");
    m_cur = 0;
    while (m_cur == m_old || m_cur == m_new) ++m_cur;
    if (m_type != 3 && m_cur > 2) return Fail("no free frame");
    // blocks no slice covers keep the last picture
    const int from = m_new >= 0 ? m_new : -1;
    if (from >= 0) m_frames[m_cur] = m_frames[from];
    m_inFrame = true;
    return true;
}

void Mpeg2Video::EndFrame() {
    if (!m_inFrame) return;
    m_inFrame = false;
    if (m_type == 3) { m_sink(m_frames[m_cur]); return; }   // B: shown at once
    if (m_new >= 0) m_sink(m_frames[m_new]);                // the reference before it is next in line
    m_old = m_new;
    m_new = m_cur;
}

bool Mpeg2Video::Vector(Bits& b, int s, int (&mv)[2]) {
    for (int t = 0; t < 2; ++t) {
        const int code = b.Read(T().motion);
        if (code < 0) return Fail("bad motion code");
        const int fcode = m_fcode[s][t], rsize = fcode - 1;
        if (fcode < 1 || fcode > 9) return Fail("bad f_code");
        int delta = 0;
        if (code) {
            const bool minus = b.Get(1) != 0;
            delta = ((code - 1) << rsize) + (rsize ? (int)b.Get(rsize) : 0) + 1;
            if (minus) delta = -delta;
        }
        const int f = 16 << rsize;
        int v = m_pmv[s][t] + delta;
        if (v < -f) v += 2 * f;
        else if (v >= f) v -= 2 * f;
        m_pmv[s][t] = mv[t] = v;
    }
    return true;
}

void Mpeg2Video::Predict(const Mpeg2Frame& ref, int mbx, int mby, const int (&mv)[2], bool average) {
    Mpeg2Frame& cur = m_frames[m_cur];
    auto plane = [&](const std::vector<uint8_t>& from, std::vector<uint8_t>& to, int size, int w, int h, int vx, int vy) {
        // vectors that leave the picture (not allowed) are held at its edge
        const int x2 = std::clamp(mbx * size * 2 + vx, 0, (w - size) * 2), y2 = std::clamp(mby * size * 2 + vy, 0, (h - size) * 2);
        MoveBlock(&from[(size_t)(y2 >> 1) * w + (x2 >> 1)], w, &to[(size_t)mby * size * w + mbx * size], size, size,
                  (x2 & 1) != 0, (y2 & 1) != 0, average);
    };
    plane(ref.y, cur.y, 16, m_w, m_h, mv[0], mv[1]);
    plane(ref.u, cur.u, 8, m_w / 2, m_h / 2, mv[0] / 2, mv[1] / 2);
    plane(ref.v, cur.v, 8, m_w / 2, m_h / 2, mv[0] / 2, mv[1] / 2);
}

bool Mpeg2Video::Block(Bits& b, int comp, bool intra, uint8_t* dst, int stride) {
    alignas(16) int16_t coef[64] = {};
    const uint8_t* quant = m_quant[intra ? 0 : 1];
    const DctTable& table = intra && m_vlc1 ? T().dct1 : T().dct0;
    int i = 0, sum = 0;
    if (intra) {
        const int size = comp ? b.Read(T().dcChroma) : b.Read(T().dcLuma);
        if (size < 0) return Fail("bad DC size");
        if (size) {
            const int v = (int)b.Get(size);
            m_dc[comp] += v >> (size - 1) ? v : v - (1 << size) + 1;
        }
        const int dc = std::clamp(m_dc[comp] << (3 - m_dcPrec), -2048, 2047);
        coef[0] = (int16_t)dc;
        sum = dc;
        i = 1;
    } else if (b.Peek(1)) {   // the first coefficient of other blocks: "1s" is run 0, level 1
        b.Skip(1);
        const int v = std::min(3 * quant[0] * m_qscale / 32, 2047);
        coef[0] = (int16_t)(b.Get(1) ? -v : v);
        sum = coef[0];
        i = 1;
    }
    for (;;) {
        const Entry& e = table.Find(b.Peek(16));
        if (!e.len) return Fail("bad DCT code");
        b.Skip(e.len);
        int run = e.value >> 8, level = e.value & 0xFF;
        bool minus;
        if (run == 64) break;
        if (run == 65) {
            run = (int)b.Get(6);
            level = (int)b.Get(12);
            minus = level >= 2048;
            if (minus) level = 4096 - level;
        } else minus = b.Get(1) != 0;
        i += run;
        if (i > 63) return Fail("too many coefficients");
        const int at = kZigzag[i++];
        int v = (2 * level + (intra ? 0 : 1)) * quant[at] * m_qscale / 32;
        v = minus ? -std::min(v, 2048) : std::min(v, 2047);
        coef[at] = (int16_t)v;
        sum += v;
    }
    if (!(sum & 1)) coef[63] ^= 1;   // mismatch control
    if (b.Over()) return Fail("a slice ends early");
    PutBlock(coef, intra, dst, stride);
    return true;
}

bool Mpeg2Video::Slice(int row, const uint8_t* p, size_t n) {
    if (!m_inFrame && !BeginFrame()) return false;
    if (row >= m_mbh) return Fail("slice below the picture");
    Bits b(p, n);
    auto scale = [&] { const int c = (int)b.Get(5); m_qscale = m_qLinear ? c * 2 : kQScale1[c]; };
    auto resetDc = [&] { m_dc[0] = m_dc[1] = m_dc[2] = 1 << (7 + m_dcPrec); };
    auto resetVectors = [&] { std::memset(m_pmv, 0, sizeof m_pmv); };
    scale();
    if (b.Get(1)) {   // intra slice flag and extra information
        b.Skip(8);
        while (b.Get(1)) { b.Skip(8); if (b.Over()) return Fail("bad slice header"); }
    }
    resetDc();
    resetVectors();
    Mpeg2Frame& cur = m_frames[m_cur];
    int x = -1, last = 0;   // last: the type of the block before, which skipped blocks of B pictures repeat
    int mv[2][2] = {};
    while (!b.Over() && b.end - std::min(b.pos, b.end) >= 1) {
        // the slice ends in zero bits up to the next start code
        if (b.end - b.pos < 24 ? b.Peek((int)std::min<size_t>(b.end - b.pos, 23)) == 0 : b.Peek(23) == 0) break;
        int inc = 0, a;
        while ((a = b.Read(T().addr)) == 34) inc += 33;
        if (a < 0) return Fail("bad address");
        inc += a;
        if (x < 0) x = inc - 1;   // a slice starts where its first block says
        else {
            for (int k = 1; k < inc; ++k) {   // skipped blocks
                if (++x >= m_mbw) return Fail("skipped past the edge");
                resetDc();
                if (m_type == 2) { resetVectors(); mv[0][0] = mv[0][1] = 0; Predict(m_frames[m_new], x, row, mv[0], false); }
                else if (m_type == 3) {
                    if (!(last & (kForward | kBackward))) return Fail("skipped after intra");
                    if (last & kForward) Predict(m_frames[m_old], x, row, m_pmv[0], false);
                    if (last & kBackward) Predict(m_frames[m_new], x, row, m_pmv[1], (last & kForward) != 0);
                } else return Fail("skipped in an I picture");
            }
            ++x;
        }
        if (x >= m_mbw) return Fail("past the edge");
        const int type = m_type == 1 ? b.Read(T().typeI) : m_type == 2 ? b.Read(T().typeP) : b.Read(T().typeB);
        if (type < 0) return Fail("bad block type");
        if (type & kQuant) scale();
        const bool intra = (type & kIntra) != 0;
        if (intra) resetVectors();
        else {
            resetDc();
            if (type & kForward) { if (!Vector(b, 0, mv[0])) return false; }
            else if (m_type == 2) { resetVectors(); mv[0][0] = mv[0][1] = 0; }
            if (type & kBackward && !Vector(b, 1, mv[1])) return false;
            if (m_type == 2) Predict(m_frames[m_new], x, row, mv[0], false);
            else {
                if (type & kForward) Predict(m_frames[m_old], x, row, mv[0], false);
                if (type & kBackward) Predict(m_frames[m_new], x, row, mv[1], (type & kForward) != 0);
            }
        }
        int cbp = intra ? 63 : 0;
        if (type & kPattern && (cbp = b.Read(T().cbp)) < 0) return Fail("bad block pattern");
        for (int k = 0; k < 4; ++k)
            if (cbp & 32 >> k && !Block(b, 0, intra, &cur.y[(size_t)(row * 16 + (k >> 1) * 8) * m_w + x * 16 + (k & 1) * 8], m_w)) return false;
        if (cbp & 2 && !Block(b, 1, intra, &cur.u[(size_t)row * 8 * (m_w / 2) + x * 8], m_w / 2)) return false;
        if (cbp & 1 && !Block(b, 2, intra, &cur.v[(size_t)row * 8 * (m_w / 2) + x * 8], m_w / 2)) return false;
        last = type;
    }
    return true;
}
