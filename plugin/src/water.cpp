// Water (see water.h).
//  * Which draws: the game draws every world mesh in 0x5B6040 (esi = the mesh, [+0x14] = its material, whose third word is the
//    material's checksum, [+0x18] stride). Its DrawIndexedPrimitive call at 0x5B6352 goes through a stub that notes the mesh.
//  * Which materials: read from all 29 tracks' scene files (2026-12-26): level surfaces with "water", "pond", "river" in their
//    names or a moving texture. Left out: waterfalls, spray, falling sand, and the lower of two sheets drawn over each other.
//  * Where: a mesh's triangles are read once from its buffers, for the wheels (WaterAt).
#include "water.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

#include "camera.h"
#include "log.h"
#include "photo_fx.h"
#include "photo_mode.h"
#include "test.h"

namespace {

constexpr uintptr_t kDraw = 0x5B6352;
const uint8_t* g_mesh = nullptr;       // the mesh being drawn
bool g_installed = false;

__declspec(naked) void DrawStub() {
    __asm {
        mov g_mesh, esi
        jmp dword ptr [ecx + 148h]
    }
}

bool IsWater(uint32_t material) {
    switch (material) {
        case 0xED1A84E4:                                                       // Rock Quarry
        case 0xF0314785: case 0xE5A92CB6: case 0x3A7ED8E6:                     // Everglades: the swamp, the far pond
        case 0xFA81ABBB: case 0x7E9A4322: case 0x5132C9FE: case 0x5132C9C2: case 0x2B3F9F3F:   // ... the alligators' pond
        case 0x138DCD9A: case 0x9074FDB8: case 0x1233F926:                     // Travis Compound
        case 0x3F87F21A: case 0x3F87F224:                                      // Boggstown (Bayou)
        case 0xD5A9AFC7: case 0xD2C46BDE:                                      // Paradise Valley (BuddsCreek)
        case 0xB156C415:                                                       // Australia
        case 0xB3AFE066: case 0x5AADB9B4:                                      // Woodbridge (Europe)
        case 0x6F0AA85D: case 0x58984742: case 0x5898474C:                     // Hawaii
        case 0xCC35160C:                                                       // San Francisco (Portland): the bay
            return true;
        default: return false;
    }
}

std::vector<WaterMesh> g_now;
D3DMATRIX g_view, g_proj;

struct Tri { float a[3], b[3], c[3]; };
struct Sheet { const void *vb, *ib; UINT verts; std::vector<Tri> tris; float lo[2], hi[2]; DWORD seen; };
std::vector<Sheet> g_sheets;

struct Wave { float x, z, age, strength; };
Wave g_waves[12];
int g_waveNext = 0;
float g_clock = 0;

void Learn(const WaterMesh& m) {
    const DWORD now = GetTickCount();
    for (Sheet& s : g_sheets) if (s.vb == m.vb && s.ib == m.ib && s.verts == m.verts) { s.seen = now; return; }
    if (g_sheets.size() > 160) g_sheets.clear();   // other tracks' by now
    Sheet s{m.vb, m.ib, m.verts, {}, {1e9f, 1e9f}, {-1e9f, -1e9f}, now};
    void *v = nullptr, *i = nullptr;
    if (SUCCEEDED(m.vb->Lock(m.offset, m.verts * m.stride, &v, D3DLOCK_READONLY)) && v) {
        if (SUCCEEDED(m.ib->Lock(m.start * 2, (m.prims + 2) * 2, &i, D3DLOCK_READONLY)) && i) {
            const uint16_t* ix = (const uint16_t*)i;
            auto at = [&](uint16_t k) { return (const float*)((const uint8_t*)v + k * m.stride); };
            for (UINT k = 0; k < m.prims; ++k) {   // a strip
                const uint16_t p = ix[k], q = ix[k + 1], r = ix[k + 2];
                if (p == q || q == r || p == r || p >= m.verts || q >= m.verts || r >= m.verts) continue;
                Tri t;
                std::memcpy(t.a, at(p), 12); std::memcpy(t.b, at(q), 12); std::memcpy(t.c, at(r), 12);
                for (const float* e : {t.a, t.b, t.c}) for (int c = 0; c < 2; ++c) { s.lo[c] = std::min(s.lo[c], e[c * 2]); s.hi[c] = std::max(s.hi[c], e[c * 2]); }
                s.tris.push_back(t);
            }
            m.ib->Unlock();
        }
        m.vb->Unlock();
    }
    static int told = 0;
    if (told < 12 || g_test.on) { ++told; Log("water: a surface of %d triangles, x %.0f..%.0f, z %.0f..%.0f, height %.0f, material %08X%s", (int)s.tris.size(), s.lo[0], s.hi[0], s.lo[1], s.hi[1], s.tris.empty() ? 0.0f : s.tris[0].a[1], m.material, s.tris.empty() ? " (couldn't be read: no splashes there)" : ""); }
    g_sheets.push_back(std::move(s));
}

}  // namespace

void InstallWater() {
    static const uint8_t kWas[6] = {0xFF, 0x91, 0x48, 0x01, 0x00, 0x00};   // call dword ptr [ecx + 0x148]
    if (std::memcmp((void*)kDraw, kWas, 6)) { Log("water: unexpected bytes, skipped"); return; }
    uint8_t b[6] = {0x90, 0xE8};   // the call returns to where it did (rider_mask.cpp looks at that)
    const int32_t rel = (int32_t)((uintptr_t)&DrawStub - (kDraw + 6));
    std::memcpy(b + 2, &rel, 4);
    DWORD old;
    VirtualProtect((void*)kDraw, 6, PAGE_EXECUTE_READWRITE, &old);
    std::memcpy((void*)kDraw, b, 6);
    VirtualProtect((void*)kDraw, 6, old, &old);
    FlushInstructionCache(GetCurrentProcess(), (void*)kDraw, 6);
    g_installed = true;
}

const unsigned char* WaterMeshDrawn() { return g_installed ? g_mesh : nullptr; }
void WaterWorldBegin() { g_now.clear(); }

bool WaterDraw(IDirect3DDevice9* d, UINT verts, UINT start, UINT prims) {
    if (!g_installed || !g_mesh) return false;
    const uint32_t* mat = *(const uint32_t* const*)(g_mesh + 0x14);
    if (!mat || !IsWater(mat[2])) return false;
    if (g_now.size() >= 96) return true;
    WaterMesh m{};
    m.verts = verts; m.start = start; m.prims = prims; m.material = mat[2];
    if (FAILED(d->GetStreamSource(0, &m.vb, &m.offset, &m.stride)) || !m.vb) return true;
    m.vb->Release();   // the level keeps both past this frame
    if (FAILED(d->GetIndices(&m.ib)) || !m.ib) return true;
    m.ib->Release();
    d->GetFVF(&m.fvf);
    if (!(m.fvf & D3DFVF_XYZ) || !m.stride) return true;
    if (g_now.empty()) { d->GetTransform(D3DTS_VIEW, &g_view); d->GetTransform(D3DTS_PROJECTION, &g_proj); }
    g_now.push_back(m);
    Learn(m);
    return true;
}

const WaterKind& WaterLooks(const WaterMesh& m) {
    static constexpr WaterKind kPool{{0.05f, 0.40f, 0.52f}, 60, 1}, kQuarry{{0.070f, 0.165f, 0.170f}, 13, 0}, kSwamp{{0.070f, 0.085f, 0.045f}, 14, 0}, kPond{{0.055f, 0.110f, 0.090f}, 15, 0},
        kSea{{0.020f, 0.150f, 0.210f}, 40, 0}, kBay{{0.045f, 0.105f, 0.140f}, 24, 0};
    switch (m.material) {
        case 0x138DCD9A: return kPool;                                          // Travis Compound: the pool and the hot tub at the house
        case 0xED1A84E4: return kQuarry;
        case 0xF0314785: case 0xE5A92CB6: case 0x3A7ED8E6: case 0xFA81ABBB: case 0x7E9A4322: case 0x5132C9FE: case 0x5132C9C2: case 0x2B3F9F3F:
        case 0x3F87F21A: case 0x3F87F224: return kSwamp;                        // Everglades, Boggstown
        case 0x6F0AA85D: case 0x58984742: case 0x5898474C: return kSea;         // Hawaii
        case 0xCC35160C: return kBay;
        default: return kPond;
    }
}

bool WaterMaterial(uint32_t material) { return IsWater(material); }
const std::vector<WaterMesh>& WaterNow(D3DMATRIX& view, D3DMATRIX& proj) { view = g_view; proj = g_proj; return g_now; }

int WaterRings(WaterRing out[12], float centre[2], float& reach) {
    int n = 0;
    float lo[2] = {1e9f, 1e9f}, hi[2] = {-1e9f, -1e9f};
    for (const Wave& w : g_waves) {
        const float s = w.strength * std::exp(-w.age * 1.5f);
        if (s < 0.02f) continue;
        const float r = 4 + w.age * 62;
        out[n++] = {w.x, w.z, r, s};
        lo[0] = std::min(lo[0], w.x - r - 24); lo[1] = std::min(lo[1], w.z - r - 24);
        hi[0] = std::max(hi[0], w.x + r + 24); hi[1] = std::max(hi[1], w.z + r + 24);
    }
    if (!n) return 0;
    for (int i = 0; i < 2; ++i) centre[i] = (lo[i] + hi[i]) * 0.5f;
    reach = std::hypot(hi[0] - lo[0], hi[1] - lo[1]) * 0.5f;
    for (int i = n; i < 12; ++i) out[i] = {centre[0], centre[1], 1, 0};
    return n;
}

float WaterClock() { return g_clock; }

void WaterFrame(float dt) {
    g_clock += dt;
    if (g_clock > 3600) g_clock -= 3600;
    for (Wave& w : g_waves) w.age += dt;
}

void WaterTouch(float x, float z, float strength) {
    const Wave& last = g_waves[(g_waveNext + 11) % 12];
    if (last.age < 1 && std::hypot(last.x - x, last.z - z) < 9 && strength < 1.2f) return;
    g_waves[g_waveNext] = {x, z, 0, strength};
    g_waveNext = (g_waveNext + 1) % 12;
}

bool WaterAt(float x, float z, float& y) {
    const DWORD now = GetTickCount();
    for (const Sheet& s : g_sheets) {
        if (now - s.seen > 1500 || x < s.lo[0] || x > s.hi[0] || z < s.lo[1] || z > s.hi[1]) continue;
        for (const Tri& t : s.tris) {
            const float d = (t.b[2] - t.c[2]) * (t.a[0] - t.c[0]) + (t.c[0] - t.b[0]) * (t.a[2] - t.c[2]);
            if (std::fabs(d) < 1e-3f) continue;
            const float u = ((t.b[2] - t.c[2]) * (x - t.c[0]) + (t.c[0] - t.b[0]) * (z - t.c[2])) / d,
                        v = ((t.c[2] - t.a[2]) * (x - t.c[0]) + (t.a[0] - t.c[0]) * (z - t.c[2])) / d, w = 1 - u - v;
            if (u < 0 || v < 0 || w < 0) continue;
            y = u * t.a[1] + v * t.b[1] + w * t.c[1];
            return true;
        }
    }
    return false;
}

namespace { struct { float rgb[2][3]; bool known[2]; } g_sky{}; }
void SkyForget() { g_sky = {}; }
void SkySeen(float low[3], float high[3], const float unknown[3]) {
    for (int i = 0; i < 3; ++i) {
        const float u = unknown[i] * 0.65f + 0.08f;
        high[i] = g_sky.known[1] ? g_sky.rgb[1][i] : u;
        low[i] = g_sky.known[0] ? g_sky.rgb[0][i] : g_sky.known[1] ? high[i] * 0.7f : u;
    }
}
void SkyLook(IDirect3DDevice9* d) {
    constexpr int W = 8, H = 4;
    static DWORD next = 0;
    static float uv[W * H][2];
    static uint32_t got[W * H];
    if (!d || PhotoActive()) return;
    const int r = PhotoFxSunProbe(d, nullptr, W, H, got, 2);
    if (r == 1) return;
    if (r == 2) {
        for (int k = 0; k < 2; ++k) {   // rows 0, 1: just above the horizon, whatever stands there; 2, 3: higher up, only the sky if there is any
            float m[2][3] = {};
            int n[2] = {};
            for (int i = W * 2 * k; i < W * 2 * (k + 1); ++i) {
                if (uv[i][0] < 0) continue;
                const int s = (got[i] >> 24) >= 128;
                for (int c = 0; c < 3; ++c) m[s][c] += ((got[i] >> (16 - 8 * c)) & 255) / 255.0f;
                ++n[s];
            }
            const bool sky = k == 1 && n[1] >= 2;
            const int all = sky ? n[1] : n[0] + n[1];
            if (all < 3) continue;
            for (int c = 0; c < 3; ++c) {
                const float now = (sky ? m[1][c] : m[0][c] + m[1][c]) / all;
                g_sky.rgb[k][c] += (now - g_sky.rgb[k][c]) * (g_sky.known[k] ? 0.12f : 1.0f);
            }
            g_sky.known[k] = true;
        }
        static DWORD told = 0;
        if (g_test.on && GetTickCount() - told > 5000) { told = GetTickCount(); Log("sky test: horizon %.2f %.2f %.2f, sky %.2f %.2f %.2f", g_sky.rgb[0][0], g_sky.rgb[0][1], g_sky.rgb[0][2], g_sky.rgb[1][0], g_sky.rgb[1][1], g_sky.rgb[1][2]); }
    }
    const DWORD now = GetTickCount();
    CamView cv;
    D3DVIEWPORT9 vp{};
    d->GetViewport(&vp);
    if (now < next || !vp.Height || !CameraView(cv)) return;
    next = now + 130;
    const float aspect = (float)vp.Width / vp.Height, fl = std::hypot(cv.fwd[0], cv.fwd[2]);
    if (fl < 0.3f) return;
    static const float kUp[H] = {0.05f, 0.13f, 0.30f, 0.45f};   // how high above level, for one ahead
    static unsigned turn = 0;
    ++turn;
    for (int i = 0; i < W * H; ++i) {
        const float side = ((i % W + 0.25f + 0.125f * (turn & 3)) / W * 2 - 1) * cv.tanX * 0.95f;
        const float q[3] = {cv.fwd[0] / fl + cv.right[0] * side, kUp[i / W], cv.fwd[2] / fl + cv.right[2] * side};
        const float* ax[3] = {cv.right, cv.up, cv.fwd};
        float v[3];
        for (int k = 0; k < 3; ++k) v[k] = q[0] * ax[k][0] + q[1] * ax[k][1] + q[2] * ax[k][2];
        uv[i][0] = uv[i][1] = -1;
        if (v[2] < 0.1f) continue;
        const float x = 0.5f + 0.5f * v[0] / (v[2] * cv.tanX), y = 0.5f - 0.5f * v[1] * aspect / (v[2] * cv.tanX);
        if (x > 0.01f && x < 0.99f && y > 0.01f && y < 0.99f) { uv[i][0] = x; uv[i][1] = y; }
    }
    PhotoFxSunProbe(d, uv, W, H, got, 2);
}

void WaterRelease() { g_now.clear(); g_sheets.clear(); }
