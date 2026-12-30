// The world's depth seen from the sun (see sun_map.h).
//  * Which meshes: the game keeps up to six scenes in 0x7364EC (each [+0x280] its render data, [+0x8D] 1 = the sky): [+0x1C] its meshes, [+0x20] how
//    many, [+0x2C] how many of them are solid; the rest are cut out by their texture (leaves, fences) or see-through. All of them, not only those in
//    view: what throws a shadow into the picture may stand behind the camera.
//  * A mesh as 0x5B6040 draws it: [+0] flags (0x40 shown, 0x210 not in the world), [+4] its bounding sphere, [+0x14] its material, [+0x18] bytes a
//    point, [+0x22] points, [+0x24] indices, [+0x38] vertex format, [+0x4C] strip or list, [+0x50] indices ([+0xC] the buffer), [+0x8C] a matrix of
//    its own (-1: none), [+0xC4] points ([+8] the buffer, [+0x20] where they begin).
#include "sun_map.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <unordered_map>

#include "gpu_prof.h"
#include "log.h"
#include "photo_mode.h"
#include "ride_blur.h"
#include "surface.h"
#include "surface_maps.h"
#include "test.h"
#include "water.h"
#include "shaders/photo_shaders.h"

namespace {

constexpr int kSize = 2048;
constexpr float kHalf[2] = {1900, 10500};      // inches from a map's middle to its side
constexpr float kAhead[2] = {500, 3500};       // its middle lies this far in front of the camera (further, and every bend had them drawn anew)
constexpr float kMove[2] = {420, 2200};        // drawn again once the camera has gone that far
constexpr float kDepth = 44000;                // inches from the nearest to the furthest along the light
constexpr int kEach = 110;                     // meshes a frame

struct Map { IDirect3DTexture9* tex = nullptr; IDirect3DSurface9* surf = nullptr; float mid[3] = {}; };
struct Set { Map m[2]; int shown = -1; bool busy = false; int scene = 0, mesh = 0; } g_set[2];
IDirect3DDevice9* g_dev = nullptr;
IDirect3DSurface9* g_none = nullptr;           // a colour target that keeps nothing
IDirect3DVertexShader9* g_vs = nullptr;
IDirect3DPixelShader9 *g_psSolid = nullptr, *g_psCut = nullptr, *g_psHard = nullptr;
IDirect3DStateBlock9* g_sb = nullptr;
bool g_fail = false;
float g_axes[3][3] = {};                       // across, down, to the sun
uint32_t g_level = 0, g_here = 0;
DWORD g_hereAt = 0, g_shownAt = 0;                 // on this track since; shadows since
const void* g_world[6] = {};

}  // namespace
bool WorldSceneAt(int i, WorldScene& s, const void*& id) {
    const uint8_t* h = ((const uint8_t* const*)0x7364EC)[i];
    id = nullptr;
    if (!h || h[0x8D]) return false;
    const uint8_t* r = *(const uint8_t* const*)(h + 0x280);
    if (!r || r[0x40]) return false;
    s.mesh = *(const uint8_t* const* const*)(r + 0x1C);
    s.n = *(const int*)(r + 0x20);
    s.solid = *(const int*)(r + 0x2C);
    id = r;
    return s.mesh && s.n > 0 && s.n < 60000;
}
namespace {
bool Make(IDirect3DDevice9* d) {
    if (g_fail) return false;
    if (g_dev == d && g_sb) return true;
    SunMapRelease();
    g_dev = d;
    const D3DFORMAT kNull = (D3DFORMAT)MAKEFOURCC('N', 'U', 'L', 'L');
    IDirect3D9* d3d = nullptr;
    D3DDEVICE_CREATION_PARAMETERS cp{};
    D3DDISPLAYMODE dm{};
    bool ok = SUCCEEDED(d->GetDirect3D(&d3d)) && d3d;
    if (ok) {
        ok = SUCCEEDED(d->GetCreationParameters(&cp)) && SUCCEEDED(d->GetDisplayMode(0, &dm)) &&
             SUCCEEDED(d3d->CheckDeviceFormat(cp.AdapterOrdinal, cp.DeviceType, dm.Format, D3DUSAGE_DEPTHSTENCIL, D3DRTYPE_TEXTURE, D3DFMT_D24X8)) &&
             SUCCEEDED(d3d->CheckDeviceFormat(cp.AdapterOrdinal, cp.DeviceType, dm.Format, D3DUSAGE_RENDERTARGET, D3DRTYPE_SURFACE, kNull));
        d3d->Release();
    }
    ok = ok && SUCCEEDED(d->CreateRenderTarget(kSize, kSize, kNull, D3DMULTISAMPLE_NONE, 0, FALSE, &g_none, nullptr)) && SUCCEEDED(d->CreateVertexShader(kVsSunMap, &g_vs)) &&
         SUCCEEDED(d->CreatePixelShader(kPsSunSolid, &g_psSolid)) && SUCCEEDED(d->CreatePixelShader(kPsSunCut, &g_psCut)) && SUCCEEDED(d->CreatePixelShader(kPsSunCutHard, &g_psHard)) && SUCCEEDED(d->CreateStateBlock(D3DSBT_ALL, &g_sb));
    for (Set& s : g_set) for (Map& m : s.m)
        ok = ok && SUCCEEDED(d->CreateTexture(kSize, kSize, 1, D3DUSAGE_DEPTHSTENCIL, D3DFMT_D24X8, D3DPOOL_DEFAULT, &m.tex, nullptr)) && SUCCEEDED(m.tex->GetSurfaceLevel(0, &m.surf));
    if (!ok) {
        SunMapRelease();
        g_fail = true;
        Log("sun shadows: this graphics card has no depth maps that can be read, off");
    }
    return ok;
}
void Rows(const Map& m, int which, float r[3][4]) {
    const float k[3] = {0.5f / kHalf[which], 0.5f / kHalf[which], -1.0f / kDepth};
    for (int a = 0; a < 3; ++a) {
        float at = 0;
        for (int i = 0; i < 3; ++i) { r[a][i] = g_axes[a][i] * k[a]; at += g_axes[a][i] * m.mid[i]; }
        r[a][3] = 0.5f - at * k[a];
    }
}
}  // namespace
// a material: [14] its first texture ([+0x10] Direct3D's), [34] how that is put on: 0 solid, 1 and 2 light added (glows, lamps' halos), 5 by its alpha
IDirect3DBaseTexture9* WorldTexture(const unsigned* mat, bool& adds) {
    adds = mat[34] == 1 || mat[34] == 2;
    const uint8_t* t = (const uint8_t*)(uintptr_t)mat[14];
    return t ? *(IDirect3DBaseTexture9* const*)(t + 0x10) : nullptr;
}
bool WorldMeshShown(const uint8_t* m) {
    const uint32_t f = *(const uint32_t*)m;
    return (f & 0x40) && !(f & 0x210) && *(const int*)(m + 0x8C) == -1 && *(const uint16_t*)(m + 0x24) > 2;
}
namespace {

// Is a texture with holes leaves, or a fence, a net, a banner, people? Leaves are green, or full of colour (autumn), and in no order.
std::unordered_map<const void*, bool> g_leaves;
bool Leaves(IDirect3DBaseTexture9* t) {
    if (const auto at = g_leaves.find(t); at != g_leaves.end()) return at->second;
    bool is = true;
    SurfacePicture p;
    if (t->GetType() == D3DRTYPE_TEXTURE && SurfaceRead((IDirect3DTexture9*)t, 64, p)) {
        if (const int by = (std::max(p.w, p.h) + 63) / 64; by > 1) {   // it has no smaller size of its own: comparing a large one stalls the picture
            SurfacePicture q;
            q.w = p.w / by; q.h = p.h / by;
            for (int y = 0; y < q.h; ++y) for (int x = 0; x < q.w; ++x) q.px.push_back(p.px[(size_t)(y * by) * p.w + x * by]);
            p = std::move(q);
        }
        const surface_detail::Shape s = surface_detail::ShapeOf(p);
        is = s.holes > 0.10f && s.order < 0.55f && (s.sat > 0.40f || (s.green > 0.4f && s.sat > 0.15f));
        if (g_test.on) Log("leaf test: %p %dx%d holes %.2f colour %.2f green %.2f order %.2f: %s", (void*)t, p.w, p.h, s.holes, s.sat, s.green, s.order, is ? "leaves" : "no");
    }
    return g_leaves[t] = is;
}

// some more meshes into the map being made; true when it is complete
bool Draw(IDirect3DDevice9* d, int which, int each) {
    Set& s = g_set[which];
    Map& m = s.m[s.shown == 0 ? 1 : 0];
    float r[3][4], c[4][4] = {};
    Rows(m, which, r);
    for (int i = 0; i < 4; ++i) { c[0][i] = r[0][i] * 2; c[1][i] = -r[1][i] * 2; c[2][i] = r[2][i]; }
    c[0][3] -= 1; c[1][3] += 1; c[3][3] = 1;
    c[0][3] -= 1.0f / kSize; c[1][3] += 1.0f / kSize;   // Direct3D 9: a pixel's middle is half a pixel off
    d->SetRenderTarget(0, g_none);
    d->SetDepthStencilSurface(m.surf);
    const D3DVIEWPORT9 vp{0, 0, kSize, kSize, 0, 1};
    d->SetViewport(&vp);
    d->SetVertexShader(g_vs);
    d->SetPixelShader(g_psSolid);
    d->SetVertexShaderConstantF(0, &c[0][0], 4);
    if (!s.scene && !s.mesh) d->Clear(0, nullptr, D3DCLEAR_ZBUFFER, 0, 1.0f, 0);
    int drawn = 0;
    int cutNow = 0;
    for (; s.scene < 6; ++s.scene, s.mesh = 0) {
        WorldScene sc;
        const void* id;
        if (!WorldSceneAt(s.scene, sc, id)) continue;
        for (; s.mesh < sc.n; ++s.mesh) {
            const uint8_t* q = sc.mesh[s.mesh];
            if (!q || !WorldMeshShown(q)) continue;
            const float* b = (const float*)(q + 4);
            if (b[3] > 12000) continue;   // a sky or a sea of clouds
            float u = 0, v = 0;
            for (int i = 0; i < 3; ++i) { u += (b[i] - m.mid[i]) * g_axes[0][i]; v += (b[i] - m.mid[i]) * g_axes[1][i]; }
            if (std::max(std::fabs(u), std::fabs(v)) > kHalf[which] + b[3]) continue;
            const unsigned* mat = *(const unsigned* const*)(q + 0x14);
            if (!mat || WaterMaterial(mat[2])) continue;
            const uint8_t *vo = *(const uint8_t* const*)(q + 0xC4), *io = *(const uint8_t* const*)(q + 0x50);
            if (!vo || !io) continue;
            IDirect3DVertexBuffer9* vb = *(IDirect3DVertexBuffer9* const*)(vo + 8);
            IDirect3DIndexBuffer9* ib = *(IDirect3DIndexBuffer9* const*)(io + 0xC);
            const DWORD fvf = *(const DWORD*)(q + 0x38);
            if (!vb || !ib || (fvf & D3DFVF_POSITION_MASK) != D3DFVF_XYZ) continue;
            bool adds = false;
            int cut = 0;
            if (s.mesh >= sc.solid) {
                IDirect3DBaseTexture9* t = WorldTexture(mat, adds);
                if (adds || !t) continue;
                d->SetTexture(0, t);
                cut = Leaves(t) ? 1 : 2;
            }
            if (cut != cutNow) { cutNow = cut; d->SetPixelShader(cut == 1 ? g_psCut : cut ? g_psHard : g_psSolid); }
            const D3DPRIMITIVETYPE type = *(const D3DPRIMITIVETYPE*)(q + 0x4C);
            const UINT n = *(const uint16_t*)(q + 0x24), prims = type == D3DPT_TRIANGLELIST ? n / 3 : n - 2;
            d->SetFVF(fvf);
            d->SetVertexShader(g_vs);
            d->SetStreamSource(0, vb, *(const UINT*)(vo + 0x20), q[0x18]);
            d->SetIndices(ib);
            d->DrawIndexedPrimitive(type, 0, 0, *(const uint16_t*)(q + 0x22), 0, prims);
            if (++drawn >= each) { ++s.mesh; return false; }
        }
    }
    return true;
}
}  // namespace

void SunMapSeen() {
    const uint8_t* sk = *(const uint8_t* const*)0x6D2C28;
    const uint32_t level = sk ? *(const uint32_t*)(sk + 0x408) : 0;
    if (level != g_here || !g_hereAt) { g_here = level; g_hereAt = GetTickCount(); }
}

bool SunMapDraw(IDirect3DDevice9* d, const CamView& cv, const float toSun[3], SunMaps& out) {
    if (!d || !Make(d)) return false;
    // another track, or another sun: from the beginning
    const uint8_t* sk = *(const uint8_t* const*)0x6D2C28;
    const uint32_t level = sk ? *(const uint32_t*)(sk + 0x408) : 0;
    bool same = level == g_level && toSun[0] * g_axes[2][0] + toSun[1] * g_axes[2][1] + toSun[2] * g_axes[2][2] > 0.99995f;
    if (g_test.on && !same) Log("sun map: begun again: level %08X was %08X, sun %.4f", level, g_level, toSun[0] * g_axes[2][0] + toSun[1] * g_axes[2][1] + toSun[2] * g_axes[2][2]);
    for (int i = 0; i < 6; ++i) {
        WorldScene s;
        const void* id;
        WorldSceneAt(i, s, id);
        if (g_test.on && id != g_world[i]) Log("sun map: scene %d is %p, was %p", i, id, g_world[i]);
        same = same && id == g_world[i];
        g_world[i] = id;
    }
    if (!same) {
        g_level = level;
        for (Set& s : g_set) { s.shown = -1; s.busy = false; s.scene = s.mesh = 0; }
        g_leaves.clear();
        float(&a)[3][3] = g_axes;
        std::copy(toSun, toSun + 3, a[2]);
        const float n = 1 / std::max(std::hypot(toSun[0], toSun[2]), 1e-4f);
        a[0][0] = toSun[2] * n; a[0][1] = 0; a[0][2] = -toSun[0] * n;
        a[1][0] = a[0][1] * a[2][2] - a[0][2] * a[2][1]; a[1][1] = a[0][2] * a[2][0] - a[0][0] * a[2][2]; a[1][2] = a[0][0] * a[2][1] - a[0][1] * a[2][0];
    }
    const float fl = std::max(std::hypot(cv.fwd[0], cv.fwd[2]), 0.05f);
    int work = -1;
    for (int w = 0; w < 2; ++w) {
        Set& s = g_set[w];
        if (!s.busy) {
            float mid[3] = {cv.pos[0] + cv.fwd[0] / fl * kAhead[w], cv.pos[1], cv.pos[2] + cv.fwd[2] / fl * kAhead[w]};
            const Map& have = s.m[s.shown < 0 ? 0 : s.shown];
            if (s.shown >= 0 && std::hypot(std::hypot(mid[0] - have.mid[0], mid[2] - have.mid[2]), mid[1] - have.mid[1]) < kMove[w]) continue;
            // on whole pixels of the map, so shadows stay where they are from one map to the next
            const float px = 2 * kHalf[w] / kSize;
            float at[3];
            for (int k = 0; k < 3; ++k) at[k] = mid[0] * g_axes[k][0] + mid[1] * g_axes[k][1] + mid[2] * g_axes[k][2];
            at[0] = std::floor(at[0] / px) * px; at[1] = std::floor(at[1] / px) * px;
            Map& next = s.m[s.shown == 0 ? 1 : 0];
            for (int i = 0; i < 3; ++i) next.mid[i] = at[0] * g_axes[0][i] + at[1] * g_axes[1][i] + at[2] * g_axes[2][i];
            s.busy = true;
            s.scene = s.mesh = 0;
        }
        if (work < 0) work = w;   // one of the two a frame, the fine one first
    }
    if (work >= 0) {
        IDirect3DSurface9 *rt = nullptr, *ds = nullptr;
        D3DVIEWPORT9 vp{};
        d->GetRenderTarget(0, &rt);
        d->GetDepthStencilSurface(&ds);
        d->GetViewport(&vp);
        g_sb->Capture();
        static const struct { D3DRENDERSTATETYPE s; DWORD v; } k[] = {{D3DRS_ZENABLE, TRUE}, {D3DRS_ZWRITEENABLE, TRUE}, {D3DRS_ZFUNC, D3DCMP_LESSEQUAL}, {D3DRS_ALPHATESTENABLE, FALSE},
            {D3DRS_ALPHABLENDENABLE, FALSE}, {D3DRS_STENCILENABLE, FALSE}, {D3DRS_SCISSORTESTENABLE, FALSE}, {D3DRS_CULLMODE, D3DCULL_NONE}, {D3DRS_FOGENABLE, FALSE}, {D3DRS_COLORWRITEENABLE, 0},
            {D3DRS_CLIPPLANEENABLE, 0}, {D3DRS_CLIPPING, TRUE}, {D3DRS_FILLMODE, D3DFILL_SOLID}};
        for (const auto& e : k) d->SetRenderState(e.s, e.v);
        const float slope = 1.6f;
        d->SetRenderState(D3DRS_SLOPESCALEDEPTHBIAS, *(const DWORD*)&slope);
        d->SetSamplerState(0, D3DSAMP_MINFILTER, D3DTEXF_LINEAR);
        d->SetSamplerState(0, D3DSAMP_MAGFILTER, D3DTEXF_LINEAR);
        d->SetSamplerState(0, D3DSAMP_MIPFILTER, D3DTEXF_LINEAR);
        d->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_WRAP);
        d->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_WRAP);
        // at a track's start all of it at once: nobody sees that frame's length behind the loading screen. Later (a sun found while riding, the option
        // switched on) in parts as always, and the shadows fade in.
        const bool first = g_set[work].shown < 0 && GetTickCount() - g_hereAt < 2500;
        const int each = RideBlurGuardLite() && !PhotoActive() ? kEach / 2 : kEach;
        bool done = Draw(d, work, each);
        for (int i = 0; first && !done && i < 800; ++i) done = Draw(d, work, each);
        if (done) {
            Set& s = g_set[work];
            s.shown = s.shown == 0 ? 1 : 0;
            s.busy = false;
        }
        g_sb->Apply();
        d->SetRenderTarget(0, rt);
        d->SetDepthStencilSurface(ds);
        d->SetViewport(&vp);
        if (rt) rt->Release();
        if (ds) ds->Release();
        ProfMark(d, "sun map");
    }
    if (g_set[0].shown < 0 || g_set[1].shown < 0) { g_shownAt = 0; return false; }
    if (!g_shownAt) g_shownAt = GetTickCount();
    out.k = std::clamp((GetTickCount() - g_shownAt) / 1000.0f, 0.0f, 1.0f);
    for (int w = 0; w < 2; ++w) {
        const Map& m = g_set[w].m[g_set[w].shown];
        out.map[w] = m.tex;
        Rows(m, w, out.rows[w]);
        out.texel[w] = 2 * kHalf[w] / kSize;
    }
    out.depth = kDepth;
    out.size = kSize;
    return true;
}

void SunMapRelease() {
    for (Set& s : g_set) {
        for (Map& m : s.m) { if (m.surf) m.surf->Release(); if (m.tex) m.tex->Release(); }
        s = {};
    }
    if (g_none) g_none->Release();
    if (g_vs) g_vs->Release();
    if (g_psSolid) g_psSolid->Release();
    if (g_psCut) g_psCut->Release();
    if (g_psHard) g_psHard->Release();
    if (g_sb) g_sb->Release();
    g_none = nullptr; g_vs = nullptr; g_psSolid = g_psCut = g_psHard = nullptr; g_sb = nullptr; g_dev = nullptr;
    g_level = 0;
}
