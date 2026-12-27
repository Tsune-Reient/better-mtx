#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

// Nintendo HD Rumble (Switch Pro Controller): each grip plays two tones, a high one (82-1253 Hz) and a low one
// (41-626 Hz), each with a strength. Encoding as in SDL_hidapi_switch.c / dekuNukem's rumble_data_table.md; SDL's own rumble is
// both tones at 150 Hz, the same in both grips; it refuses these packets for joined Joy-Cons (JoyConPair in hid_rumble.h instead) and Switch 2 pads.
struct HdTone { float hz = 160, amp = 0; };
struct HdGrip { HdTone hi, lo; };
struct HdSink {   // a way to the motors other than SDL's
    virtual ~HdSink() = default;
    virtual bool Send(const HdGrip& left, const HdGrip& right) = 0;   // false: not now, try again
};

inline int HdAmpIndex(float a) {   // 0..100: the table's rows
    if (a < 0.004f) return 0;
    const float i = a > 0.2249f ? std::log2(a * 8.7f) * 32 : a > 0.1125f ? std::log2(a * 17.0f) * 16 : 15 + 4 * std::log2(a / 0.1125f);
    return std::clamp((int)std::lround(i), 1, 100);
}
inline int HdFreq(float hz) { return (int)std::lround(std::log2(std::max(hz, 1.0f) / 10) * 32); }

inline void HdEncode(const HdGrip& g, uint8_t out[4]) {
    const int ah = HdAmpIndex(g.hi.amp), al = HdAmpIndex(g.lo.amp);
    if (!ah && !al) { out[0] = 0x00; out[1] = 0x01; out[2] = 0x40; out[3] = 0x40; return; }   // neutral
    const int fh = (std::clamp(HdFreq(g.hi.hz), 0x61, 0xDF) - 0x60) * 4, fl = std::clamp(HdFreq(g.lo.hz), 0x41, 0xBF) - 0x40;
    out[0] = (uint8_t)fh;
    out[1] = (uint8_t)(ah * 2 | (fh >> 8 & 1));
    out[2] = (uint8_t)(fl | (al & 1) << 7);
    out[3] = (uint8_t)(0x40 + al / 2);
}
