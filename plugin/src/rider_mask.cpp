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

#include <string>
#include <windows.h>
#include <d3d9.h>
#include <intrin.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <tuple>
#include <vector>
#include <cstdio>
#include <map>
#include <thread>

#include "arms.h"
#include "camera.h"
#include "config.h"
#include "dirt.h"
#include "lighting.h"
#include "log.h"
#include "looks.h"
#include "names.h"
#include "photo_fx.h"
#include "photo_mode.h"
#include "ride_blur.h"
#include "ruts.h"
#include "sun.h"
#include "surface.h"
#include "test.h"
#include "water.h"
#include "world_draw.h"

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
bool g_night = false;           // a floodlit place
int g_soft = 0, g_softs = 0;   // meshes with leaves drawn twice (SoftLeaves)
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
    g_softs += g_soft; g_soft = 0;
    for (int64_t& x : g_tk) x = 0;
    g_tn = 0;
    if (GetTickCount() - at < 3000) return;
    at = GetTickCount();
    Log("draw test: a frame %d rider draws; states %.2f ms, light %.2f, their draws %.2f, shine %.2f, the world's draws %.2f | worst %.2f %.2f %.2f %.2f %.2f", draws / frames,
        sum[0] / frames, sum[1] / frames, sum[2] / frames, sum[3] / frames, sum[4] / frames, most[0], most[1], most[2], most[3], most[4]);
    Log("draw test: %d meshes a frame with soft leaves", g_softs / frames);
    g_softs = 0;
    int times = 0;
    const double sb = SbMs(times);
    Log("draw test: state blocks %.2f ms a frame, %.1f times", sb / frames, (double)times / frames);
    for (double& x : sum) x = 0;
    worst = 0; frames = draws = 0;
}

D3DMATRIX g_drawWorld;
void WheelTell(IDirect3DDevice9* d, INT base, UINT minIdx, UINT nv) {   // background test wheels: where a few of a wheel's points are now, and their places in the texture
    static int told = 0;
    if ((GetTickCount() - g_test.t0) / 1000 < 26 || ++told > 160) return;
    IDirect3DVertexBuffer9* vb = nullptr;
    IDirect3DVertexShader9* vs = nullptr;
    UINT off = 0, stride = 0;
    DWORD fvf = 0, tt = 0;
    d->GetFVF(&fvf); d->GetVertexShader(&vs); d->GetTextureStageState(0, D3DTSS_TEXTURETRANSFORMFLAGS, &tt);
    if (FAILED(d->GetStreamSource(0, &vb, &off, &stride)) || !vb) return;
    D3DVERTEXBUFFER_DESC desc{};
    vb->GetDesc(&desc);
    void* p = nullptr;
    const UINT from = off + (UINT)(base + (INT)minIdx) * stride;
    if (SUCCEEDED(vb->Lock(from, nv * stride, &p, D3DLOCK_READONLY | D3DLOCK_NOSYSLOCK | (desc.Usage & D3DUSAGE_DYNAMIC ? D3DLOCK_NOOVERWRITE : 0))) && p) {
        std::string s;
        for (UINT i : {0u, nv / 3, nv / 2, nv - 1}) {
            const float *q = (const float*)((const uint8_t*)p + i * stride), *t = (const float*)((const uint8_t*)q + stride - 8);
            char b[120];
            sprintf_s(b, " | %.1f %.1f %.1f uv %.3f %.3f", q[0], q[1], q[2], t[0], t[1]);
            s += b;
        }
        vb->Unlock();
        Log("wheel now: vb %p %u points, stride %u fvf %lX vs %d transform %lu usage %lX%s", (void*)vb, nv, stride, fvf, vs != nullptr, tt, desc.Usage, s.c_str());
    }
    if (vs) vs->Release();
    vb->Release();
}
// Is a draw of the bike a wheel (tyre, rim, spokes, disc)? Its points all lie near one of the two axles, on both of them (or it is as
// high as a wheel). "No" isn't the last word: with the springs pressed in or the bike tilted a wheel isn't where it stands at rest, and the mud then stood
// still on it for the whole ride (user 2026-12-28: "the mud that clings on the wheel (the blob) doesnt spin with it"). Looked at again now and then.
int g_looks = 0;       // how many more may be looked at in this picture
unsigned g_look = 0;   // pictures
bool WheelDraw(IDirect3DDevice9* d, INT base, UINT minIdx, UINT nv, UINT start) {
    static struct { const void* ib; UINT nv, start; bool is, still; unsigned at; } seen[512] = {};
    static int n = 0;
    static const PlaceLook* place = nullptr;
    if (const PlaceLook* here = LookHere(); here != place) { place = here; n = 0; }   // another track: other bikes at the same addresses
    static unsigned last = 0;
    if (g_look - last > 200 || n >= 511) n = 0;   // (after a menu too, or full)
    last = g_look;
    int slot = -1;
    IDirect3DIndexBuffer9* ib = nullptr;
    if (FAILED(d->GetIndices(&ib)) || !ib) return false;
    ib->Release();
    for (int i = 0; i < n; ++i) if (seen[i].ib == ib && seen[i].nv == nv && seen[i].start == start) {
        if (g_test.on && g_test.wheels && seen[i].is && Near(g_drawWorld, 0, 60.0f)) WheelTell(d, base, minIdx, nv);
        if (seen[i].is || seen[i].still || g_looks <= 0 || g_look - seen[i].at < std::max(20u, (unsigned)n + 1)) return seen[i].is;
        --g_looks;
        slot = i;
        break;
    }
    IDirect3DVertexBuffer9* vb = nullptr;
    UINT off = 0, stride = 0;
    float lo[3] = {1e9f, 1e9f, 1e9f}, hi[3] = {-1e9f, -1e9f, -1e9f};
    bool still = false;   // not one the game moves point by point: looked at once only (reading it waits for the card: 9 ms a picture)
    int in = 0, all = 0;
    std::vector<std::pair<float, float>> pts;
    if (SUCCEEDED(d->GetStreamSource(0, &vb, &off, &stride)) && vb && stride >= 12 && nv) {
        D3DVERTEXBUFFER_DESC desc{};
        vb->GetDesc(&desc);
        still = !(desc.Usage & D3DUSAGE_DYNAMIC);
        const size_t from = off + (size_t)(base + (INT)minIdx) * stride;
        void* p = nullptr;
        if (from + (size_t)nv * stride <= desc.Size && SUCCEEDED(vb->Lock((UINT)from, nv * stride, &p, D3DLOCK_READONLY | D3DLOCK_NOSYSLOCK | (desc.Usage & D3DUSAGE_DYNAMIC ? D3DLOCK_NOOVERWRITE : 0))) && p) {
            for (UINT i = 0; i < nv; i += std::max(nv / 80, 1u)) {
                const float* q = (const float*)((const uint8_t*)p + i * stride);
                for (int k = 0; k < 3; ++k) { lo[k] = std::min(lo[k], q[k]); hi[k] = std::max(hi[k], q[k]); }
                ++all;
                pts.push_back({q[1], q[2]});
                in += std::hypot(q[1] - 13, std::fabs(q[2]) - 27) < 17;
            }
            vb->Unlock();
        }
    }
    if (vb) vb->Release();
    // two rounds one behind the other, wherever they are: tyres and rims in any pose
    int round = 0;
    for (int side = 0; side < 2; ++side) {
        const float mid = (lo[2] + hi[2]) * 0.5f;
        float a[4] = {1e9f, -1e9f, 1e9f, -1e9f};
        for (const auto& [y, z] : pts) if ((z > mid) == (side == 1)) { a[0] = std::min(a[0], y); a[1] = std::max(a[1], y); a[2] = std::min(a[2], z); a[3] = std::max(a[3], z); }
        const float h = a[1] - a[0], l = a[3] - a[2], r = (h + l) / 4;
        if (h < 18 || h > 34 || std::fabs(h - l) > 5) break;
        bool ok = true;
        for (const auto& [y, z] : pts) if ((z > mid) == (side == 1)) ok = ok && std::hypot(y - (a[0] + a[1]) / 2, z - (a[2] + a[3]) / 2) < r + 2.5f;
        round += ok;
    }
    const bool is = round == 2 || all && in * 100 >= all * 88 && ((lo[2] < -18 && hi[2] > 18) || hi[1] - lo[1] > 22);   // (a leaning wheel sticks out a little)
    if (g_test.on && (slot < 0 || is)) Log("wheel test%s: ib %p start %u, %u points: %.0f..%.0f across, %.0f..%.0f up, %.0f..%.0f along, %d of %d near an axle, %d round: %s", slot < 0 ? "" : " (seen only now)", (void*)ib, start, nv, lo[0], hi[0], lo[1], hi[1], lo[2], hi[2], in, all, round, is ? "a wheel" : "no");
    if (slot >= 0) { seen[slot].is = is; seen[slot].at = g_look; }
    else if (all) seen[n++] = {ib, nv, start, is, still, g_look};
    return is;
}
// Where each bike's silencer ends (user 2026-12-28: "some bikes have the exhaust on the wrong side"). No script says it, but the mesh shows it: behind the
// seat, over the wheel, a bike is the same left and right but for the silencer, whose end is a ring of 14 to 18 points close together; anywhere else there
// are 8 at most (all 90 bikes of the game measured: every one on the right, the four-strokes' 6 in further back). It is a mesh of its own, looked at once;
// from then on the matrix it is drawn with tells where its end is, in a whip or a trick too.
int NearestRider(const float at[3]) {
    int best = -1;
    float d2 = 60.0f * 60.0f;
    for (int i = 0; i < g_riderN; ++i) {
        const float x = at[0] - g_riders[i][0], y = at[1] - g_riders[i][1], z = at[2] - g_riders[i][2], d = x * x + y * y + z * z;
        if (d < d2) { d2 = d; best = i; }
    }
    return best;
}
// What was found is kept on the disk (BetterMTX-pipes.cache beside the settings): reading a mesh back from the card takes 0.13 ms and now and then
// waits for it, 20 to 50 ms at a race's start when 50 new ones came at once. So each is read once ever, before its first draw, and known by its size.
struct PipeKept { uint64_t key; int n; float tip[2][3]; int pad; };
static_assert(sizeof(PipeKept) == 40);
constexpr char kPipeHead[8] = {'B', 'M', 'T', 'X', 'P', 'I', 'P', '1'};
std::map<uint64_t, PipeKept> g_pipeKept;
std::vector<PipeKept> g_pipeNew;
std::string g_pipeFile;
void PipeSave() {   // on a thread of its own: a virus scanner may take its time over a file
    if (g_pipeNew.empty() || g_pipeFile.empty()) return;
    std::thread([file = g_pipeFile, add = std::move(g_pipeNew)] {
        FILE* f = nullptr;
        if (fopen_s(&f, file.c_str(), "ab") || !f) return;
        std::fseek(f, 0, SEEK_END);
        if (std::ftell(f) == 0) std::fwrite(kPipeHead, 1, sizeof kPipeHead, f);
        std::fwrite(add.data(), sizeof(PipeKept), add.size(), f);
        std::fclose(f);
    }).detach();
    g_pipeNew.clear();
}
uint64_t PipeKey(IDirect3DDevice9* d, IDirect3DIndexBuffer9* ib, INT base, UINT minIdx, UINT nv) {   // 0: bent by the game point by point, never a silencer
    IDirect3DVertexBuffer9* vb = nullptr;
    UINT off = 0, stride = 0;
    if (FAILED(d->GetStreamSource(0, &vb, &off, &stride)) || !vb) return 0;
    D3DVERTEXBUFFER_DESC v{};
    D3DINDEXBUFFER_DESC i{};
    vb->GetDesc(&v);
    vb->Release();
    ib->GetDesc(&i);
    if (v.Usage & D3DUSAGE_DYNAMIC) return 0;
    uint64_t h = 1469598103934665603ull;
    for (const unsigned x : {(unsigned)base, minIdx, nv, off, stride, v.Size, i.Size}) h = (h ^ x) * 1099511628211ull;
    return h ? h : 1;
}
struct PipeMesh { const void* ib; int n; bool still; unsigned at; float tip[2][3]; };
PipeMesh g_pipeMesh[1024];   // by the index buffer (open addressing), those without a pipe too
int g_pipeMeshes = 0, g_pipeLooks = 0, g_pipeBusy = 0, g_pipeRead = 0, g_pipeHad = 0;
double g_pipeLock = 0, g_pipeCopy = 0, g_pipeWorst = 0;   // ms, for the tests
struct { unsigned frame; int n; float at[2][3]; } g_pipes[8];   // world, as drawn in that picture
int PipeLook(IDirect3DDevice9* d, INT base, UINT minIdx, UINT nv, float (&tip)[2][3], bool& still) {
    still = false;
    IDirect3DVertexBuffer9* vb = nullptr;
    UINT off = 0, stride = 0;
    std::vector<std::array<float, 3>> pts;
    if (SUCCEEDED(d->GetStreamSource(0, &vb, &off, &stride)) && vb && stride >= 12) {
        D3DVERTEXBUFFER_DESC desc{};
        vb->GetDesc(&desc);
        if (desc.Usage & D3DUSAGE_DYNAMIC) { still = true; vb->Release(); return 0; }   // bent by the game point by point: never a silencer, and slow to read
        const size_t from = off + (size_t)(base + (INT)minIdx) * stride;
        void* m = nullptr;
        LARGE_INTEGER t0, t1, t2, hz;
        QueryPerformanceFrequency(&hz);
        QueryPerformanceCounter(&t0);
        if (from + (size_t)nv * stride <= desc.Size && SUCCEEDED(vb->Lock((UINT)from, nv * stride, &m, D3DLOCK_READONLY | D3DLOCK_NOSYSLOCK | D3DLOCK_DONOTWAIT)) && m) {
            QueryPerformanceCounter(&t1);
            for (UINT i = 0; i < nv; ++i) {
                float q[3];
                std::memcpy(q, (const uint8_t*)m + i * stride, 12);
                if (std::fabs(q[0]) > 0.8f && std::fabs(q[0]) < 8.5f && q[1] > 26 && q[1] < 39 && q[2] > -32 && q[2] < -8) pts.push_back({std::round(q[0] * 10) / 10, std::round(q[1] * 10) / 10, std::round(q[2] * 10) / 10});
            }
            vb->Unlock();
            still = true;
            QueryPerformanceCounter(&t2);
            const double lock = (t1.QuadPart - t0.QuadPart) * 1000.0 / hz.QuadPart;
            g_pipeLock += lock; g_pipeCopy += (t2.QuadPart - t1.QuadPart) * 1000.0 / hz.QuadPart;
            g_pipeWorst = std::max(g_pipeWorst, lock);
        }
    }
    if (vb) vb->Release();
    // the same point counts once, however many triangles' corners it is
    std::sort(pts.begin(), pts.end());
    pts.erase(std::unique(pts.begin(), pts.end()), pts.end());
    int n = 0;
    for (int side = 0; side < 2; ++side) {
        int most = 0;
        float mid[3] = {};
        for (const auto& c : pts) {
            if ((c[0] > 0) != (side == 1)) continue;
            int k = 0;
            float s[3] = {};
            for (const auto& q : pts)
                if ((q[0] > 0) == (side == 1) && std::fabs(q[2] - c[2]) < 2.6f && (q[0] - c[0]) * (q[0] - c[0]) + (q[1] - c[1]) * (q[1] - c[1]) < 7.3f) { ++k; for (int j = 0; j < 3; ++j) s[j] += q[j]; }
            if (k > most) { most = k; for (int j = 0; j < 3; ++j) mid[j] = s[j] / k; }
        }
        if (most < 11) continue;
        std::copy_n(mid, 3, tip[n]);
        tip[n++][2] -= 1.5f;
        static int told = 0;
        if (told < 16) { ++told; Log("exhaust: a bike's silencer ends %.1f in to the %s, %.1f up, %.1f back (%d points)", std::fabs(mid[0]), side ? "left" : "right", mid[1], -mid[2], most); }
    }
    return n;
}
void PipeDraw(IDirect3DDevice9* d, INT base, UINT minIdx, UINT nv) {
    if (nv < 14 || nv > 700) return;
    static const PlaceLook* place = nullptr;
    static unsigned last = 0;
    if (const PlaceLook* here = LookHere(); here != place || g_look - last > 200 || g_pipeMeshes > 700) {   // other bikes may be at the same addresses now
        place = here;
        g_pipeMeshes = 0;
        std::memset(g_pipeMesh, 0, sizeof g_pipeMesh);
    }
    last = g_look;
    IDirect3DIndexBuffer9* ib = nullptr;
    if (FAILED(d->GetIndices(&ib)) || !ib) return;
    ib->Release();
    unsigned h = ((uintptr_t)ib >> 4) * 2654435761u >> 22;
    while (g_pipeMesh[h].ib && g_pipeMesh[h].ib != ib) h = (h + 1) % 1024;
    PipeMesh& m = g_pipeMesh[h];
    const float o[3] = {g_drawWorld._41, g_drawWorld._42, g_drawWorld._43};
    const int who = NearestRider(o);   // (side by side at the gate they are closer than 60 in)
    if (who < 0) return;
    auto& p = g_pipes[who];
    // (at its first draw: the card isn't using it yet, later every read waits 3 ms whatever the flags say)
    if ((!m.ib || (!m.still && g_look - m.at > 300 + h % 64)) && g_pipeLooks > 0) {
        --g_pipeLooks;
        m.at = g_look;
        if (!m.ib) ++g_pipeMeshes;
        m.ib = ib;
        const uint64_t key = PipeKey(d, ib, base, minIdx, nv);
        const auto kept = g_pipeKept.find(key);
        if (!key) m.still = true;
        else if (kept != g_pipeKept.end()) { m.still = true; m.n = kept->second.n; std::memcpy(m.tip, kept->second.tip, sizeof m.tip); ++g_pipeHad; }
        else {
            m.n = PipeLook(d, base, minIdx, nv, m.tip, m.still);
            if (m.still) {
                PipeKept k{key, m.n, {}, 0};
                std::memcpy(k.tip, m.tip, sizeof k.tip);
                g_pipeKept[key] = k;
                g_pipeNew.push_back(k);
            }
        }
        ++(m.still ? g_pipeRead : g_pipeBusy);
        if (g_test.on && (g_pipeRead + g_pipeBusy) % 50 == 0) Log("exhaust: %d meshes looked at (%d kept from before), %d refusals; locks %.2f ms (worst %.2f), reading %.2f", g_pipeRead, g_pipeHad, g_pipeBusy, g_pipeLock, g_pipeWorst, g_pipeCopy);
    }
    if (!m.n) return;
    if (p.frame != g_look) { p.frame = g_look; p.n = 0; }
    for (int k = 0; k < m.n && p.n < 2; ++k, ++p.n)
        for (int j = 0; j < 3; ++j) p.at[p.n][j] = m.tip[k][0] * g_drawWorld.m[0][j] + m.tip[k][1] * g_drawWorld.m[1][j] + m.tip[k][2] * g_drawWorld.m[2][j] + g_drawWorld.m[3][j];
}
bool NearLight() {   // riders in the same light as the player: he himself and who is close to him
    const float dx = g_drawWorld._41 - g_riders[0][0], dy = g_drawWorld._42 - g_riders[0][1], dz = g_drawWorld._43 - g_riders[0][2];
    return dx * dx + dy * dy + dz * dz < 450.0f * 450.0f;
}

// The mark's stencil states and the place's light stay on from one rider draw to the next (up to 400 follow each other at a race's start: set
// and put back for each it was 0.8 ms a frame). Any other draw puts the game's back first.
const DWORD kMark[] = {TRUE, D3DCMP_ALWAYS, D3DSTENCILOP_REPLACE, D3DSTENCILOP_KEEP, D3DSTENCILOP_KEEP, 1, 0xFF, 0x01, FALSE};   // (the other bits are the ruts')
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
int BrownTexture(IDirect3DDevice9* d, bool dust = false) {   // dust: it has just been seen at a wheel
    static struct { IDirect3DBaseTexture9* t; int is; } seen[24] = {};
    static int next = 0;
    IDirect3DBaseTexture9* b = nullptr;
    if (FAILED(d->GetTexture(0, &b)) || !b) return -1;
    b->Release();
    for (auto& e : seen) if (e.t == b) { if (dust && e.is < 0) e.is = 1; return e.is; }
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
    if (tex < 0 && R > 122 && R < 150) {   // (127s on dirt, 141 144 140 on gravel)   // perhaps: only low down and near a bike
        D3DMATRIX w;
        if (FAILED(d->GetTransform(D3DTS_WORLD, &w))) return;
        float q[3];
        for (int k = 0; k < 3; ++k) q[k] = at3[0] * w.m[0][k] + at3[1] * w.m[1][k] + at3[2] * w.m[2][k] + w.m[3][k];
        plain = false;
        for (int i = 0; i < g_riderN && !plain; ++i) plain = std::hypot(q[0] - g_riders[i][0], q[2] - g_riders[i][2]) < 1500 && q[1] - g_riders[i][1] < 90;
        if (plain) BrownTexture(d, true);   // (known from now on: a cloud's first grain is soon high above a bike going downhill)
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

// Leaves, grass and fences are cut out hard by their texture's alpha: far off every pixel was all or nothing, stairs and lone dots (user 2026-12-27: "the
// trees and leaves ... do not give it the pixellated treatment"). Drawn once more, only what the cut left away, see-through as the texture has it and
// without depth: a soft rim round every leaf, over whatever stands behind it already.
float g_eye[3] = {};   // the camera, this picture
bool g_eyeOk = false;
void SoftLeaves(IDirect3DDevice9* d, DWORD dst, D3DPRIMITIVETYPE t, INT base, UINT minIdx, UINT nv, UINT start, UINT prims) {   // dst: D3DRS_DESTBLEND
    if (dst != D3DBLEND_INVSRCALPHA || TestOff(kOffLeaves) || !g_cfg.smoothEdges) return;
    // right by the camera its leaves are many pixels each, and the most work
    if (const float* m = (const float*)WaterMeshDrawn(); m && g_eyeOk && m[4] < 900) {
        const float x = m[1] - g_eye[0], y = m[2] - g_eye[1], z = m[3] - g_eye[2], far_ = 900 - m[4];
        if (x * x + y * y + z * z < far_ * far_) return;
    }
    DWORD ref = 0, on = 0, zw = 0, zf = 0;
    d->GetRenderState(D3DRS_ALPHAREF, &ref);
    if (ref < 24) return;
    d->GetRenderState(D3DRS_ALPHATESTENABLE, &on);
    d->GetRenderState(D3DRS_ZWRITEENABLE, &zw);
    if (!on || !zw) return;
    d->GetRenderState(D3DRS_ZFUNC, &zf);
    d->SetRenderState(D3DRS_ALPHAREF, 20);   // (fainter than that is dirt in the texture: combs of lines round the light towers)
    d->SetRenderState(D3DRS_ZWRITEENABLE, FALSE);
    d->SetRenderState(D3DRS_ZFUNC, D3DCMP_LESS);
    const bool count = g_test.over && OverBegin(d, kOverRim);
    g_realDrawIdx(d, t, base, minIdx, nv, start, prims);
    if (count) OverEnd();
    d->SetRenderState(D3DRS_ALPHAREF, ref);
    d->SetRenderState(D3DRS_ZWRITEENABLE, zw);
    d->SetRenderState(D3DRS_ZFUNC, zf);
    ++g_soft;
}

// see-through, not cut out by its texture, and written into the depth: nothing of a bike or a rider that has four points is
bool FlatShadow(IDirect3DDevice9* d) {
    DWORD on = 0, cut = 1, dst = 0, zw = 0;
    d->GetRenderState(D3DRS_ALPHABLENDENABLE, &on);
    d->GetRenderState(D3DRS_ALPHATESTENABLE, &cut);
    d->GetRenderState(D3DRS_DESTBLEND, &dst);
    d->GetRenderState(D3DRS_ZWRITEENABLE, &zw);
    return on && !cut && zw && dst == D3DBLEND_INVSRCALPHA;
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
            // Ghost mode lays a flat shadow of four points under the bike, a slab with hard edges when it was taken for a part of him: lit, sharp in the
            // blur, and in the depth (user 2026-12-28: "ghost mode has some weird shadows").
            if (nv == 4 && prims == 2 && FlatShadow(d)) {
                DropMarks(d);
                SurfaceDrop(d);
                if (g_test.on && (g_test.off & kOffShadow)) return D3D_OK;
                d->SetRenderState(D3DRS_ZWRITEENABLE, FALSE);
                const HRESULT hr = g_realDrawIdx(d, t, base, minIdx, nv, start, prims);
                d->SetRenderState(D3DRS_ZWRITEENABLE, TRUE);
                return hr;
            }
            own = rider && g_cut && Near(w, 0, 40.0f);
            if (rider && Near(w, 0, 60.0f) && !g_playerDraws++) { LightingShadeEnd(d); LightingCapture(d, w); }   // (the game's own light)
        }
    }
    if (!rider) DropMarks(d);
    const bool mesh = (uintptr_t)_ReturnAddress() == kMeshRet;
    const bool wet = mesh && WaterDraw(d, nv, start, prims);
    const bool ours = !rider && mesh && !wet && SurfaceWorld(d, WaterMeshDrawn());
    if (!rider && !ours) SurfaceDrop(d);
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
            // A cloud's flat picture reaches into the ground and was cut off there in a straight line. A tenth nearer to the camera, smaller by as much:
            // the same picture, in front of the ground.
            D3DMATRIX was{}, pulled;
            CamView cv;
            const bool pull = dst == D3DBLEND_INVSRCALPHA && CameraView(cv) && SUCCEEDED(d->GetTransform(D3DTS_WORLD, &was));
            if (pull) {
                pulled = was;
                for (int r = 0; r < 4; ++r) for (int c = 0; c < 3; ++c) pulled.m[r][c] = was.m[r][c] * 0.9f + was.m[r][3] * cv.pos[c] * 0.1f;
                d->SetTransform(D3DTS_WORLD, &pulled);
            }
            const HRESULT hr = g_realDrawIdx(d, t, base, minIdx, nv, start, prims);
            if (pull) d->SetTransform(D3DTS_WORLD, &was);
            DustUntint(d);
            PhotoFxParticlesEnd(d);
            ++g_particleDraws;
            return hr;
        }
    }
    Tick tick(rider ? kTStates : kTWorld);
    if (!rider) {
        // Glows round lamps write depth in the game: haze and fog then lay on them as on a wall in the sky, with a hard rim.
        // (Under floodlights also the faint pictures of light laid over others by their alpha: combs of dark lines round the towers.)
        DWORD dst = 0, zw = 0, ref = 255;
        bool glow = mesh && !wet && SUCCEEDED(d->GetRenderState(D3DRS_DESTBLEND, &dst)) && (dst == D3DBLEND_ONE || (dst == D3DBLEND_INVSRCALPHA && g_night)) && SUCCEEDED(d->GetRenderState(D3DRS_ZWRITEENABLE, &zw)) && zw;
        if (glow && dst == D3DBLEND_INVSRCALPHA) { d->GetRenderState(D3DRS_ALPHAREF, &ref); glow = ref <= 8; }
        // painted shadows a little above the soil: their depth closed the ruts under them
        if (!glow && mesh && !wet && RutsLaid(WaterMeshDrawn()) && SUCCEEDED(d->GetRenderState(D3DRS_ZWRITEENABLE, &zw)) && zw) glow = true;
        if (glow) d->SetRenderState(D3DRS_ZWRITEENABLE, FALSE);
        const bool count = g_test.over && mesh && !wet && OverBegin(d, (dst == D3DBLEND_ZERO ? kOverSolidOurs : kOverLeafOurs) + !ours);
        const HRESULT hr = g_realDrawIdx(d, t, base, minIdx, nv, start, prims);
        if (count) OverEnd();
        if (glow) d->SetRenderState(D3DRS_ZWRITEENABLE, zw);
        if (mesh && !wet) SoftLeaves(d, dst, t, base, minIdx, nv, start, prims);
        return hr;
    }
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
    if (DirtOn() && LightingBikeMesh(d)) PipeDraw(d, base, minIdx, nv);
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
    OverFrame(d);
    g_marking = false;
    g_marked = 0;
    g_playerDraws = 0;
    g_particleDraws = 0;
    g_looks = 1;
    g_pipeLooks = 64;
    if (g_look % 600 == 0) PipeSave();
    ++g_look;
    WaterWorldBegin();
    if (!d || !PhotoFxDepthBound()) return;   // the stencil is only ours (and read back) with our readable depth
    g_riderN = CameraRiderPositions(g_riders, 8);
    if (g_riderN <= 0 || !Hook(d)) return;
    g_marking = true;
    { CamView cv; g_eyeOk = CameraView(cv); if (g_eyeOk) std::copy(cv.pos, cv.pos + 3, g_eye); }
    { const PlaceLook* l = LookHere(); g_night = l && l->arena > 0; }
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
bool RiderMaskOwn(IDirect3DDevice9* d, RiderMaskDraw& draw) {
    if (!g_marking || !g_realDrawIdx) return false;
    DropMarks(d);
    SurfaceDrop(d);
    draw = g_realDrawIdx;
    return true;
}

void RiderPipesFolder(const std::string& folder) {
    g_pipeFile = folder + "\\" BMTX_FILE "-pipes.cache";
    FILE* f = nullptr;
    if (fopen_s(&f, g_pipeFile.c_str(), "rb") || !f) return;
    char head[8];
    const bool ours = std::fread(head, 1, 8, f) == 8 && !std::memcmp(head, kPipeHead, 8);
    PipeKept k;
    while (ours && g_pipeKept.size() < 20000 && std::fread(&k, sizeof k, 1, f) == 1) {
        bool good = k.key && k.n >= 0 && k.n <= 2;
        for (int i = 0; good && i < k.n * 3; ++i) good = std::isfinite(k.tip[i / 3][i % 3]) && std::fabs(k.tip[i / 3][i % 3]) < 60;
        if (good) g_pipeKept[k.key] = k;
    }
    std::fclose(f);
    if (!ours) DeleteFileA(g_pipeFile.c_str());
}
int RiderPipes(const float pos[3], float (&at)[2][3]) {
    const int best = NearestRider(pos);
    if (best < 0 || g_pipes[best].frame != g_look) return 0;
    std::memcpy(at, g_pipes[best].at, sizeof at);
    return g_pipes[best].n;
}

