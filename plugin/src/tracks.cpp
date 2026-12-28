// Wheel tracks (see tracks.h). World units are inches.
#include "tracks.h"
#include "ruts.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

namespace {

struct Mark { float p[3], side[3]; float along, deep, wide; bool joined; };   // joined: the track goes on from the mark before
struct Line {                                                                 // one wheel's last marks, a ring
    const void* rider = nullptr;
    int wheel = 0;
    std::vector<Mark> m;
    size_t cap = 0, next = 0;
    bool on = false;                                                          // its last mark can be joined
    unsigned used = 0;
    Mark tip;                                                                 // where it is this frame: the track reaches up to the wheel
};
constexpr int kLines = 10;
constexpr size_t kMine = 3000, kTheirs = 700;
constexpr float kFar = 6200;
Line g_line[kLines];
unsigned g_use = 0;
std::vector<TrackVertex> g_v;

const Mark& Nth(const Line& l, size_t back) { const size_t n = l.m.size(), k = l.next + n - 1 - back; return l.m[k >= n ? k - n : k]; }   // 0 = the newest
void Push(Line& l, const Mark& m) {
    if (l.m.size() < l.cap) { l.m.push_back(m); l.next = l.m.size() % l.cap; }
    else { l.m[l.next] = m; l.next = (l.next + 1) % l.cap; }
}

}  // namespace

void TrackWheel(const void* rider, int wheel, bool mine, const float at[3], const float side[3], bool down, float deep, float wide, float most) {
    Line* l = nullptr;
    for (Line& x : g_line) if (x.rider == rider && x.wheel == wheel && x.cap) l = &x;
    if (!l) {
        if (!down) return;
        l = std::min_element(g_line, g_line + kLines, [](const Line& a, const Line& b) { return a.used < b.used; });
        *l = {};
        l->rider = rider; l->wheel = wheel;
        l->cap = mine ? kMine : kTheirs;
        l->m.reserve(l->cap);
    }
    l->used = ++g_use;
    if (!down) { l->on = false; return; }
    if (l->on) {   // put somewhere else, not ridden there (a race's bikes on the start line: black scribbles under them)
        const float j[3] = {at[0] - l->tip.p[0], at[1] - l->tip.p[1], at[2] - l->tip.p[2]};
        if (j[0] * j[0] + j[1] * j[1] + j[2] * j[2] > most * most) l->on = false;
    }
    std::copy(at, at + 3, l->tip.p); std::copy(side, side + 3, l->tip.side);
    l->tip.deep = deep; l->tip.wide = wide;
    float along = 0, step = 0;
    if (!l->m.empty()) {
        const Mark& w = Nth(*l, 0);
        const float d[3] = {at[0] - w.p[0], at[1] - w.p[1], at[2] - w.p[2]};
        step = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
        if (step > 90) l->on = false;   // put back on the track
        if (l->on) {
            if (step < 8) return;
            // straight on: the last mark moves along instead of another one (up to 40 in apart)
            if (l->m.size() > 2 && w.joined) {
                const Mark& b = Nth(*l, 1);
                const float e[3] = {at[0] - b.p[0], at[1] - b.p[1], at[2] - b.p[2]}, len = std::sqrt(e[0] * e[0] + e[1] * e[1] + e[2] * e[2]);
                float off = 0;
                for (int i = 0; i < 3; ++i) { const float o = w.p[i] - (b.p[i] + e[i] * std::clamp((w.along - b.along) / std::max(len, 1.0f), 0.0f, 1.0f)); off += o * o; }
                if (len < 40 && off < 0.36f && std::fabs(w.deep - deep) < 0.25f && std::fabs(w.wide - wide) < 0.5f) {
                    Mark& m = l->m[(l->next + l->m.size() - 1) % l->m.size()];
                    std::copy(at, at + 3, m.p); std::copy(side, side + 3, m.side);
                    m.along = b.along + len; m.deep = deep; m.wide = wide;
                    return;
                }
            }
            along = w.along + step;
        }
    }
    Mark m;
    std::copy(at, at + 3, m.p); std::copy(side, side + 3, m.side);
    m.along = along; m.deep = deep; m.wide = wide; m.joined = l->on;
    Push(*l, m);
    l->on = true;
}

int TracksBuild(const CamView& cv, const TrackVertex*& out) {
    g_v.clear();
    const float shape = RutsOn() ? 0.55f : 1.0f;   // the groove itself is there then, this is the tread in it
    const float k = 1.25f / std::sqrt(1 + cv.tanX * cv.tanX);
    for (const Line& l : g_line) {
        const size_t n = l.m.size();
        for (size_t i = l.on && n ? (size_t)-1 : 0; (i == (size_t)-1 || i + 1 < n) && g_v.size() < 30000; ++i) {
            const bool last = i == (size_t)-1;
            Mark tip{};
            if (last) tip = l.tip;
            const Mark& b = last ? tip : Nth(l, i);
            if (!last && !b.joined) continue;
            const float q[3] = {b.p[0] - cv.pos[0], b.p[1] - cv.pos[1], b.p[2] - cv.pos[2]};
            const float z = q[0] * cv.fwd[0] + q[1] * cv.fwd[1] + q[2] * cv.fwd[2], x = q[0] * cv.right[0] + q[1] * cv.right[1] + q[2] * cv.right[2];
            if (z < -40 || z > kFar || std::fabs(x) * k > (z + 60) * cv.tanX * k + 60) continue;   // out of view, as most are after a while
            size_t skip = 1;
            if (!last) {   // far off, several stretches as one
                const size_t most = z > 3600 ? 5 : z > 1800 ? 3 : 1;
                while (skip < most && i + skip + 1 < n && Nth(l, i + skip).joined) ++skip;
            }
            const Mark& a = last ? Nth(l, 0) : Nth(l, i + skip);
            if (last) {   // from the last mark to the wheel
                const float t[3] = {tip.p[0] - a.p[0], tip.p[1] - a.p[1], tip.p[2] - a.p[2]}, len = std::sqrt(t[0] * t[0] + t[1] * t[1] + t[2] * t[2]);
                if (len < 0.5f || len > 90) continue;
                tip.along = a.along + len;
            }
            auto put = [&](const Mark& m, size_t back, float s) {
                TrackVertex v;
                // wider than the track: PS_Track finds each pixel's place on it from the ground really seen there, which can be beside
                // the ribbon where that stands higher or lower (user 2026-12-27: "it moves when i do move the camera")
                const float off = (m.p[0] - cv.pos[0]) * cv.fwd[0] + (m.p[1] - cv.pos[1]) * cv.fwd[1] + (m.p[2] - cv.pos[2]) * cv.fwd[2];
                const float w = std::max(m.wide * 1.9f * 0.5f, off * cv.tanX * 0.0034f), more = 1 + 14 / w, fresh = std::min(1.0f, (float)(l.cap - std::min(back, l.cap)) / (l.cap * 0.25f));   // the oldest quarter goes
                for (int j = 0; j < 3; ++j) { v.p[j] = m.p[j] + m.side[j] * w * s * more; v.s[j] = m.side[j]; }
                v.p[1] += 0.4f;
                v.a[0] = s * more; v.a[1] = m.along; v.a[2] = m.deep * shape; v.a[3] = w;
                v.s[3] = fresh;
                g_v.push_back(v);
            };
            const size_t at = last ? 0 : i;
            put(a, at + skip, -1); put(a, at + skip, 1); put(b, at, -1);
            put(b, at, -1); put(a, at + skip, 1); put(b, at, 1);
            if (!last) i += skip - 1;
        }
    }
    out = g_v.data();
    return (int)g_v.size();
}

// ---- white water
namespace {
constexpr float kWakeLife = 3.2f;
struct Foam { float p[3], side[3], born, along, k; bool joined; };
struct Wake { const void* rider = nullptr; Foam m[72]; int n = 0, next = 0; bool on = false; };
Wake g_wake[6];
std::vector<TrackVertex> g_w;
}  // namespace

void WakeWheel(const void* rider, const float at[3], const float side[3], bool in, float strength, float clock) {
    Wake* w = nullptr;
    for (Wake& x : g_wake) if (x.rider == rider) w = &x;
    if (!w) {
        if (!in) return;
        for (Wake& x : g_wake) if (!x.rider || (x.n && clock - x.m[(x.next + 71) % 72].born > kWakeLife)) { w = &x; break; }
        if (!w) return;
        *w = {};
        w->rider = rider;
    }
    if (!in) { w->on = false; return; }
    Foam f;
    std::copy(at, at + 3, f.p); std::copy(side, side + 3, f.side);
    f.born = clock; f.k = strength; f.along = 0; f.joined = false;
    if (w->on && w->n) {
        const Foam& l = w->m[(w->next + 71) % 72];
        const float d = std::hypot(at[0] - l.p[0], at[2] - l.p[2]);
        if (d < 12) return;
        f.joined = d < 120;
        f.along = l.along + d;
    }
    w->m[w->next] = f;
    w->next = (w->next + 1) % 72;
    w->n = std::min(w->n + 1, 72);
    w->on = true;
}

int WakeBuild(const CamView& cv, float clock, const TrackVertex*& out) {
    g_w.clear();
    for (const Wake& l : g_wake)
        for (int i = 0; i + 1 < l.n; ++i) {
            const Foam &b = l.m[(l.next + 71 - i) % 72], &a = l.m[(l.next + 70 - i) % 72];
            if (!b.joined || clock < a.born || clock - b.born > kWakeLife) continue;
            const float q[3] = {b.p[0] - cv.pos[0], b.p[1] - cv.pos[1], b.p[2] - cv.pos[2]};
            if (q[0] * cv.fwd[0] + q[1] * cv.fwd[1] + q[2] * cv.fwd[2] < -60) continue;
            auto put = [&](const Foam& m, float s) {
                TrackVertex v;
                const float age = std::clamp((clock - m.born) / kWakeLife, 0.0f, 1.0f), w = (9 + 34 * std::sqrt(age)) * (0.6f + 0.4f * m.k);
                for (int j = 0; j < 3; ++j) { v.p[j] = m.p[j] + m.side[j] * w * s; v.s[j] = m.side[j]; }
                v.p[1] += 0.3f;
                v.a[0] = s; v.a[1] = m.along; v.a[2] = age; v.a[3] = w;
                v.s[3] = m.k;
                g_w.push_back(v);
            };
            put(a, -1); put(a, 1); put(b, -1);
            put(b, -1); put(a, 1); put(b, 1);
        }
    out = g_w.data();
    return (int)g_w.size();
}

void TracksClear() { for (Line& l : g_line) l = {}; for (Wake& w : g_wake) w = {}; g_v.clear(); g_w.clear(); }
