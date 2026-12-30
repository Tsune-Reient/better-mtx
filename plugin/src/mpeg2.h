#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

// A small MPEG-2 video decoder for the PS2 disc's movies (ps2_movie.cpp). Written from the standard (ISO 13818-2) for what
// those files use: Main Profile, 4:2:0, progressive frame pictures with frame prediction and frame DCT only. Anything else
// makes it stop with an error rather than show a broken picture.
struct Mpeg2Frame {
    std::vector<uint8_t> y, u, v;   // width x height, and half of both for u and v; no padding
};

class Mpeg2Video {
public:
    using Sink = std::function<void(const Mpeg2Frame&)>;   // frames in the order they are shown
    explicit Mpeg2Video(Sink sink);

    bool Push(const uint8_t* data, size_t n);   // the next bytes of the stream; false after an error
    bool Finish();                              // the end: decodes what is left and hands out the last frame

    int Width() const { return m_w; }
    int Height() const { return m_h; }
    double Fps() const { return m_fps; }
    const std::string& Error() const { return m_error; }
    int Damaged() const { return m_damaged; }   // strips left out because their data was broken

private:
    struct Bits;
    bool Fail(const char* why);
    bool Unit(size_t from, size_t to);   // one start code and what follows it
    bool Sequence(const uint8_t* p, size_t n);
    bool Extension(const uint8_t* p, size_t n);
    bool Picture(const uint8_t* p, size_t n);
    bool BeginFrame();
    void EndFrame();
    bool Slice(int row, const uint8_t* p, size_t n);
    bool Block(Bits& b, int comp, bool intra, uint8_t* dst, int stride);
    bool Vector(Bits& b, int s, int (&mv)[2]);
    void Predict(const Mpeg2Frame& ref, int mbx, int mby, const int (&mv)[2], bool average);

    Sink m_sink;
    std::string m_error;
    int m_damaged = 0;
    std::vector<uint8_t> m_buf;
    size_t m_scan = 0;
    bool m_started = false;          // a start code is at the front of m_buf

    int m_w = 0, m_h = 0, m_mbw = 0, m_mbh = 0;
    double m_fps = 0;
    bool m_mpeg2 = false;
    uint8_t m_quant[2][64];          // [0] intra, [1] other blocks; in raster order

    int m_type = 0;                  // 1 I, 2 P, 3 B
    int m_fcode[2][2] = {};
    int m_dcPrec = 0;
    bool m_qLinear = true, m_vlc1 = false, m_altScan = false;
    bool m_inFrame = false, m_pictureReady = false;

    Mpeg2Frame m_frames[3];
    int m_old = -1, m_new = -1, m_cur = -1;   // reference frames (older, newer) and the one being decoded
    int m_qscale = 0;
    int m_dc[3] = {};
    int m_pmv[2][2] = {};            // [forward, backward][x, y]
};
