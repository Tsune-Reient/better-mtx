// Sun Rays (see sun.h).
//  * Where: the game's light for riders and bikes points to the sun sideways, but not always up: at Los Angeles the painted sun
//    stands much lower, at Travis Compound 34 degrees aside. So the picture is looked at in 27 x 17 directions round the light
//    (a tiny target, read 3 frames later), only where there is sky (depth 1), and the bright spot is the sun; if most of the
//    sky was seen without one, the light's own direction.
//  * Not at night or in a hall: no sky seen there yet, or a dark one, no sun.
#include "sun.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "config.h"
#include "lighting.h"
#include "log.h"
#include "looks.h"
#include "photo_fx.h"
#include "photo_mode.h"
#include "ride_blur.h"
#include "test.h"

namespace {

constexpr int kAz = 27, kEl = 17;      // 52 degrees to both sides of the light, 2 to 66 up
constexpr float kStep = 4;
constexpr float kDeg = 3.14159265f / 180.0f;
float g_light[3] = {};                 // the light these belong to
float g_lum[kEl][kAz];                 // brightness seen there, -1 = not yet
int g_seen = 0;
float g_dir[3] = {0, 1, 0}, g_want[3] = {0, 1, 0};
float g_day = 0;                       // 0 night / hall / unknown .. 1
bool g_dayWant = false, g_painted = false;
bool g_fixed = false;                  // known for good: from the list below, or seen well enough
int g_agreed = 0;
float g_shade = 0;
DWORD g_since = 0;                     // on this track since
float g_vis = 0;                       // how much of the sun is visible now, smoothed

IDirect3DDevice9* g_dev = nullptr;
IDirect3DQuery9* g_q = nullptr;
bool g_qPending = false, g_qFail = false;
float g_qArea = 1;
IDirect3DTexture9* g_tex = nullptr;
bool g_texFail = false;

float Dt() {
    static LARGE_INTEGER f{}, was{};
    if (!f.QuadPart) QueryPerformanceFrequency(&f);
    LARGE_INTEGER n;
    QueryPerformanceCounter(&n);
    const float dt = (float)((double)(n.QuadPart - was.QuadPart) / f.QuadPart);
    was = n;
    return std::clamp(dt, 0.0f, 0.1f);
}
// the glow and the flares: nearly free, so the 60 fps guard leaves them (user 2026-12-27: "make the sun persistent")
bool Glow() { return !TestOff(kOffRays) && (g_test.on && g_test.sun >= 0 ? g_test.sun > 0 : g_cfg.sunRays); }
bool On() {
    if (TestOff(kOffRays)) return false;
    if (g_test.on && g_test.sunAB) return (GetTickCount() / 2000) % 2 != 0 && LightingOn();
    if (g_test.on && g_test.sun >= 0) return g_test.sun > 0 && LightingOn();
    return g_cfg.sunRays && LightingOn();   // (no longer the guard's: a tenth of a millisecond; user 2026-12-28: "lets make it persistent too")
}
void Direction(int e, int a, float out[3]) {   // grid place -> world direction
    const float az = std::atan2(g_light[0], g_light[2]) + (a - kAz / 2) * kStep * kDeg, el = (2.0f + e * kStep) * kDeg;
    out[0] = std::sin(az) * std::cos(el); out[1] = std::sin(el); out[2] = std::cos(az) * std::cos(el);
}
bool Project(const CamView& cv, float aspect, const float w[3], float uv[2]) {
    const float x = w[0] * cv.right[0] + w[1] * cv.right[1] + w[2] * cv.right[2], y = w[0] * cv.up[0] + w[1] * cv.up[1] + w[2] * cv.up[2],
                z = w[0] * cv.fwd[0] + w[1] * cv.fwd[1] + w[2] * cv.fwd[2];
    if (z < 0.05f) return false;
    uv[0] = 0.5f + 0.5f * x / (z * cv.tanX);
    uv[1] = 0.5f - 0.5f * y * aspect / (z * cv.tanX);
    return true;
}
unsigned g_place = 0;   // counts the places: a look at the sky asked for in the one before says nothing here
bool Light(LevelLight& l) {
    if (!LightingLevel(l)) return false;
    // another level: another light, or another place with the same (from an arena to a track lit alike there was no sun: user 2026-12-28, "the sun sometimes
    // never appears at all")
    static const PlaceLook* was = nullptr;
    static uint32_t wasLevel = 0;   // (levels without a look of their own all have the same none)
    const PlaceLook* here = LookHere();
    const uint8_t* sk = *(const uint8_t* const*)0x6D2C28;
    const uint32_t level = sk ? *(const uint32_t*)(sk + 0x408) : 0;
    if (here != was || level != wasLevel || l.toSun[0] * g_light[0] + l.toSun[1] * g_light[1] + l.toSun[2] * g_light[2] < 0.999f) {
        was = here;
        wasLevel = level;
        ++g_place;
        for (int i = 0; i < 3; ++i) g_light[i] = g_dir[i] = g_want[i] = l.toSun[i];
        for (auto& r : g_lum) for (float& v : r) v = -1;
        g_seen = 0;
        g_dayWant = g_painted = g_fixed = false;
        g_day = g_shade = 0;
        g_agreed = 0;
        g_since = GetTickCount();
    }
    if (!g_fixed) if (const PlaceLook* p = here; p && (p->sunUp > 0 || p->arena > 0)) {   // measured once, for good (user 2026-12-27: "make the sun persistent so it wont disappear")
        g_fixed = true;
        g_painted = p->sunUp > 0;
        g_dayWant = g_painted && !p->overcast;
        if (g_painted) {
            const float a = p->sunAt * kDeg, u = p->sunUp * kDeg;
            g_want[0] = std::sin(a) * std::cos(u); g_want[1] = std::sin(u); g_want[2] = std::cos(a) * std::cos(u);
            std::copy(g_want, g_want + 3, g_dir);
            g_day = g_dayWant ? 1.0f : 0.0f;
        }
    }
    return l.toSun[1] > 0.02f;
}
void Colour(const LevelLight& l, float c[3]) {   // the light's own colour at full strength, a little warmer
    const float m = std::max({l.sun[0], l.sun[1], l.sun[2], 0.05f});
    static const float warm[3] = {1.0f, 0.92f, 0.76f};
    for (int i = 0; i < 3; ++i) c[i] = l.sun[i] / m * warm[i];
}
void Decide() {
    float top = 0, sum = 0, m = 0, over = 0;
    int n = 0, be = -1, ba = 0;
    for (int e = 0; e < kEl; ++e)
        for (int a = 0; a < kAz; ++a) {
            if (g_lum[e][a] < 0) continue;
            sum += g_lum[e][a]; ++n;
            // here and next to it against a ring 12 degrees away: the sun is a spot, a white cloud goes on
            float in = 0, ring = 0;
            int k = 0, r = 0;
            for (int y = std::max(e - 3, 0); y <= std::min(e + 3, kEl - 1); ++y)
                for (int x = std::max(a - 3, 0); x <= std::min(a + 3, kAz - 1); ++x) {
                    const int far_ = std::max(std::abs(y - e), std::abs(x - a));
                    if (g_lum[y][x] < 0 || far_ == 2) continue;
                    if (far_ < 2) { in += g_lum[y][x]; ++k; } else { ring += g_lum[y][x]; ++r; }
                }
            if (k < 4 || r < 6) continue;
            in /= k; ring /= r;
            const float score = in * 0.5f + g_lum[e][a] * 0.5f + (in - ring) * 1.2f;
            if (score > top) { top = score; m = in; over = in - ring; be = e; ba = a; }
        }
    if (n < 8) return;
    const float mean = sum / n;
    if (g_fixed) return;
    const bool painted = be >= 0 && m > 0.72f && over > 0.09f;
    if (painted) {
        const float was[3] = {g_want[0], g_want[1], g_want[2]};
        Direction(be, ba, g_want);
        g_agreed = was[0] * g_want[0] + was[1] * g_want[1] + was[2] * g_want[2] > 0.995f ? g_agreed + 1 : 0;
        if (g_agreed >= 5 && g_seen >= 150) g_fixed = true;   // (not from the first bright cloud: most of the sky near the light must have been in view)
          // the same place six times: that's it
    }
    else if (!g_painted) for (int i = 0; i < 3; ++i) g_want[i] = g_light[i];
    g_painted |= painted;
    // a sky without a sun, most of it seen or looked at for a while (in a stadium most of it is hidden for good): where the light comes from. Never a second
    // sun beside the painted one.
    g_dayWant = g_painted || (mean > 0.24f && (n > kEl * kAz * 6 / 10 || (n >= 30 && GetTickCount() - g_since > 12000)));
    static float told[3] = {};
    if (n >= 40 && std::fabs(told[0] - g_want[0]) + std::fabs(told[1] - g_want[1]) + std::fabs(told[2] - g_want[2]) > 0.05f) {
        std::copy(g_want, g_want + 3, told);
        Log("sun rays: sky seen in %d of %d directions, mean brightness %.2f, the spot %.2f, %.2f over what is round it: %s, %.0f degrees up, %.0f aside of the light%s", n, kEl * kAz,
            mean, m, over, g_painted ? "the painted sun" : "no painted sun yet", std::asin(std::clamp(g_want[1], -1.0f, 1.0f)) / kDeg,
            painted ? (ba - kAz / 2) * kStep : 0.0f, g_dayWant ? "" : " (not shown)");
    }
}

// 512 x 128: a glow, a star, a soft disc, a ring
IDirect3DTexture9* Texture(IDirect3DDevice9* d) {
    if (g_tex || g_texFail) return g_tex;
    if (FAILED(d->CreateTexture(512, 128, 1, 0, D3DFMT_X8R8G8B8, D3DPOOL_MANAGED, &g_tex, nullptr))) { g_tex = nullptr; g_texFail = true; return nullptr; }
    D3DLOCKED_RECT lr;
    if (FAILED(g_tex->LockRect(0, &lr, nullptr, 0))) { g_tex->Release(); g_tex = nullptr; g_texFail = true; return nullptr; }
    for (int y = 0; y < 128; ++y)
        for (int x = 0; x < 512; ++x) {
            const float u = (x % 128 - 63.5f) / 62.0f, v = (y - 63.5f) / 62.0f, r = std::sqrt(u * u + v * v), in = std::clamp(1.0f - r, 0.0f, 1.0f);
            // red, green and blue a little apart, as a lens does it (user 2026-12-26: "like it was shot on the lens")
            DWORD px = 0xFF000000;
            for (int ch = 0; ch < 3; ++ch) {
            static const float kDisc[3] = {0.95f, 1.0f, 1.07f}, kRing[3] = {0.89f, 0.83f, 0.77f}, kStar[3] = {0.88f, 1.0f, 1.16f};
            float a = 0;
            switch (x / 128) {
                case 0: a = 0.55f * in * in * in + 0.45f * std::exp(-r * r * 40.0f) * std::min(in * 4, 1.0f); break;
                case 1: {
                    const float th = std::atan2(v, u), w = std::pow(std::fabs(std::cos(th * 3.0f)), 40.0f) + 0.5f * std::pow(std::fabs(std::cos(th * 4.0f + 0.7f)), 60.0f);
                    const float is = std::clamp(1.0f - r * kStar[ch], 0.0f, 1.0f) * std::min(in * 6, 1.0f);
                    a = w * is * is * 0.8f;
                    break;
                }
                case 2: a = std::clamp((0.92f - r * kDisc[ch]) * 9.0f, 0.0f, 1.0f) * (0.50f + 0.50f * r * r) * std::min(in * 12, 1.0f); break;
                default: a = std::exp(-(r - kRing[ch]) * (r - kRing[ch]) * 330.0f) * std::min(in * 12, 1.0f); break;
            }
            px |= (DWORD)std::lround(std::clamp(a, 0.0f, 1.0f) * 255) << (16 - 8 * ch);
            }
            ((DWORD*)((uint8_t*)lr.pBits + y * lr.Pitch))[x] = px;
        }
    g_tex->UnlockRect(0);
    return g_tex;
}

}  // namespace

bool SunDirection(float out[3]) {
    std::copy(g_dir, g_dir + 3, out);
    return g_day > 0.3f;
}

bool SunShade(float out[3], float& k) {
    // a track not in the list: once its sun has been seen, or after a while by the light the game gives riders and bikes
    static DWORD at = 0;
    const DWORD now = GetTickCount();
    const float dt = std::min((now - at) / 1000.0f, 0.1f);
    at = now;
    k = 0;
    LevelLight l;
    if (!Light(l)) return false;
    if (!g_fixed && g_day > 0.3f && now - g_since > (g_seen >= 150 ? 20000u : 60000u)) { g_fixed = g_painted = true; std::copy(g_dir, g_dir + 3, g_want); }
    const bool on = g_fixed && g_painted && g_want[1] > 0.05f;
    g_shade = std::clamp(g_shade + (on ? dt : -dt), 0.0f, 1.0f);
    if (!on) return false;
    const PlaceLook* p = LookHere();
    k = g_shade * (p ? p->shade : 0.75f);
    // never lower than 24 degrees: a sun on the horizon would lay the whole track in shadow
    const float low = 0.407f, f = g_want[1] < low ? std::sqrt((1 - low * low) / std::max(1 - g_want[1] * g_want[1], 1e-4f)) : 1.0f;
    out[0] = g_want[0] * f; out[1] = std::max(g_want[1], low); out[2] = g_want[2] * f;
    return true;
}

SunView SunNow(const CamView& cv, float aspect) {
    SunView s;
    LevelLight l;
    if (!On() || g_day < 0.02f || !Light(l) || !Project(cv, aspect, g_dir, s.uv)) return s;
    // out of the picture its rays still reach in, until it is a third of a picture away
    const float ox = std::max({-s.uv[0], s.uv[0] - 1.0f, 0.0f}), oy = std::max({-s.uv[1], s.uv[1] - 1.0f, 0.0f});
    s.strength = g_day * std::clamp(1.0f - std::max(ox, oy) / 0.35f, 0.0f, 1.0f);
    Colour(l, s.colour);
    s.on = s.strength > 0.02f;
    return s;
}

void SunFrame(IDirect3DDevice9* d) {
    const float dt = Dt();
    LevelLight l;
    CamView cv;
    if (!d || !LightingOn() || !Light(l) || !CameraView(cv)) { g_vis = 0; return; }
    if (g_dev != d) { SunRelease(); g_dev = d; }
    // towards what the sky says
    const float k = 1.0f - std::exp(-dt * 3.0f);
    if (g_day < 0.05f) std::copy(g_want, g_want + 3, g_dir);   // not shown yet: no way to travel
    float len = 0;
    for (int i = 0; i < 3; ++i) { g_dir[i] += (g_want[i] - g_dir[i]) * k; len += g_dir[i] * g_dir[i]; }
    len = std::sqrt(std::max(len, 1e-6f));
    for (float& x : g_dir) x /= len;
    g_day += ((g_dayWant ? 1.0f : 0.0f) - g_day) * k;

    if (!Glow()) { g_vis = 0; return; }
    D3DVIEWPORT9 vp{};
    d->GetViewport(&vp);
    if (!vp.Height) return;
    const float W = (float)vp.Width, H = (float)vp.Height;
    float uv[2];
    const bool ahead = Project(cv, W / H, g_dir, uv);
    const float cx = vp.X + uv[0] * W, cy = vp.Y + uv[1] * H;
    if (g_qPending) {
        DWORD px = 0;
        const HRESULT hr = g_q->GetData(&px, sizeof px, 0);
        if (hr == S_OK) { g_qPending = false; const float want = std::clamp(px / g_qArea, 0.0f, 1.0f); g_vis += (want - g_vis) * std::min(dt * 9.0f, 1.0f); }
        else if (hr != S_FALSE) { g_qPending = false; }
    }
    const bool inPicture = ahead && uv[0] > -0.05f && uv[0] < 1.05f && uv[1] > -0.05f && uv[1] < 1.05f;
    if (!inPicture) g_vis *= std::exp(-dt * 12.0f);
    if (!g_q && !g_qFail && FAILED(d->CreateQuery(D3DQUERYTYPE_OCCLUSION, &g_q))) { g_q = nullptr; g_qFail = true; Log("sun rays: no occlusion queries, no lens flares"); }
    if (g_q && !g_qPending && inPicture && g_day > 0.02f) {
        const float r = H * 0.014f;
        g_qArea = 4 * r * r;
        g_q->Issue(D3DISSUE_BEGIN);
        PhotoFxSunCover(d, cx, cy, r);
        g_q->Issue(D3DISSUE_END);
        g_qPending = true;
    }
    if (g_test.on) {
        static DWORD at = 0;
        if (GetTickCount() - at > 3000) { at = GetTickCount(); Log("sun test: at uv %.2f %.2f, visible %.2f, day %.2f, sky seen %d", ahead ? uv[0] : -9, ahead ? uv[1] : -9, g_vis, g_day, g_seen); }
    }
    const float a = g_vis * g_day;
    IDirect3DTexture9* tex = a > 0.02f && inPicture ? Texture(d) : nullptr;
    if (!tex) return;
    float sun[3];
    Colour(l, sun);
    const float mx = vp.X + W * 0.5f, my = vp.Y + H * 0.5f;
    // how far along the line from the sun through the picture's middle, size (picture heights), brightness, tint, picture
    struct Part { float at, size, b, tint[3]; int cell; };
    static const Part kParts[] = {
        {0, 1.30f, 0.26f, {1, 0.9f, 0.7f}, 0}, {0, 0.24f, 0.24f, {1, 0.95f, 0.85f}, 0}, {0, 0.70f, 0.24f, {1, 0.95f, 0.85f}, 1},
        {0.42f, 0.045f, 0.11f, {1, 0.9f, 0.7f}, 2}, {0.66f, 0.10f, 0.065f, {0.75f, 1, 0.85f}, 2}, {0.86f, 0.03f, 0.13f, {1, 0.95f, 0.8f}, 2},
        {1.28f, 0.17f, 0.06f, {0.75f, 0.85f, 1}, 2},  {1.55f, 0.065f, 0.11f, {1, 0.8f, 0.65f}, 2}, {1.95f, 0.46f, 0.075f, {1, 1, 1}, 3}};
    FlareVertex v[std::size(kParts) * 6];
    int n = 0;
    for (const Part& p : kParts) {
        const float x = cx + (mx - cx) * p.at, y = cy + (my - cy) * p.at, h = p.size * H * 0.5f;
        DWORD c = 0xFF000000;
        for (int i = 0; i < 3; ++i) c |= (DWORD)std::clamp((int)std::lround(a * p.b * p.tint[i] * (0.35f + 0.65f * sun[i]) * 255), 0, 255) << (16 - 8 * i);
        const float u0 = p.cell * 0.25f;
        const FlareVertex q[4] = {{x - h, y - h, 0, 1, c, u0 + 0.002f, 0.004f}, {x + h, y - h, 0, 1, c, u0 + 0.248f, 0.004f},
                                  {x - h, y + h, 0, 1, c, u0 + 0.002f, 0.996f}, {x + h, y + h, 0, 1, c, u0 + 0.248f, 0.996f}};
        for (int i : {0, 1, 2, 2, 1, 3}) v[n++] = q[i];
    }
    PhotoFxFlareDraw(d, v, n / 3, tex);
}

void SunLook(IDirect3DDevice9* d) {
    static DWORD next = 0;
    static float uv[kEl * kAz][2];
    static uint32_t got[kEl * kAz];
    static unsigned forPlace = 0;   // the place they were asked in
    LevelLight l;
    if (!d || !LightingOn() || !Light(l) || (g_fixed && !g_test.on)) return;
    const int r = PhotoFxSunProbe(d, nullptr, kAz, kEl, got);   // one under way?
    if (r == 1) return;
    if (r == 2 && forPlace == g_place) {
        for (int i = 0; i < kEl * kAz; ++i) {
            if (uv[i][0] < 0 || (got[i] >> 24) < 128) continue;
            const float lum = (((got[i] >> 16) & 255) * 0.3f + ((got[i] >> 8) & 255) * 0.59f + (got[i] & 255) * 0.11f) / 255.0f;
            float& at = g_lum[i / kAz][i % kAz];
            if (at < 0) { at = lum; ++g_seen; } else at += (lum - at) * 0.3f;
        }
        Decide();
    }
    if (GetTickCount() < next) return;
    next = GetTickCount() + (g_seen < 150 ? 250 : 2000);
    CamView cv;
    D3DVIEWPORT9 vp{};
    d->GetViewport(&vp);
    if (!vp.Height || !CameraView(cv)) return;
    int in = 0;
    forPlace = g_place;
    for (int e = 0; e < kEl; ++e)
        for (int a = 0; a < kAz; ++a) {
            float w[3], *o = uv[e * kAz + a];
            Direction(e, a, w);
            if (!Project(cv, (float)vp.Width / vp.Height, w, o) || o[0] < 0.01f || o[0] > 0.99f || o[1] < 0.01f || o[1] > 0.99f) o[0] = o[1] = -1;
            else ++in;
        }
    if (in > 4) PhotoFxSunProbe(d, uv, kAz, kEl, got);
}

void SunRelease() {
    if (g_q) g_q->Release();
    if (g_tex) g_tex->Release();
    g_q = nullptr; g_tex = nullptr; g_dev = nullptr;
    g_qPending = false;
}
