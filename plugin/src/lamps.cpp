// Where the level's lamps are (see lamps.h). Read once for each level, from the meshes that only add light: pieces of a mesh that hang together are one halo.
#include "lamps.h"

#include <windows.h>
#include <d3d9.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numeric>

#include "log.h"
#include "sun_map.h"
#include "test.h"

namespace {
std::vector<Lamp> g_lamps;
const void* g_for[6] = {};
int g_wait = 0;

void Read(const uint8_t* q, const unsigned* mat) {
    const uint8_t *vo = *(const uint8_t* const*)(q + 0xC4), *io = *(const uint8_t* const*)(q + 0x50);
    if (!vo || !io) return;
    IDirect3DVertexBuffer9* vb = *(IDirect3DVertexBuffer9* const*)(vo + 8);
    IDirect3DIndexBuffer9* ib = *(IDirect3DIndexBuffer9* const*)(io + 0xC);
    const DWORD fvf = *(const DWORD*)(q + 0x38);
    const UINT nv = *(const uint16_t*)(q + 0x22), n = *(const uint16_t*)(q + 0x24), stride = q[0x18], from = *(const UINT*)(vo + 0x20);
    if (!vb || !ib || !nv || nv > 6000 || (fvf & D3DFVF_POSITION_MASK) != D3DFVF_XYZ) return;
    std::vector<uint8_t> v(nv * stride);
    std::vector<uint16_t> ix(n);
    void* p = nullptr;
    if (FAILED(vb->Lock(from, nv * stride, &p, D3DLOCK_READONLY)) || !p) return;
    std::memcpy(v.data(), p, v.size());
    vb->Unlock();
    if (FAILED(ib->Lock(0, n * 2, &p, D3DLOCK_READONLY)) || !p) return;
    std::memcpy(ix.data(), p, n * 2);
    ib->Unlock();
    std::vector<int> of(nv);
    std::iota(of.begin(), of.end(), 0);
    auto root = [&](int a) { while (of[a] != a) a = of[a] = of[of[a]]; return a; };
    const bool list = *(const D3DPRIMITIVETYPE*)(q + 0x4C) == D3DPT_TRIANGLELIST;
    for (UINT k = 0; k + 2 < n; k += list ? 3 : 1) {
        const uint16_t a = ix[k], b = ix[k + 1], c = ix[k + 2];
        if (a == b || b == c || a == c || a >= nv || b >= nv || c >= nv) continue;
        of[root(a)] = root(b); of[root(b)] = root(c);
    }
    struct Box { float lo[3] = {1e9f, 1e9f, 1e9f}, hi[3] = {-1e9f, -1e9f, -1e9f}, rgb[3] = {}; int n = 0; };
    std::vector<Box> box(nv);
    const UINT colourAt = 12 + (fvf & D3DFVF_NORMAL ? 12 : 0);
    for (UINT i = 0; i < nv; ++i) {
        Box& b = box[root(i)];
        const float* f = (const float*)&v[i * stride];
        for (int k = 0; k < 3; ++k) { b.lo[k] = std::min(b.lo[k], f[k]); b.hi[k] = std::max(b.hi[k], f[k]); }
        const uint32_t c = fvf & D3DFVF_DIFFUSE ? *(const uint32_t*)&v[i * stride + colourAt] : 0xFFFFFFFF;
        for (int k = 0; k < 3; ++k) b.rgb[k] += ((c >> (16 - 8 * k)) & 255) / 255.0f;
        ++b.n;
    }
    // a big piece is the beam under a bank of lamps: those are near its top
    std::vector<Box> top(nv);
    for (UINT i = 0; i < nv; ++i) {
        const int r = root(i);
        const float* f = (const float*)&v[i * stride];
        if (f[1] < box[r].hi[1] - (box[r].hi[1] - box[r].lo[1]) * 0.08f) continue;
        for (int k = 0; k < 3; ++k) { top[r].lo[k] = std::min(top[r].lo[k], f[k]); top[r].hi[k] = std::max(top[r].hi[k], f[k]); }
        ++top[r].n;
    }
    int found = 0;
    for (size_t at = 0; at < box.size(); ++at) {
        Box b = box[at];
        if (b.n < 3) continue;
        if (std::max({b.hi[0] - b.lo[0], b.hi[1] - b.lo[1], b.hi[2] - b.lo[2]}) > 1200) {
            const float down = (b.hi[1] - b.lo[1]) * 0.30f;   // (its picture begins above the lamps)
            std::copy(top[at].lo, top[at].lo + 3, b.lo); std::copy(top[at].hi, top[at].hi + 3, b.hi);
            b.lo[1] -= down; b.hi[1] -= down;
        }
        Lamp l;
        float d[3];
        for (int k = 0; k < 3; ++k) { l.at[k] = (b.lo[k] + b.hi[k]) * 0.5f; d[k] = b.hi[k] - b.lo[k]; l.rgb[k] = b.rgb[k] / b.n * *(const float*)&mat[18 + k]; }
        l.size = 0.5f * std::max({d[0], d[1], d[2]});
        const float m = std::max({l.rgb[0], l.rgb[1], l.rgb[2], 0.01f});
        for (float& c : l.rgb) c /= m;
        ++found;
        if (g_test.on && found <= 3) Log("lamp test: material %08X mode %u, %u points, %.0f %.0f %.0f, %.0f x %.0f x %.0f, colour %.2f %.2f %.2f at %.2f", mat[2], mat[34], nv, l.at[0], l.at[1], l.at[2], d[0], d[1], d[2], l.rgb[0], l.rgb[1], l.rgb[2], m);
        g_lamps.push_back(l);
    }
    if (g_test.on && found > 3) Log("lamp test: ... %d pieces of it", found);
}
}  // namespace

const std::vector<Lamp>& LampsHere() {
    bool same = true;
    for (int i = 0; i < 6; ++i) { WorldScene s; const void* id; WorldSceneAt(i, s, id); same = same && id == g_for[i]; g_for[i] = id; }
    if (!same) { g_lamps.clear(); g_wait = 30; }   // (a level still being loaded: a moment later)
    if (g_wait && !--g_wait) {
        for (int i = 0; i < 6; ++i) {
            WorldScene s;
            const void* id;
            if (!WorldSceneAt(i, s, id)) continue;
            for (int k = 0; k < s.n; ++k) {
                const uint8_t* q = s.mesh[k];
                if (!q || !WorldMeshShown(q)) continue;
                const unsigned* mat = *(const unsigned* const*)(q + 0x14);
                bool adds = false;
                if (mat && WorldTexture(mat, adds) && adds) Read(q, mat);
            }
        }
        Log("lamps: %d found", (int)g_lamps.size());
    }
    return g_lamps;
}
