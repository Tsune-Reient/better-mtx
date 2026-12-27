// Rider mask for Speed Blur: the riders' and bikes' own pixels, exactly (user 2026-12-21: "the underside of the vehicle
// (lower half of wheels, boots) arent supposed to blur"). The depth-based ellipsoid with its ground cut can't tell a
// wheel's lower half from the ground beside it, so the riders' draws mark the stencil while the world is drawn into our
// readable depth (INTZ, 24-bit depth + 8-bit stencil), and the composite leaves stencil-marked pixels sharp.
// Which draws: a draw probe (test option drawprobe=N, below) showed the world drawn pre-transformed (world matrix
// identity, no normals: FVF 0x142 / 0x242) and the riders and bikes lit with normals (FVF 0x152 / 0x252 / 0x352) under a
// world matrix at the rider's position. So: an indexed draw with normals whose world translation is within 100 in of a
// rider (player 1 and the race's other riders). The game draws its world with the stencil off (st 0 in every draw);
// each marked draw gets its own stencil states, the game's put back after it.
// Particles (1.5.1; user 2026-12-22: "the dirt particles from the tail end of the wheel gets smeared"): dirt, dust and smoke
// don't write depth, so they were streaked along with the ground behind them. The game draws every particle system in 0x5A5F10
// (one indexed draw, returning to 0x5A6556); those draws go into a layer of their own, laid over the picture after the
// streaks (PhotoFxParticlesBegin). Marking them in the stencil instead kept the ground seen through them sharp too: a
// hard-edged patch behind the wheel.
#include "rider_mask.h"

#include <windows.h>
#include <d3d9.h>
#include <intrin.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <tuple>

#include "arms.h"
#include "camera.h"
#include "dirt.h"
#include "lighting.h"
#include "log.h"
#include "photo_fx.h"
#include "sun.h"
#include "surface.h"
#include "test.h"
#include "water.h"

namespace {

using DrawIdx_t = HRESULT(__stdcall*)(IDirect3DDevice9*, D3DPRIMITIVETYPE, INT, UINT, UINT, UINT, UINT);
DrawIdx_t g_realDrawIdx = nullptr;
void** g_vt = nullptr;
bool g_marking = false;    // this world pass marks the riders
int g_marked = 0;          // draws marked this frame
int g_playerDraws = 0;     // of them, the player's (rider and bike: within 60 in of rider 0)
bool g_ready = false;      // the last world pass marked the riders (for the composite)
float g_riders[8][3];
int g_riderN = 0;
// the stencil states a marked draw changes (in this order), put back after it
const D3DRENDERSTATETYPE kStates[] = {D3DRS_STENCILENABLE, D3DRS_STENCILFUNC, D3DRS_STENCILPASS, D3DRS_STENCILFAIL,
                                      D3DRS_STENCILZFAIL, D3DRS_STENCILREF, D3DRS_STENCILMASK, D3DRS_STENCILWRITEMASK,
                                      D3DRS_TWOSIDEDSTENCILMODE};
constexpr uintptr_t kParticleRet = 0x5A6556, kMeshRet = 0x5B6358;
int g_particleDraws = 0;               // this frame
// probe
int g_probe = 0;   // 0 waiting, 1 logging this frame's world, 2 done
int g_lines = 0;

// a draw whose origin is within r in of rider i
bool Near(const D3DMATRIX& w, int i, float r) {
    const float dx = w._41 - g_riders[i][0], dy = w._42 - g_riders[i][1], dz = w._43 - g_riders[i][2];
    return dx * dx + dy * dy + dz * dz < r * r;
}
bool NearRider(const D3DMATRIX& w) {
    for (int i = 0; i < g_riderN; ++i)
        if (Near(w, i, 100.0f)) return true;
    return false;
}

void Describe(IDirect3DDevice9* d, UINT nv, UINT prims, bool marked) {
    if (g_lines >= 3000) return;
    ++g_lines;
    IDirect3DVertexShader9* vs = nullptr;
    DWORD fvf = 0;
    IDirect3DVertexBuffer9* vb = nullptr;
    UINT off = 0, stride = 0;
    D3DMATRIX w{};
    d->GetVertexShader(&vs);
    d->GetFVF(&fvf);
    d->GetStreamSource(0, &vb, &off, &stride);
    d->GetTransform(D3DTS_WORLD, &w);
    Log("drawprobe: %u/%u vs %p fvf %lX stride %u world %.0f %.0f %.0f%s", nv, prims, (void*)vs, fvf, stride, w._41, w._42,
        w._43, marked ? " RIDER" : "");
    if (vs) vs->Release();
    if (vb) vb->Release();
}

// Background test (drawprobe=N): the other draw calls (81 DrawPrimitive, 83 DrawPrimitiveUP, 84 DrawIndexedPrimitiveUP) with
// the states that tell sprites (dust, smoke) from the world. Hooked only for the probe.
void* g_probeReal[3] = {};
void ProbeStates(IDirect3DDevice9* d, const char* what, UINT prims, UINT stride, const void* v, void* ret) {
    if (g_probe != 1 || g_lines >= 3000) return;
    ++g_lines;
    DWORD s[8] = {}, fvf = 0;
    const D3DRENDERSTATETYPE k[8] = {D3DRS_ALPHABLENDENABLE, D3DRS_SRCBLEND, D3DRS_DESTBLEND, D3DRS_BLENDOP, D3DRS_ZENABLE, D3DRS_ZWRITEENABLE, D3DRS_ALPHATESTENABLE, D3DRS_ALPHAREF};
    for (int i = 0; i < 8; ++i) d->GetRenderState(k[i], &s[i]);
    d->GetFVF(&fvf);
    IDirect3DBaseTexture9* t = nullptr;
    d->GetTexture(0, &t);
    if (t) t->Release();
    const float* f = (const float*)v;
    Log("drawprobe: %s %u prims from %p fvf %lX stride %u tex %p | blend %lu %lu/%lu op %lu z %lu write %lu atest %lu ref %lu | %.0f %.0f %.0f", what, prims, ret,
        fvf, stride, (void*)t, s[0], s[1], s[2], s[3], s[4], s[5], s[6], s[7], f ? f[0] : 0.0f, f ? f[1] : 0.0f, f ? f[2] : 0.0f);
}
HRESULT __stdcall ProbeDP(IDirect3DDevice9* d, D3DPRIMITIVETYPE t, UINT start, UINT n) {
    ProbeStates(d, "DP", n, 0, nullptr, _ReturnAddress());
    return ((HRESULT(__stdcall*)(IDirect3DDevice9*, D3DPRIMITIVETYPE, UINT, UINT))g_probeReal[0])(d, t, start, n);
}
HRESULT __stdcall ProbeDPUP(IDirect3DDevice9* d, D3DPRIMITIVETYPE t, UINT n, const void* v, UINT stride) {
    ProbeStates(d, "DPUP", n, stride, v, _ReturnAddress());
    return ((HRESULT(__stdcall*)(IDirect3DDevice9*, D3DPRIMITIVETYPE, UINT, const void*, UINT))g_probeReal[1])(d, t, n, v, stride);
}
HRESULT __stdcall ProbeDIPUP(IDirect3DDevice9* d, D3DPRIMITIVETYPE t, UINT mi, UINT nv, UINT n, const void* ix, D3DFORMAT fm, const void* v, UINT stride) {
    ProbeStates(d, "DIPUP", n, stride, v, _ReturnAddress());
    return ((HRESULT(__stdcall*)(IDirect3DDevice9*, D3DPRIMITIVETYPE, UINT, UINT, UINT, const void*, D3DFORMAT, const void*, UINT))g_probeReal[2])(d, t, mi, nv, n, ix, fm, v, stride);
}
void ProbeHook(IDirect3DDevice9* d) {
    if (g_probeReal[0]) return;
    void** vt = *(void***)d;
    const int at[3] = {81, 83, 84};
    void* fn[3] = {(void*)&ProbeDP, (void*)&ProbeDPUP, (void*)&ProbeDIPUP};
    for (int i = 0; i < 3; ++i) {
        DWORD old;
        if (!VirtualProtect(&vt[at[i]], sizeof(void*), PAGE_EXECUTE_READWRITE, &old)) return;
        g_probeReal[i] = vt[at[i]];
        vt[at[i]] = fn[i];
        VirtualProtect(&vt[at[i]], sizeof(void*), old, &old);
    }
}

// First person: the rider's own shoulders and collar right at the camera are cut away, his arms stay.
bool g_cut = false;
// And what of the player's own rider is above the eyes: at the start gate he leans forward and his back hung across the view, a big black
// shape with a race's black shirt (user 2026-12-27: "weird black outlines ... if I race around daytona").
// (His shirt and gloves: arms.cpp.)
bool CutNear(IDirect3DDevice9* d, bool own, int part) {
    const float kNear = part > kPartShirt ? g_test.on && g_test.cutNear > 0 ? g_test.cutNear : 3.0f : 9.0f, kLow = g_test.on && g_test.cutLow > -100 ? g_test.cutLow : part > kPartShirt ? -1.0f : 3.0f;   // inches; a raised elbow stays
    IDirect3DVertexShader9* vs = nullptr;
    D3DMATRIX v, p;
    d->GetVertexShader(&vs);
    if (vs) { vs->Release(); return false; }   // (the plane would mean something else then)
    if (FAILED(d->GetTransform(D3DTS_VIEW, &v)) || FAILED(d->GetTransform(D3DTS_PROJECTION, &p)) || std::fabs(p._34) < 0.5f) return false;
    const float s = p._34 < 0 ? -1.0f : 1.0f;   // which way is forward
    const float plane[4] = {v._13 * s, v._23 * s, v._33 * s, v._43 * s - kNear};   // how far in front of the camera
    const float low[4] = {-v._12, -v._22, -v._32, -v._42 - kLow};   // how far below the eyes
    if (own && FAILED(d->SetClipPlane(1, low))) own = false;
    return SUCCEEDED(d->SetClipPlane(0, plane)) && SUCCEEDED(d->SetRenderState(D3DRS_CLIPPLANEENABLE, own ? D3DCLIPPLANE0 | D3DCLIPPLANE1 : D3DCLIPPLANE0));
}

// background test: where the processor's time in the riders' draws goes (ms a frame, the slowest frames too)
enum { kTStates, kTShade, kTDraw, kTGloss, kTWorld, kTSorts };
int64_t g_tk[kTSorts] = {};
int g_tn = 0;
struct Tick {
    int k; int64_t t = 0;
    explicit Tick(int kind) : k(kind) { if (g_test.on) { LARGE_INTEGER n; QueryPerformanceCounter(&n); t = n.QuadPart; } }
    void To(int kind) { if (!g_test.on) return; LARGE_INTEGER n; QueryPerformanceCounter(&n); g_tk[k] += n.QuadPart - t; t = n.QuadPart; k = kind; }
    ~Tick() { To(k); }
};
void TickReport() {
    static double sum[kTSorts] = {}, most[kTSorts] = {}, worst = 0;
    static int frames = 0, draws = 0;
    static DWORD at = GetTickCount();
    LARGE_INTEGER f;
    QueryPerformanceFrequency(&f);
    double all = 0;
    for (int i = 0; i < kTSorts; ++i) { const double ms = g_tk[i] * 1000.0 / f.QuadPart; sum[i] += ms; all += ms; }
    if (all > worst) { worst = all; for (int i = 0; i < kTSorts; ++i) most[i] = g_tk[i] * 1000.0 / f.QuadPart; }
    draws += g_tn; ++frames;
    for (int64_t& x : g_tk) x = 0;
    g_tn = 0;
    if (GetTickCount() - at < 3000) return;
    at = GetTickCount();
    Log("draw test: a frame %d rider draws; states %.2f ms, light %.2f, their draws %.2f, shine %.2f, the world's draws %.2f | worst %.2f %.2f %.2f %.2f %.2f", draws / frames,
        sum[0] / frames, sum[1] / frames, sum[2] / frames, sum[3] / frames, sum[4] / frames, most[0], most[1], most[2], most[3], most[4]);
    int times = 0;
    const double sb = SbMs(times);
    Log("draw test: state blocks %.2f ms a frame, %.1f times", sb / frames, (double)times / frames);
    for (double& x : sum) x = 0;
    worst = 0; frames = draws = 0;
}

D3DMATRIX g_drawWorld;
// Is a draw of the bike a wheel (tyre, rim, spokes, disc)? Its points all lie near one of the two axles. Looked at once for each.
bool WheelDraw(IDirect3DDevice9* d, INT base, UINT minIdx, UINT nv, UINT start) {
    static struct { const void* ib; UINT nv, start; bool is; } seen[512] = {};
    static int n = 0;
    IDirect3DIndexBuffer9* ib = nullptr;
    if (FAILED(d->GetIndices(&ib)) || !ib) return false;
    ib->Release();
    for (int i = 0; i < n; ++i) if (seen[i].ib == ib && seen[i].nv == nv && seen[i].start == start) return seen[i].is;
    IDirect3DVertexBuffer9* vb = nullptr;
    UINT off = 0, stride = 0;
    float lo[3] = {1e9f, 1e9f, 1e9f}, hi[3] = {-1e9f, -1e9f, -1e9f};
    int in = 0, all = 0;
    if (SUCCEEDED(d->GetStreamSource(0, &vb, &off, &stride)) && vb && stride >= 12 && nv) {
        D3DVERTEXBUFFER_DESC desc{};
        vb->GetDesc(&desc);
        const size_t from = off + (size_t)(base + (INT)minIdx) * stride;
        void* p = nullptr;
        if (from + (size_t)nv * stride <= desc.Size && SUCCEEDED(vb->Lock((UINT)from, nv * stride, &p, D3DLOCK_READONLY | D3DLOCK_NOSYSLOCK | (desc.Usage & D3DUSAGE_DYNAMIC ? D3DLOCK_NOOVERWRITE : 0))) && p) {
            for (UINT i = 0; i < nv; i += std::max(nv / 80, 1u)) {
                const float* q = (const float*)((const uint8_t*)p + i * stride);
                for (int k = 0; k < 3; ++k) { lo[k] = std::min(lo[k], q[k]); hi[k] = std::max(hi[k], q[k]); }
                ++all;
                in += std::hypot(q[1] - 13, std::fabs(q[2]) - 27) < 17;
            }
            vb->Unlock();
        }
    }
    if (vb) vb->Release();
    const bool is = all && in * 100 >= all * 88;   // (a leaning wheel sticks out a little)
    if (g_test.on) Log("wheel test: ib %p start %u, %u points: %.0f..%.0f across, %.0f..%.0f up, %.0f..%.0f along, %d of %d near an axle", (void*)ib, start, nv, lo[0], hi[0], lo[1], hi[1], lo[2], hi[2], in, all);
    if (all) { seen[n % 512] = {ib, nv, start, is}; if (n < 511) ++n; }
    return is;
}
bool NearLight() {   // riders in the same light as the player: he himself and who is close to him
    const float dx = g_drawWorld._41 - g_riders[0][0], dy = g_drawWorld._42 - g_riders[0][1], dz = g_drawWorld._43 - g_riders[0][2];
    return dx * dx + dy * dy + dz * dz < 450.0f * 450.0f;
}

// The mark's stencil states and the place's light stay on from one rider draw to the next (up to 400 follow each other at a race's start: set
// and put back for each it was 0.8 ms a frame). Any other draw puts the game's back first.
const DWORD kMark[] = {TRUE, D3DCMP_ALWAYS, D3DSTENCILOP_REPLACE, D3DSTENCILOP_KEEP, D3DSTENCILOP_KEEP, 1, 0xFF, 0xFF, FALSE};
DWORD g_was[sizeof(kStates) / sizeof(kStates[0])];
bool g_held = false;
bool g_ownDraws = false;   // the arms' own draws (arms.cpp) keep it all
void DropMarks(IDirect3DDevice9* d) {
    LightingShadeEnd(d);
    if (!g_held) return;
    g_held = false;
    for (size_t i = 0; i < sizeof(kStates) / sizeof(kStates[0]); ++i) d->SetRenderState(kStates[i], g_was[i]);
}
bool HoldMarks(IDirect3DDevice9* d) {
    constexpr size_t n = sizeof(kStates) / sizeof(kStates[0]);
    DWORD now[n];
    if (g_held) {
        bool same = true;
        for (size_t i = 0; i < 6; ++i) { d->GetRenderState(kStates[i], &now[i]); same = same && now[i] == kMark[i]; }
        if (same) return true;
        for (size_t i = 0; i < n; ++i) { d->GetRenderState(kStates[i], &now[i]); if (now[i] != kMark[i]) g_was[i] = now[i]; }   // the game set some meanwhile
    } else {
        for (size_t i = 0; i < n; ++i) d->GetRenderState(kStates[i], &g_was[i]);
        static int told = 0;   // what the game had, the first few times it isn't the default
        if (told < 3 && (g_was[0] || g_was[1] != D3DCMP_ALWAYS)) {
            ++told;
            Log("rider mask: the game's stencil at a rider draw: on %lu, func %lu, pass %lu, fail %lu, zfail %lu, ref %lu, mask %lX, write %lX%s",
                g_was[0], g_was[1], g_was[2], g_was[3], g_was[4], g_was[5], g_was[6], g_was[7], g_was[0] ? " (in use: not marked)" : "");
        }
        if (g_was[0]) return false;
    }
    for (size_t i = 0; i < n; ++i) d->SetRenderState(kStates[i], kMark[i]);
    g_held = true;
    return true;
}
// the other ways to draw: only to put the game's states back
using DrawP_t = HRESULT(__stdcall*)(IDirect3DDevice9*, D3DPRIMITIVETYPE, UINT, UINT);
using DrawPUp_t = HRESULT(__stdcall*)(IDirect3DDevice9*, D3DPRIMITIVETYPE, UINT, const void*, UINT);
using DrawIUp_t = HRESULT(__stdcall*)(IDirect3DDevice9*, D3DPRIMITIVETYPE, UINT, UINT, UINT, const void*, D3DFORMAT, const void*, UINT);
DrawP_t g_realDrawP = nullptr;
DrawPUp_t g_realDrawPUp = nullptr;
DrawIUp_t g_realDrawIUp = nullptr;
HRESULT __stdcall DrawPHook(IDirect3DDevice9* d, D3DPRIMITIVETYPE t, UINT start, UINT prims) {
    if (g_marking) { DropMarks(d); SurfaceDrop(d); }
    return g_realDrawP(d, t, start, prims);
}
HRESULT __stdcall DrawPUpHook(IDirect3DDevice9* d, D3DPRIMITIVETYPE t, UINT prims, const void* v, UINT stride) {
    if (g_marking) { DropMarks(d); SurfaceDrop(d); }
    return g_realDrawPUp(d, t, prims, v, stride);
}
HRESULT __stdcall DrawIUpHook(IDirect3DDevice9* d, D3DPRIMITIVETYPE t, UINT minIdx, UINT nv, UINT prims, const void* i, D3DFORMAT f, const void* v, UINT stride) {
    if (g_marking && !g_ownDraws) { DropMarks(d); SurfaceDrop(d); }
    return g_realDrawIUp(d, t, minIdx, nv, prims, i, f, v, stride);
}

// The game's own dust is the same red-brown on every ground, a pink cloud on the quarry's pale stone (user 2026-12-26: "a lighter color that
// matches its floor"). Its brown sprites get most of the colour of the ground under the bike.
bool g_dustTinted = false;
DWORD g_dustWas[5];
constexpr struct { DWORD stage; D3DTEXTURESTAGESTATETYPE s; DWORD v; } kDustStage[] = {{1, D3DTSS_COLOROP, D3DTOP_BLENDFACTORALPHA}, {1, D3DTSS_COLORARG1, D3DTA_TFACTOR},
    {1, D3DTSS_COLORARG2, D3DTA_CURRENT}, {1, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1}, {1, D3DTSS_ALPHAARG1, D3DTA_CURRENT}};
DWORD g_dustFactor = 0;
// 1: a sprite's texture is brown, going by its smallest level; 0: it isn't; -1: can't tell
int BrownTexture(IDirect3DDevice9* d) {
    static struct { IDirect3DBaseTexture9* t; int is; } seen[24] = {};
    static int next = 0;
    IDirect3DBaseTexture9* b = nullptr;
    if (FAILED(d->GetTexture(0, &b)) || !b) return -1;
    b->Release();
    for (const auto& e : seen) if (e.t == b) return e.is;
    int is = -1;
    IDirect3DTexture9* t = nullptr;
    D3DSURFACE_DESC ds{};
    D3DLOCKED_RECT lr{};
    if (b->GetType() == D3DRTYPE_TEXTURE && SUCCEEDED(b->QueryInterface(IID_IDirect3DTexture9, (void**)&t)) && t) {
        const UINT l = t->GetLevelCount() - 1;
        if (SUCCEEDED(t->GetLevelDesc(l, &ds)) && ds.Pool != D3DPOOL_DEFAULT && SUCCEEDED(t->LockRect(l, &lr, nullptr, D3DLOCK_READONLY))) {
            float s[4] = {};   // colour by how much of it shows
            const bool dxt1 = ds.Format == D3DFMT_DXT1, dxt = dxt1 || ds.Format == D3DFMT_DXT3 || ds.Format == D3DFMT_DXT5;
            const auto add = [&](float r, float g, float bl, float a) { s[0] += r * a; s[1] += g * a; s[2] += bl * a; s[3] += a; };
            if (dxt)
                for (UINT y = 0; y < std::max(ds.Height / 4, 1u); ++y) for (UINT x = 0; x < std::max(ds.Width / 4, 1u); ++x) {
                    const uint8_t* p = (const uint8_t*)lr.pBits + y * lr.Pitch + x * (dxt1 ? 8 : 16) + (dxt1 ? 0 : 8);
                    for (int k = 0; k < 2; ++k) { const int c = p[k * 2] | p[k * 2 + 1] << 8; add((c >> 11) * 8.2f, (c >> 5 & 63) * 4.05f, (c & 31) * 8.2f, 1); }
                }
            else if (ds.Format == D3DFMT_A8R8G8B8 || ds.Format == D3DFMT_X8R8G8B8)
                for (UINT y = 0; y < ds.Height; ++y) for (UINT x = 0; x < ds.Width; ++x) {
                    const uint32_t c = ((const uint32_t*)((const uint8_t*)lr.pBits + y * lr.Pitch))[x];
                    add((float)(c >> 16 & 255), (float)(c >> 8 & 255), (float)(c & 255), ds.Format == D3DFMT_X8R8G8B8 ? 1 : (c >> 24) / 255.0f + 0.001f);
                }
            t->UnlockRect(l);
            if (s[3] > 0) { const float r = s[0] / s[3], g = s[1] / s[3], bl = s[2] / s[3]; is = r > 40 && r >= g && g + 4 >= bl && r - bl > r * 0.14f; }
            if (g_test.on) Log("dust test: texture %p, format %lX, %ux%u: %.0f %.0f %.0f, brown %d", (void*)b, (unsigned long)ds.Format, ds.Width, ds.Height, s[0] / std::max(s[3], 0.001f), s[1] / std::max(s[3], 0.001f), s[2] / std::max(s[3], 0.001f), is);
        }
        t->Release();
    }
    seen[next++ % 24] = {b, is};
    return is;
}
void DustTint(IDirect3DDevice9* d, INT base, UINT minIdx, DWORD fvf) {
    float g[3];
    DWORD op1 = 0, c = 0;
    float at3[3] = {};
    IDirect3DPixelShader9* ps = nullptr;
    if (!(fvf & D3DFVF_DIFFUSE) || (fvf & D3DFVF_POSITION_MASK) != D3DFVF_XYZ || !DirtGround(g)) return;
    d->GetPixelShader(&ps);
    if (ps) { ps->Release(); return; }
    d->GetTextureStageState(1, D3DTSS_COLOROP, &op1);
    if (op1 != D3DTOP_DISABLE) return;
    IDirect3DVertexBuffer9* vb = nullptr;
    UINT off = 0, stride = 0;
    bool got = false;
    if (SUCCEEDED(d->GetStreamSource(0, &vb, &off, &stride)) && vb && stride >= 16) {
        D3DVERTEXBUFFER_DESC desc{};
        vb->GetDesc(&desc);
        const UINT at = off + (UINT)(base + (INT)minIdx) * stride;
        void* p = nullptr;
        if (at + stride <= desc.Size && SUCCEEDED(vb->Lock(at, stride, &p, D3DLOCK_READONLY | D3DLOCK_NOSYSLOCK | (desc.Usage & D3DUSAGE_DYNAMIC ? D3DLOCK_NOOVERWRITE : 0))) && p) {
            std::memcpy(at3, p, 12);
            std::memcpy(&c, (const uint8_t*)p + 12 + (fvf & D3DFVF_NORMAL ? 12 : 0) + (fvf & D3DFVF_PSIZE ? 4 : 0), 4);
            vb->Unlock();
            got = true;
        }
    }
    if (vb) vb->Release();
    const int R = (c >> 16) & 255, G = (c >> 8) & 255, B = c & 255;
    static uint32_t told[12];
    static int tolds = 0;
    if (g_test.on && got && tolds < 12 && std::find(told, told + tolds, c & 0xF0F0F0) == told + tolds) {
        told[tolds++] = c & 0xF0F0F0;
        Log("dust test: a sprite of colour %d %d %d, alpha %lu (fvf %lX, %u bytes); ground %.0f %.0f %.0f", R, G, B, c >> 24, fvf, stride, g[0], g[1], g[2]);
    }
    if (!got) return;
    const bool brown = R >= G && G + 4 >= B && R - B >= 12 && R - B <= 130;   // not smoke, water or confetti
    const int tex = std::max({R, G, B}) - std::min({R, G, B}) <= 12 && R > 80 && R < 215 ? BrownTexture(d) : 0;
    bool plain = tex == 1;                                                                    // the brown is in its texture
    if (tex < 0 && std::abs(R - 127) < 4 && std::abs(G - 127) < 4 && std::abs(B - 127) < 4) {   // perhaps: only low down and near a bike
        D3DMATRIX w;
        if (FAILED(d->GetTransform(D3DTS_WORLD, &w))) return;
        float q[3];
        for (int k = 0; k < 3; ++k) q[k] = at3[0] * w.m[0][k] + at3[1] * w.m[1][k] + at3[2] * w.m[2][k] + w.m[3][k];
        plain = false;
        for (int i = 0; i < g_riderN && !plain; ++i) plain = std::hypot(q[0] - g_riders[i][0], q[2] - g_riders[i][2]) < 1500 && q[1] - g_riders[i][1] < 90;
    }
    if (g_test.on) {
        static DWORD at = 0;
        if (GetTickCount() - at > 400) {
            at = GetTickCount();
            D3DMATRIX w{};
            d->GetTransform(D3DTS_WORLD, &w);
            IDirect3DBaseTexture9* t = nullptr;
            d->GetTexture(0, &t);
            if (t) t->Release();
            Log("dust test: %d %d %d a %lu, brown %d plain %d, texture %p, at %.0f %.0f %.0f, world %.2f %.0f %.0f %.0f, rider %.0f %.0f %.0f, ground %.0f %.0f %.0f", R, G, B, c >> 24, brown, plain, (void*)t, at3[0], at3[1], at3[2],
                w._11, w._41, w._42, w._43, g_riders[0][0], g_riders[0][1], g_riders[0][2], g[0], g[1], g[2]);
        }
    }
    if (!brown && !plain) return;
    for (int i = 0; i < 5; ++i) d->GetTextureStageState(kDustStage[i].stage, kDustStage[i].s, &g_dustWas[i]);
    d->GetRenderState(D3DRS_TEXTUREFACTOR, &g_dustFactor);
    DWORD f = 200u << 24;
    for (int i = 0; i < 3; ++i) f |= (DWORD)std::clamp(g[i] * 1.06f + 3, 0.0f, 255.0f) << (16 - 8 * i);
    d->SetRenderState(D3DRS_TEXTUREFACTOR, f);
    for (const auto& e : kDustStage) d->SetTextureStageState(e.stage, e.s, e.v);
    g_dustTinted = true;
}
void DustUntint(IDirect3DDevice9* d) {
    if (!g_dustTinted) return;
    g_dustTinted = false;
    for (int i = 0; i < 5; ++i) d->SetTextureStageState(kDustStage[i].stage, kDustStage[i].s, g_dustWas[i]);
    d->SetRenderState(D3DRS_TEXTUREFACTOR, g_dustFactor);
}

HRESULT __stdcall DrawIdxHook(IDirect3DDevice9* d, D3DPRIMITIVETYPE t, INT base, UINT minIdx, UINT nv, UINT start, UINT prims) {
    if (!g_marking) return g_realDrawIdx(d, t, base, minIdx, nv, start, prims);
    DWORD fvf = 0;
    bool rider = false, own = false;
    if (SUCCEEDED(d->GetFVF(&fvf)) && (fvf & D3DFVF_NORMAL)) {
        D3DMATRIX w;
        if (SUCCEEDED(d->GetTransform(D3DTS_WORLD, &w))) {
            rider = NearRider(w);
            g_drawWorld = w;
            own = rider && g_cut && Near(w, 0, 40.0f);
            if (rider && Near(w, 0, 60.0f) && !g_playerDraws++) { LightingShadeEnd(d); LightingCapture(d, w); }   // (the game's own light)
        }
    }
    if (!rider) DropMarks(d);
    const bool mesh = (uintptr_t)_ReturnAddress() == kMeshRet;
    const bool wet = mesh && WaterDraw(d, nv, start, prims);
    if (!rider && !(mesh && !wet && SurfaceWorld(d, WaterMeshDrawn()))) SurfaceDrop(d);
    if (g_test.matProbeAt) SurfaceProbe(d, mesh ? WaterMeshDrawn() : nullptr, prims, mesh, rider);
    if (g_probe == 1) { Describe(d, nv, prims, rider); ProbeStates(d, "DIP", prims, 0, nullptr, _ReturnAddress()); }
    if (!rider && (uintptr_t)_ReturnAddress() == kParticleRet) {
        DWORD on = 0, src = 0, dst = 0, op = 0;
        d->GetRenderState(D3DRS_ALPHABLENDENABLE, &on);
        d->GetRenderState(D3DRS_SRCBLEND, &src);
        d->GetRenderState(D3DRS_DESTBLEND, &dst);
        d->GetRenderState(D3DRS_BLENDOP, &op);
        // plain see-through or additive sprites; any other blend stays in the world as before
        if (on && src == D3DBLEND_SRCALPHA && (dst == D3DBLEND_INVSRCALPHA || dst == D3DBLEND_ONE) && op == D3DBLENDOP_ADD &&
            PhotoFxParticlesBegin(d, dst == D3DBLEND_ONE)) {
            if (dst == D3DBLEND_INVSRCALPHA) DustTint(d, base, minIdx, fvf);
            const HRESULT hr = g_realDrawIdx(d, t, base, minIdx, nv, start, prims);
            DustUntint(d);
            PhotoFxParticlesEnd(d);
            ++g_particleDraws;
            return hr;
        }
    }
    Tick tick(rider ? kTStates : kTWorld);
    if (!rider) return g_realDrawIdx(d, t, base, minIdx, nv, start, prims);
    ++g_tn;
    // Every stencil state for this one draw, the game's put back after it (user 2026-12-21, a Supercross race: the
    // player's bike was gone. Setting them once at the world's start left them to the game, which can change them
    // during the world; the bike's draws then failed our stencil test). A draw that uses the stencil itself is left
    // alone.
    if (!HoldMarks(d)) { SurfaceDrop(d); return g_realDrawIdx(d, t, base, minIdx, nv, start, prims); }
    const int part = g_cut && own ? LightingPart(d) : 0;
    tick.To(kTShade);
    if (NearLight()) LightingShadeBegin(d); else LightingShadeEnd(d);
    SurfacePart sp;
    bool detail = SurfaceOn() && LightingRiderPart(d, g_drawWorld, Near(g_drawWorld, 0, 60.0f), sp);
    if (detail && sp.bike && sp.mud > 0 && WheelDraw(d, base, minIdx, nv, start)) {   // its mud turns with it: by the texture, the same all round
        std::memset(sp.space, 0, sizeof sp.space);
        sp.space[2][3] = 0.8f;
        sp.byTexture = 4.0f;
    }
    detail = detail && SurfaceRider(d, sp);   // bumps and shine in the draw itself
    if (!detail) SurfaceDrop(d);
    tick.To(kTDraw);
    if (part == kPartPads) { ++g_marked; return D3D_OK; }   // elbow pads: they sit on his real elbows, the arms are bent elsewhere
    if (part == kPartGloves) ArmsGloves(d, t, base, minIdx, nv, start, prims);
    if (part == kPartShirt) {
        g_ownDraws = true;
        const bool done = ArmsShirt(d, g_realDrawIdx, t, base, minIdx, nv, start, prims) == Arms::Done;
        g_ownDraws = false;
        if (done) { ++g_marked; return D3D_OK; }
    }
    const bool cut = g_cut && CutNear(d, own, part);
    const HRESULT hr = g_realDrawIdx(d, t, base, minIdx, nv, start, prims);
    ++g_marked;
    tick.To(kTGloss);
    if (!detail) LightingGloss(d, g_realDrawIdx, t, base, minIdx, nv, start, prims);   // Realistic Lighting: the shine
    if (cut) d->SetRenderState(D3DRS_CLIPPLANEENABLE, 0);
    return hr;
}

bool Hook(IDirect3DDevice9* d) {
    void** vt = *(void***)d;
    if (vt[82] == (void*)&DrawIdxHook) return g_vt == vt;
    DWORD old;
    for (const auto& [at, fn, real] : {std::tuple{81, (void*)&DrawPHook, (void**)&g_realDrawP}, std::tuple{83, (void*)&DrawPUpHook, (void**)&g_realDrawPUp}, std::tuple{84, (void*)&DrawIUpHook, (void**)&g_realDrawIUp}}) {
        if (vt[at] == fn) continue;
        if (!VirtualProtect(&vt[at], sizeof(void*), PAGE_EXECUTE_READWRITE, &old)) return false;
        *real = vt[at];
        vt[at] = fn;
        VirtualProtect(&vt[at], sizeof(void*), old, &old);
    }
    if (!VirtualProtect(&vt[82], sizeof(void*), PAGE_EXECUTE_READWRITE, &old)) return false;
    g_realDrawIdx = (DrawIdx_t)vt[82];
    vt[82] = (void*)&DrawIdxHook;
    VirtualProtect(&vt[82], sizeof(void*), old, &old);
    g_vt = vt;
    return true;
}

}  // namespace

void RiderMaskWorldBegin(IDirect3DDevice9* d) {
    g_marking = false;
    g_marked = 0;
    g_playerDraws = 0;
    g_particleDraws = 0;
    WaterWorldBegin();
    if (!d || !PhotoFxDepthBound()) return;   // the stencil is only ours (and read back) with our readable depth
    g_riderN = CameraRiderPositions(g_riders, 8);
    if (g_riderN <= 0 || !Hook(d)) return;
    g_marking = true;
    g_cut = CameraFirstPerson() && !(g_test.on && g_test.eyes);
    LightingWorldBegin(d);
    SurfaceWorldBegin(d);
    ArmsWorldBegin(g_cut);
    if (g_probe == 0 && g_test.on && g_test.drawProbeAt > 0 && (GetTickCount() - g_test.t0) / 1000 >= (DWORD)g_test.drawProbeAt) {
        g_probe = 1;
        ProbeHook(d);
        Log("drawprobe: world begins, rider %.0f %.0f %.0f, %d riders", g_riders[0][0], g_riders[0][1], g_riders[0][2], g_riderN);
    }
}

void RiderMaskWorldEnd(IDirect3DDevice9* d) {
    g_ready = false;
    if (!g_marking || !d) return;
    DropMarks(d);
    SurfaceWorldEnd(d);
    g_marking = false;
    g_ready = g_marked > 0;
    if (g_test.on) { TickReport(); SurfaceProbeEnd(); }
    ArmsWorldEnd(d);
    DirtFrame(d);   // Extra Dirt, while the world's depth is bound
    SunFrame(d);    // the sun's glow and lens flares
    static bool toldParticles = false;
    if (g_particleDraws && !toldParticles) { toldParticles = true; Log("speed blur: dirt and dust in a layer of their own (%d particle draws)", g_particleDraws); }
    if (g_probe == 1) {
        g_probe = 2;
        Log("drawprobe: world ends (%d draws logged, %d rider draws)", g_lines, g_marked);
    }
    // once, and again whenever the number of riders changes (a new race): how many draws the riders and the player
    // have (user 2026-12-21: the player's bike went missing in a race; a bike the game doesn't draw shows up here as
    // fewer player draws than the usual)
    static int loggedRiders = -1;
    if (g_ready && g_riderN != loggedRiders) {
        loggedRiders = g_riderN;
        Log("speed blur: riders kept sharp by their own pixels (%d draws, %d riders; the player's %d)", g_marked, g_riderN,
            g_playerDraws);
    }
}

bool RiderMaskReady() { return g_ready; }

