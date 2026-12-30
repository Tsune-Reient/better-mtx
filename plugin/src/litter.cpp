// Clods that stay on the ground (see litter.h). World units are inches.
//
// Each is a small lump of its own (15 triangles, one shape turned and dented differently for each), drawn as one batch with instancing. Its light is
// multiplied onto the picture as the ruts' is, so it has the ground's own colour, in the sun and in the shade; where it fell on other ground than it was
// torn from, the difference between the two is multiplied in as well.
#include "litter.h"

#include <windows.h>
#include <d3d9.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <unordered_map>
#include <vector>

#include "gpu_prof.h"
#include "log.h"
#include "photo_mode.h"
#include "rider_mask.h"
#include "ruts.h"
#include "test.h"
#include "water.h"
#include "shaders/photo_shaders.h"

namespace {

struct Lump { float x, y, z, size, h; uint32_t tint; };   // y: the level's ground, h: the rut or heap there; tint 128 = as the ground under it, its alpha a random number
struct Cell { int x, z; std::vector<Lump> v; };
constexpr float kCell = 160;
constexpr int kFull = 170;             // the most in a cell: one every 12 inches
constexpr int kMost = 60000;           // ... and in all
constexpr int kDraw = 7000;            // ... and in a picture, the nearest cells first
constexpr float kSeen = 650;           // seen to this many times its size away: about two pixels
constexpr float kFar = 2600;

std::vector<std::unique_ptr<Cell>> g_cells;
std::unordered_map<uint64_t, int> g_at;
int g_n = 0;
uint32_t g_seed = 0x1D872B41;
float Rnd() { g_seed ^= g_seed << 13; g_seed ^= g_seed >> 17; g_seed ^= g_seed << 5; return (g_seed & 0xFFFFFF) / 16777216.0f; }
float Rnd(float a, float b) { return a + (b - a) * Rnd(); }
uint64_t Key(int x, int z) { return (uint64_t)(uint32_t)x << 32 | (uint32_t)z; }
int Of(float v) { return (int)std::floor(v / kCell); }

void Put(const float at[3], float size, const float dug[3], float chance) {
    const uint64_t key = Key(Of(at[0]), Of(at[2]));
    const auto have = g_at.find(key);
    const int n = have == g_at.end() ? 0 : (int)g_cells[have->second]->v.size();
    const bool full = n >= kFull || g_n >= kMost;
    // fewer and fewer stay the more there are, larger ones rather than crumbs: it builds up over the laps
    if (g_test.on && g_test.laps > 1) chance *= g_test.laps;
    if (Rnd() > (full ? 0.02f : chance * (1.0f - 0.85f * n / kFull)) * std::clamp(size / 2.6f, 0.3f, 1.6f)) return;
    float y, own[3], top;
    if (!RutsFloor(at, y, own) || (WaterAt(at[0], at[2], top) && y < top + 1)) return;
    const float light = Rnd(0.86f, 1.12f);
    uint32_t tint = (uint32_t)(Rnd() * 255) << 24;
    // On soil a clod is as the soil round it: the level tints its textures, so that two soils' textures say nothing about their difference (such clods came
    // out blue). On grass and paving it is earth.
    static const float kEarth[3] = {1.05f, 1.0f, 0.93f};
    const float hi = std::max({own[0], own[1], own[2]}), lo = std::min({own[0], own[1], own[2]});
    const bool earth = own[0] >= own[1] && own[1] > own[2] && hi - lo > 0.12f * hi, green = own[1] > own[0];
    for (int i = 0; i < 3; ++i) {
        const float other = std::clamp(std::max(dug[i], 8.0f) / std::max(own[i], 8.0f), 0.55f, 1.7f);
        tint |= (uint32_t)std::lround(128 * (earth && !green ? kEarth[i] : std::min(other, dug[i] <= dug[0] ? 1.7f : 1.0f)) * light) << (16 - 8 * i);
    }
    const float on[3] = {at[0], y, at[2]};
    const Lump l{at[0], y, at[2], size * (Rnd() < 0.07f ? Rnd(1.5f, 1.9f) : 1.15f), -RutsDepth(on), tint};
    if (full) {   // a larger one for a small one, now and then
        if (!n) return;
        Cell& c = *g_cells[have->second];
        Lump* least = &c.v[(size_t)(Rnd() * n)];
        for (int i = 0; i < 3; ++i) if (Lump& q = c.v[(size_t)(Rnd() * n)]; q.size < least->size) least = &q;
        if (least->size < l.size) *least = l;
        return;
    }
    int k = have == g_at.end() ? -1 : have->second;
    if (k < 0) {
        k = (int)g_cells.size();
        g_cells.push_back(std::make_unique<Cell>(Cell{Of(at[0]), Of(at[2]), {}}));
        g_at[key] = k;
    }
    g_cells[k]->v.push_back(l);
    ++g_n;
}

// ---- picture ----
struct Inst { float x, y, z, size; uint32_t tint; float h; };
IDirect3DDevice9* g_dev = nullptr;
IDirect3DVertexBuffer9 *g_shape = nullptr, *g_inst = nullptr;
IDirect3DIndexBuffer9* g_ib = nullptr;
IDirect3DVertexDeclaration9* g_decl = nullptr;
IDirect3DVertexShader9* g_vs = nullptr;
IDirect3DPixelShader9* g_ps = nullptr;
bool g_fail = false;
constexpr int kPoints = 11, kTris = 15;

bool Make(IDirect3DDevice9* d) {
    if (g_fail) return false;
    if (g_dev == d) return true;
    LitterRelease();
    static const D3DVERTEXELEMENT9 k[] = {{0, 0, D3DDECLTYPE_FLOAT4, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_POSITION, 0}, {1, 0, D3DDECLTYPE_FLOAT4, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_TEXCOORD, 0},
        {1, 16, D3DDECLTYPE_D3DCOLOR, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_COLOR, 0}, {1, 20, D3DDECLTYPE_FLOAT1, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_TEXCOORD, 1}, D3DDECL_END()};
    float (*v)[4] = nullptr;
    uint16_t* ix = nullptr;
    const bool ok = SUCCEEDED(d->CreateVertexBuffer(kPoints * 16, D3DUSAGE_DYNAMIC | D3DUSAGE_WRITEONLY, 0, D3DPOOL_DEFAULT, &g_shape, nullptr)) &&
        SUCCEEDED(d->CreateVertexBuffer(kDraw * sizeof(Inst), D3DUSAGE_DYNAMIC | D3DUSAGE_WRITEONLY, 0, D3DPOOL_DEFAULT, &g_inst, nullptr)) &&
        SUCCEEDED(d->CreateIndexBuffer(kTris * 6, D3DUSAGE_DYNAMIC | D3DUSAGE_WRITEONLY, D3DFMT_INDEX16, D3DPOOL_DEFAULT, &g_ib, nullptr)) && SUCCEEDED(d->CreateVertexDeclaration(k, &g_decl)) &&
        SUCCEEDED(d->CreateVertexShader(kVsLitter, &g_vs)) && SUCCEEDED(d->CreatePixelShader(kPsLitter, &g_ps)) &&
        SUCCEEDED(g_shape->Lock(0, 0, (void**)&v, D3DLOCK_DISCARD));
    if (!ok || FAILED(g_ib->Lock(0, 0, (void**)&ix, D3DLOCK_DISCARD))) {
        if (v) g_shape->Unlock();
        LitterRelease();
        g_fail = true;
        Log("clods on the ground: not on this graphics card");
        return false;
    }
    // a top, a ring round its middle, a wider one in the ground (w: how far round, for its dents)
    v[0][0] = 0.12f; v[0][1] = 0.86f; v[0][2] = -0.08f; v[0][3] = 0;
    for (int r = 0; r < 2; ++r) for (int i = 0; i < 5; ++i) {
        const float a = (i + r * 0.5f) * 1.2566f, w = r ? 1.10f : 0.88f;
        float* p = v[1 + r * 5 + i];
        p[0] = std::cos(a) * w; p[1] = r ? -0.35f : 0.50f; p[2] = std::sin(a) * w; p[3] = 1.0f + i * 1.9f + r * 0.7f;
    }
    for (int i = 0; i < 5; ++i) {
        const int j = (i + 1) % 5;
        const uint16_t a = (uint16_t)(1 + i), b = (uint16_t)(1 + j), c = (uint16_t)(6 + i), e = (uint16_t)(6 + j), t[9] = {0, a, b, a, c, b, b, c, e};
        std::copy(t, t + 9, ix + i * 9);
    }
    g_shape->Unlock();
    g_ib->Unlock();
    g_dev = d;
    return true;
}
}  // namespace

void LitterLand(const float at[3], float size, const float dug[3]) {
    if (RutsOn()) Put(at, size, dug, 0.35f);
}

void LitterSpray(const float at[3], const float back[3], float speed, float work, float dt, const float dug[3]) {
    const float due = 300.0f * std::min(work, 1.0f) * std::min(speed / 14.0f, 1.0f) * dt;
    int n = (int)due + (Rnd() < due - std::floor(due));
    for (; n > 0; --n) {
        const float b = Rnd(10, 190), s = Rnd(-1, 1), out = s * std::fabs(s) * 85, f = Rnd();
        const float p[3] = {at[0] + back[0] * b + back[2] * out, at[1], at[2] + back[2] * b - back[0] * out};
        Put(p, 1.3f + 3.4f * f * f, dug, 0.35f);
    }
}

void LitterCrush(const float a[3], const float b[3]) {
    if (!g_n) return;
    constexpr float kTyre = 2.8f;
    const float dx = b[0] - a[0], dz = b[2] - a[2], l2 = std::max(dx * dx + dz * dz, 1e-4f);
    for (int x = Of(std::min(a[0], b[0]) - kTyre); x <= Of(std::max(a[0], b[0]) + kTyre); ++x) for (int z = Of(std::min(a[2], b[2]) - kTyre); z <= Of(std::max(a[2], b[2]) + kTyre); ++z) {
        const auto k = g_at.find(Key(x, z));
        if (k == g_at.end()) continue;
        std::vector<Lump>& v = g_cells[k->second]->v;
        for (size_t i = 0; i < v.size();) {
            Lump& q = v[i];
            const float px = q.x - a[0], pz = q.z - a[2], t = std::clamp((px * dx + pz * dz) / l2, 0.0f, 1.0f), ex = px - dx * t, ez = pz - dz * t;
            if (ex * ex + ez * ez > kTyre * kTyre || std::fabs(q.y - b[1]) > 40) { ++i; continue; }
            q = v.back(); v.pop_back(); --g_n;
        }
    }
}

void LitterClear() { g_cells.clear(); g_at.clear(); g_n = 0; }

void LitterDraw(IDirect3DDevice9* d, const CamView& cv, const float (&vp)[4][4], const float (&sun)[4], float flat, float zoom) {
    if (!g_n || TestOff(kOffClodsLaid) || !Make(d)) return;
    LARGE_INTEGER t0{}, t1, f;
    if (g_test.on) QueryPerformanceCounter(&t0);
    struct S { float d2; Cell* c; };
    static std::vector<S> seen;
    seen.clear();
    const float k = 1.0f / std::sqrt(1 + cv.tanX * cv.tanX);
    for (const auto& c : g_cells) {
        if (c->v.empty()) continue;
        const float dx = (c->x + 0.5f) * kCell - cv.pos[0], dz = (c->z + 0.5f) * kCell - cv.pos[2], dy = c->v[0].y - cv.pos[1], d2 = dx * dx + dy * dy + dz * dz;
        if (d2 > kFar * kFar * zoom * zoom) continue;
        const float z = dx * cv.fwd[0] + dy * cv.fwd[1] + dz * cv.fwd[2], x = dx * cv.right[0] + dy * cv.right[1] + dz * cv.right[2];
        if (z < -180 || (std::fabs(x) - z * cv.tanX) * k > 180) continue;
        seen.push_back({d2, c.get()});
    }
    if (seen.empty()) return;
    std::sort(seen.begin(), seen.end(), [](const S& a, const S& b) { return a.d2 < b.d2; });
    Inst* p = nullptr;
    if (FAILED(g_inst->Lock(0, 0, (void**)&p, D3DLOCK_DISCARD))) return;
    int n = 0, looked = 0;
    static unsigned turn = 0;
    ++turn;
    for (const S& s : seen) {
        const float near_ = std::max(std::sqrt(s.d2) - 130, 0.0f) / (kSeen * zoom);
        size_t i = 0;
        for (Lump& q : s.c->v) {
            // the ruts under them get deeper: looked at again now and then, the near ones only
            if (s.d2 < 900 * 900 && (i + turn) % 24 == 0 && looked < 60) { const float on[3] = {q.x, q.y, q.z}; q.h = -RutsDepth(on); ++looked; }
            ++i;
            if (q.size <= near_) continue;
            if (n >= kDraw) break;
            p[n++] = {q.x, q.y, q.z, q.size, q.tint, q.h};
        }
        if (n >= kDraw) break;
    }
    g_inst->Unlock();
    if (!n) return;
    d->SetRenderState(D3DRS_STENCILENABLE, FALSE);
    d->SetRenderState(D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
    d->SetRenderState(D3DRS_ZWRITEENABLE, TRUE);
    d->SetRenderState(D3DRS_DEPTHBIAS, 0);
    d->SetRenderState(D3DRS_CULLMODE, D3DCULL_CCW);
    d->SetVertexDeclaration(g_decl);
    d->SetStreamSource(0, g_shape, 0, 16);
    d->SetStreamSource(1, g_inst, 0, sizeof(Inst));
    d->SetStreamSourceFreq(0, D3DSTREAMSOURCE_INDEXEDDATA | (UINT)n);
    d->SetStreamSourceFreq(1, D3DSTREAMSOURCE_INSTANCEDATA | 1u);
    d->SetIndices(g_ib);
    d->SetVertexShader(g_vs);
    d->SetPixelShader(g_ps);
    const float cam[4] = {cv.pos[0], cv.pos[1], cv.pos[2], 1 / (kSeen * zoom)}, how[4] = {flat, 1 / (350.0f * zoom), 0, 0};
    d->SetVertexShaderConstantF(0, &vp[0][0], 4);
    d->SetVertexShaderConstantF(4, how, 1);
    d->SetVertexShaderConstantF(5, cam, 1);
    d->SetVertexShaderConstantF(6, sun, 1);
    RiderMaskDraw draw = nullptr;
    if (RiderMaskOwn(d, draw) && draw) draw(d, D3DPT_TRIANGLELIST, 0, 0, kPoints, 0, kTris);
    else d->DrawIndexedPrimitive(D3DPT_TRIANGLELIST, 0, 0, kPoints, 0, kTris);
    d->SetStreamSourceFreq(0, 1);
    d->SetStreamSourceFreq(1, 1);
    d->SetStreamSource(1, nullptr, 0, 0);
    ProfMark(d, "clods on the ground");
    if (g_test.on) {
        static double ms = 0; static int frames = 0; static DWORD at = GetTickCount();
        QueryPerformanceCounter(&t1); QueryPerformanceFrequency(&f);
        ms += (t1.QuadPart - t0.QuadPart) * 1000.0 / f.QuadPart; ++frames;
        if (GetTickCount() - at > 5000) { at = GetTickCount(); Log("clods test: %d on the ground in %d squares, %d in this picture, %.3f ms of the processor's a frame", g_n, (int)g_cells.size(), n, ms / frames); ms = 0; frames = 0; }
    }
}

void LitterRelease() {
    for (IUnknown* p : {(IUnknown*)g_shape, (IUnknown*)g_inst, (IUnknown*)g_ib, (IUnknown*)g_decl, (IUnknown*)g_vs, (IUnknown*)g_ps}) if (p) p->Release();
    g_shape = g_inst = nullptr; g_ib = nullptr; g_decl = nullptr; g_vs = nullptr; g_ps = nullptr; g_dev = nullptr;
}
