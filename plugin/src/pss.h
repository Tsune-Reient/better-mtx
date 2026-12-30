#pragma once

#include <cstdint>
#include <cstring>
#include <vector>

// Takes the PS2's movie files (.PSS, an MPEG-2 program stream) apart: video, and sound as 16-bit PCM (private stream 1 with
// Sony's "SShd" header; left and right come in turns of `interleave` bytes).
class PssReader {
public:
    int rate = 0, channels = 0;
    bool soundOk = false;

    // Hands over the file's next bytes; what they complete goes to video(data, n) and sound(samples, frames).
    template <class V, class S> bool Push(const uint8_t* data, size_t n, V&& video, S&& sound) {
        m_buf.insert(m_buf.end(), data, data + n);
        const uint8_t* b = m_buf.data();
        const size_t size = m_buf.size();
        size_t i = 0;
        bool ok = true;
        while (ok && i + 14 <= size) {
            if (b[i] || b[i + 1] || b[i + 2] != 1) { ++i; continue; }
            const int t = b[i + 3];
            if (t == 0xBA) { i += 14 + (b[i + 13] & 7); continue; }   // pack header
            if (t < 0xBB) { i += 4; continue; }
            const size_t len = (size_t)b[i + 4] << 8 | b[i + 5];
            if (i + 6 + len > size) break;
            const size_t head = 9 + (size_t)b[i + 8];
            if (len + 6 > head) {
                if (t == 0xE0) ok = video(b + i + head, len + 6 - head);
                else if (t == 0xBD && len + 6 > head + 4) Sound(b + i + head + 4, len + 6 - head - 4, sound);
            }
            i += 6 + len;
        }
        if (i > size) { m_skip = i - size; i = size; }
        m_buf.erase(m_buf.begin(), m_buf.begin() + i);
        return ok;
    }

private:
    template <class S> void Sound(const uint8_t* p, size_t n, S&& sound) {
        m_pcm.insert(m_pcm.end(), p, p + n);
        size_t at = 0;
        if (!m_header) {
            if (m_pcm.size() < 40) return;
            auto u32 = [&](size_t o) { uint32_t v; std::memcpy(&v, m_pcm.data() + o, 4); return v; };
            const uint32_t head = u32(4);
            m_header = true;
            if (std::memcmp(m_pcm.data(), "SShd", 4) || head < 24 || head > 64) return;
            rate = (int)u32(12);
            channels = (int)u32(16);
            m_interleave = u32(20);
            soundOk = u32(8) == 1 && channels == 2 && rate >= 8000 && rate <= 96000 && m_interleave >= 2 && m_interleave <= 65536;
            at = 8 + head + 8;   // and past "SSbd" with its size
            if (at > m_pcm.size()) { soundOk = false; return; }
        }
        if (!soundOk) { m_pcm.clear(); return; }
        const size_t block = (size_t)m_interleave * 2, half = m_interleave / 2;
        m_out.resize(half * 2);
        for (; at + block <= m_pcm.size(); at += block) {
            const int16_t* s = (const int16_t*)(m_pcm.data() + at);
            for (size_t k = 0; k < half; ++k) { m_out[k * 2] = s[k]; m_out[k * 2 + 1] = s[half + k]; }
            sound(m_out.data(), half);
        }
        m_pcm.erase(m_pcm.begin(), m_pcm.begin() + at);
    }

    std::vector<uint8_t> m_buf, m_pcm;
    std::vector<int16_t> m_out;
    size_t m_skip = 0;
    uint32_t m_interleave = 0;
    bool m_header = false;
};
