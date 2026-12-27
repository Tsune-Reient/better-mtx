// First person's arms (see arms.h).
#include "arms.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <functional>
#include <map>
#include <queue>
#include <tuple>
#include <vector>

#include "log.h"
#include "test.h"

namespace {
struct P3 { float x, y, z; };
float Dist2(const P3& a, const P3& b) { return (a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y) + (a.z - b.z) * (a.z - b.z); }
struct Strip {   // as collected in one frame
    const void* ib; UINT nv, prims, start;
    std::vector<P3> v;
    std::vector<uint16_t> tri;   // threes, counted from minIdx, all turned the same way
};
struct Seg { uint16_t a[2], b[2]; float w[2]; };   // where the ring crosses a triangle: two points, each between two of the strip's (counted in Known::ring)
struct Known {   // a strip of the shirt: its forearm triangles in g_ib, left [0] and right [1], and the points that tell where elbow and hand are
    const void* ib; UINT nv, prims, start, fore[2], foreN[2];
    std::vector<uint16_t> elbow[2], hand[2], ring[2];
    std::vector<Seg> seg[2];
};
// The arm from the elbow on. His own can't be used: the camera stays on the bike, so in half of his poses his shoulders are in front of it (the
// chest in the picture), and some models' sleeves aren't joined to the arm. The first try drew the forearm a second time as the upper arm (user
// 2026-12-27: "the hands looked so warped": a horn at the elbow, a slab behind it). Now the forearm is cut across a little before the elbow and
// that cut, a ring with the cloth's own colours, goes on as a round sleeve: straight to the elbow, round it, to a shoulder below the eyes.
constexpr float kRingAt = 5.6f, kElbowAt = 9.6f;   // inches from the glove along the forearm
struct Joint { P3 elbow, hand; bool ok; };   // in the eyes' space
struct Sum { P3 e, h; int en, hn; };
Joint g_joint[2];
Sum g_sum[2];
double g_readMs = 0;
int g_readN = 0;
P3 Eye(const P3& p, const D3DMATRIX& v) {
    return {p.x * v._11 + p.y * v._21 + p.z * v._31 + v._41, p.x * v._12 + p.y * v._22 + p.z * v._32 + v._42, p.x * v._13 + p.y * v._23 + p.z * v._33 + v._43};
}
void Put(P3& to, const P3& p) { to.x += p.x; to.y += p.y; to.z += p.z; }
bool Mean(const Sum& s, Joint& j) {
    if (!s.en || !s.hn) return false;
    j = {{s.e.x / s.en, s.e.y / s.en, s.e.z / s.en}, {s.h.x / s.hn, s.h.y / s.hn, s.h.z / s.hn}, true};
    return true;
}
D3DMATRIX Mul(const D3DMATRIX& a, const D3DMATRIX& b) {
    D3DMATRIX r{};
    for (int i = 0; i < 4; ++i) for (int j = 0; j < 4; ++j) for (int k = 0; k < 4; ++k) r.m[i][j] += a.m[i][k] * b.m[k][j];
    return r;
}
float Dot(const P3& a, const P3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
P3 Add(const P3& a, const P3& b, float k) { return {a.x + b.x * k, a.y + b.y * k, a.z + b.z * k}; }
P3 Unit(const P3& a) { const float l = std::sqrt(Dot(a, a)); return l > 1e-6f ? P3{a.x / l, a.y / l, a.z / l} : P3{0, 0, 1}; }
P3 Dir(const P3& p, const D3DMATRIX& m) { return {p.x * m._11 + p.y * m._21 + p.z * m._31, p.x * m._12 + p.y * m._22 + p.z * m._32, p.x * m._13 + p.y * m._23 + p.z * m._33}; }
bool Inverse(const D3DMATRIX& m, D3DMATRIX& o) {   // no perspective in it
    const float a = m._22 * m._33 - m._23 * m._32, b = m._23 * m._31 - m._21 * m._33, c = m._21 * m._32 - m._22 * m._31, det = m._11 * a + m._12 * b + m._13 * c;
    if (std::fabs(det) < 1e-9f) return false;
    const float k = 1 / det;
    o = {};
    o._11 = a * k; o._12 = (m._13 * m._32 - m._12 * m._33) * k; o._13 = (m._12 * m._23 - m._13 * m._22) * k;
    o._21 = b * k; o._22 = (m._11 * m._33 - m._13 * m._31) * k; o._23 = (m._13 * m._21 - m._11 * m._23) * k;
    o._31 = c * k; o._32 = (m._12 * m._31 - m._11 * m._32) * k; o._33 = (m._11 * m._22 - m._12 * m._21) * k;
    for (int i = 0; i < 3; ++i) o.m[3][i] = -(m._41 * o.m[0][i] + m._42 * o.m[1][i] + m._43 * o.m[2][i]);
    o._44 = 1;
    return true;
}
// a point turned with the smallest turn that takes the direction a to b
P3 Turn(const P3& p, const P3& a, const P3& b) {
    const P3 x{a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
    const float c = Dot(a, b), k = Dot(x, p) / std::max(1 + c, 0.05f);
    return {p.x * c + x.y * p.z - x.z * p.y + x.x * k, p.y * c + x.z * p.x - x.x * p.z + x.y * k, p.z * c + x.x * p.y - x.y * p.x + x.z * k};
}
struct Row { P3 at, along; float wide; };
constexpr int kRows = 10;
// the sleeve's middle line in the eyes' space. side: -1 left, 1 right; f: which way the picture looks along z
bool Spine(const Joint& j, float side, float f, P3& start, P3& a, Row (&r)[kRows]) {
    a = Add(j.elbow, j.hand, -1);
    if (!j.ok || Dot(a, a) < 4) return false;
    a = Unit(a);
    start = Add(j.hand, a, kRingAt);
    const P3 elbow = Add(j.hand, a, kElbowAt), shoulder{11 * side, -9, -3 * f};
    P3 b = Add(shoulder, elbow, -1);
    const float far_ = std::max(std::sqrt(Dot(b, b)), 6.0f);
    b = Unit(b);
    if (const float c = Dot(a, b); c < -0.45f) {   // not folded together tighter than that
        const P3 n = Unit(Add(b, a, -c));
        b = Unit({a.x * -0.45f + n.x * 0.893f, a.y * -0.45f + n.y * 0.893f, a.z * -0.45f + n.z * 0.893f});
    }
    constexpr float kBend = 3.4f;
    const P3 q0 = Add(elbow, a, -kBend), q2 = Add(elbow, b, kBend);
    static constexpr float kWide[6] = {1.0f, 1.03f, 1.06f, 1.08f, 1.08f, 1.07f};
    r[0] = {start, a, 1};
    for (int i = 0; i < 6; ++i) {
        const float t = i / 5.0f, u = 1 - t;
        r[1 + i].at = {u * u * q0.x + 2 * t * u * elbow.x + t * t * q2.x, u * u * q0.y + 2 * t * u * elbow.y + t * t * q2.y, u * u * q0.z + 2 * t * u * elbow.z + t * t * q2.z};
        r[1 + i].along = Unit({a.x * u + b.x * t, a.y * u + b.y * t, a.z * u + b.z * t});
        r[1 + i].wide = kWide[i];
    }
    r[7] = {Add(elbow, b, kBend + (far_ - kBend) * 0.5f), b, 1.1f};
    r[8] = {Add(elbow, b, far_), b, 1.15f};
    r[9] = {Add(elbow, b, far_ + 5), b, 1.2f};
    return true;
}
constexpr int kMostStrips = 40;
std::vector<Strip> g_shirt;
std::vector<P3> g_glove;
std::vector<Known> g_known;
IDirect3DIndexBuffer9* g_ib = nullptr;
enum { kIdle, kWanted, kCollecting, kFailed } g_state = kIdle;
int g_tries = 0;
DWORD g_seenAt = 0;
DWORD g_retryAt = 0;

bool Points(IDirect3DDevice9* d, INT base, UINT minIdx, UINT nv, std::vector<P3>& out) {
    IDirect3DVertexBuffer9* vb = nullptr;
    UINT off = 0, stride = 0;
    D3DMATRIX w;
    void* p = nullptr;
    bool ok = false;
    if (SUCCEEDED(d->GetStreamSource(0, &vb, &off, &stride)) && vb && stride >= 12 && SUCCEEDED(d->GetTransform(D3DTS_WORLD, &w))) {
        D3DVERTEXBUFFER_DESC desc{};
        vb->GetDesc(&desc);
        const size_t from = off + (size_t)(base + (INT)minIdx) * stride;
        if (from + (size_t)nv * stride <= desc.Size && SUCCEEDED(vb->Lock(0, 0, &p, D3DLOCK_READONLY)) && p) {
            for (UINT i = 0; i < nv; ++i) {
                const float* q = (const float*)((const uint8_t*)p + from + i * stride);
                out.push_back({q[0] * w._11 + q[1] * w._21 + q[2] * w._31 + w._41, q[0] * w._12 + q[1] * w._22 + q[2] * w._32 + w._42, q[0] * w._13 + q[1] * w._23 + q[2] * w._33 + w._43});
            }
            vb->Unlock();
            ok = true;
        }
    }
    if (vb) vb->Release();
    return ok;
}

// where a strip's elbow and hand points are now; the game has only just written them, so the card isn't to be waited for
struct Now { std::vector<uint8_t> ring[2]; D3DMATRIX toEye; UINT stride; };
bool Read(IDirect3DDevice9* d, INT base, UINT minIdx, const Known& k, const D3DMATRIX& v, Sum (&s)[2], Now& now) {
    IDirect3DVertexBuffer9* vb = nullptr;
    UINT off = 0, stride = 0;
    D3DMATRIX w;
    void* p = nullptr;
    bool ok = false;
    if (SUCCEEDED(d->GetStreamSource(0, &vb, &off, &stride)) && vb && stride >= 12 && SUCCEEDED(d->GetTransform(D3DTS_WORLD, &w))) {
        D3DVERTEXBUFFER_DESC desc{};
        vb->GetDesc(&desc);
        const size_t from = off + (size_t)(base + (INT)minIdx) * stride, n = (size_t)k.nv * stride;
        static bool told = false;
        if (!told) { told = true; Log("first person: the rider's points: usage %lX, pool %d, %u bytes each", desc.Usage, (int)desc.Pool, stride); }
        if (from + n <= desc.Size && SUCCEEDED(vb->Lock((UINT)from, (UINT)n, &p, D3DLOCK_READONLY | D3DLOCK_NOSYSLOCK | (desc.Usage & D3DUSAGE_DYNAMIC ? D3DLOCK_NOOVERWRITE : 0))) && p) {
            const D3DMATRIX m = now.toEye = Mul(w, v);
            now.stride = stride;
            for (int side = 0; side < 2; ++side) {
                for (uint16_t i : k.elbow[side]) { P3 q; std::copy_n((const float*)((const uint8_t*)p + i * stride), 3, &q.x); Put(s[side].e, Eye(q, m)); ++s[side].en; }
                for (uint16_t i : k.hand[side]) { P3 q; std::copy_n((const float*)((const uint8_t*)p + i * stride), 3, &q.x); Put(s[side].h, Eye(q, m)); ++s[side].hn; }
                now.ring[side].resize(k.ring[side].size() * stride);
                for (size_t i = 0; i < k.ring[side].size(); ++i) std::memcpy(&now.ring[side][i * stride], (const uint8_t*)p + k.ring[side][i] * stride, stride);
            }
            vb->Unlock();
            ok = true;
        }
    }
    if (vb) vb->Release();
    return ok;
}

// where normal and texture coordinates are in a point (-1: none)
void Layout(IDirect3DDevice9* d, UINT stride, int& normal, int& uv) {
    normal = uv = -1;
    DWORD fvf = 0;
    if (SUCCEEDED(d->GetFVF(&fvf)) && fvf && (fvf & D3DFVF_POSITION_MASK) == D3DFVF_XYZ) {
        int o = 12;
        if (fvf & D3DFVF_NORMAL) { normal = o; o += 12; }
        for (DWORD x : {D3DFVF_PSIZE, D3DFVF_DIFFUSE, D3DFVF_SPECULAR}) if (fvf & x) o += 4;
        if (fvf & D3DFVF_TEXCOUNT_MASK) uv = o;
    } else {
        IDirect3DVertexDeclaration9* vd = nullptr;
        D3DVERTEXELEMENT9 e[MAXD3DDECLLENGTH + 1];
        UINT n = 0;
        if (SUCCEEDED(d->GetVertexDeclaration(&vd)) && vd && SUCCEEDED(vd->GetDeclaration(e, &n)))
            for (UINT i = 0; i < n && e[i].Stream != 0xFF; ++i) {
                if (e[i].Usage == D3DDECLUSAGE_NORMAL && e[i].Type == D3DDECLTYPE_FLOAT3) normal = e[i].Offset;
                if (e[i].Usage == D3DDECLUSAGE_TEXCOORD && !e[i].UsageIndex && e[i].Type == D3DDECLTYPE_FLOAT2) uv = e[i].Offset;
            }
        if (vd) vd->Release();
    }
    if (normal + 12 > (int)stride) normal = -1;
    if (uv + 8 > (int)stride) uv = -1;
    static bool told = false;
    if (!told) { told = true; Log("first person: point layout: FVF %lX, normal at %d, texture at %d", fvf, normal, uv); }
}

// the sleeve from the ring on, with the strip's own states and texture
void Sleeve(IDirect3DDevice9* d, const Known& k, int h, const Now& now, const P3& start, const P3& a, const Row (&r)[kRows]) {
    const UINT st = now.stride;
    D3DMATRIX back;
    if (k.seg[h].empty() || now.ring[h].empty() || st < 12 || st > 64 || !Inverse(now.toEye, back)) return;
    int nAt = -1, uvAt = -1;
    Layout(d, st, nAt, uvAt);
    static std::vector<uint8_t> v;     // the game's thread only
    static std::vector<uint16_t> idx;
    const size_t segs = k.seg[h].size();
    v.resize(segs * 2 * kRows * st);
    idx.clear();
    size_t at = 0;
    for (const Seg& s : k.seg[h]) {
        const uint16_t first = (uint16_t)at;
        for (int e = 0; e < 2; ++e) {
            uint8_t point[64];
            const uint8_t *pa = &now.ring[h][s.a[e] * st], *pb = &now.ring[h][s.b[e] * st];
            std::memcpy(point, pa, st);
            auto mix = [&](int o, int n) { for (int i = 0; i < n; ++i) { float x, y; std::memcpy(&x, pa + o + i * 4, 4); std::memcpy(&y, pb + o + i * 4, 4); x += (y - x) * s.w[e]; std::memcpy(point + o + i * 4, &x, 4); } };
            mix(0, 3);
            if (nAt >= 0) mix(nAt, 3);
            if (uvAt >= 0) mix(uvAt, 2);
            P3 p, n{0, 0, 0};
            std::memcpy(&p, point, 12);
            if (nAt >= 0) std::memcpy(&n, point + nAt, 12);
            p = Add(Eye(p, now.toEye), start, -1);
            n = Dir(n, now.toEye);
            for (int i = 0; i < kRows; ++i, ++at) {
                P3 q = i ? Turn(p, a, r[i].along) : p, m = i ? Turn(n, a, r[i].along) : n;
                q = Eye(Add(r[i].at, q, r[i].wide), back);
                m = Unit(Dir(m, back));
                std::memcpy(point, &q, 12);
                if (nAt >= 0) std::memcpy(point + nAt, &m, 12);
                std::memcpy(&v[at * st], point, st);
            }
        }
        for (int i = 0; i + 1 < kRows; ++i) {
            const uint16_t p0 = (uint16_t)(first + i), p1 = (uint16_t)(p0 + 1), q0 = (uint16_t)(p0 + kRows), q1 = (uint16_t)(q0 + 1);
            for (uint16_t x : {p0, p1, q1, p0, q1, q0}) idx.push_back(x);
        }
    }
    IDirect3DVertexBuffer9* vb = nullptr;
    UINT off = 0, stride = 0;
    d->GetStreamSource(0, &vb, &off, &stride);
    d->DrawIndexedPrimitiveUP(D3DPT_TRIANGLELIST, 0, (UINT)at, (UINT)idx.size() / 3, idx.data(), D3DFMT_INDEX16, v.data(), st);
    d->SetStreamSource(0, vb, off, stride);
    if (vb) vb->Release();
}

bool Triangles(IDirect3DDevice9* d, D3DPRIMITIVETYPE t, UINT minIdx, UINT nv, UINT start, UINT prims, std::vector<uint16_t>& out) {
    if (t != D3DPT_TRIANGLESTRIP && t != D3DPT_TRIANGLELIST) return false;
    IDirect3DIndexBuffer9* ib = nullptr;
    D3DINDEXBUFFER_DESC desc{};
    void* p = nullptr;
    const UINT n = t == D3DPT_TRIANGLESTRIP ? prims + 2 : prims * 3;
    bool ok = false;
    if (SUCCEEDED(d->GetIndices(&ib)) && ib && SUCCEEDED(ib->GetDesc(&desc)) && desc.Format == D3DFMT_INDEX16 && (start + n) * 2 <= desc.Size &&
        SUCCEEDED(ib->Lock(0, 0, &p, D3DLOCK_READONLY)) && p) {
        const uint16_t* q = (const uint16_t*)p + start;
        for (UINT i = 0; i < prims; ++i) {
            const uint16_t* k = q + (t == D3DPT_TRIANGLESTRIP ? i : i * 3);
            int a = k[0] - (int)minIdx, b = k[1] - (int)minIdx, c = k[2] - (int)minIdx;
            if (a == b || b == c || a == c || std::min({a, b, c}) < 0 || std::max({a, b, c}) >= (int)nv) continue;
            if (t == D3DPT_TRIANGLESTRIP && (i & 1)) std::swap(a, b);
            for (int x : {a, b, c}) out.push_back((uint16_t)x);
        }
        ib->Unlock();
        ok = true;
    }
    if (ib) ib->Release();
    return ok;
}

bool WorkOut(IDirect3DDevice9* d) {
    if (g_shirt.empty() || g_glove.size() < 20) return false;
    // one net out of all strips: points in the same place are one
    std::map<std::tuple<int, int, int>, int> at;
    std::vector<P3> pos;
    std::vector<std::vector<int>> node(g_shirt.size());
    for (size_t s = 0; s < g_shirt.size(); ++s)
        for (const P3& p : g_shirt[s].v) {
            const auto [it, fresh] = at.try_emplace({(int)std::lround(p.x * 20), (int)std::lround(p.y * 20), (int)std::lround(p.z * 20)}, (int)pos.size());
            if (fresh) pos.push_back(p);
            node[s].push_back(it->second);
        }
    std::vector<std::vector<std::pair<int, float>>> to(pos.size());
    for (size_t s = 0; s < g_shirt.size(); ++s)
        for (size_t i = 0; i + 2 < g_shirt[s].tri.size(); i += 3)
            for (int e = 0; e < 3; ++e) {
                const int a = node[s][g_shirt[s].tri[i + e]], b = node[s][g_shirt[s].tri[i + (e + 1) % 3]];
                const float l = std::sqrt(Dist2(pos[a], pos[b]));
                to[a].push_back({b, l}); to[b].push_back({a, l});
            }
    // how far from the gloves, along the cloth, and from which of the two
    D3DMATRIX v;
    d->GetTransform(D3DTS_VIEW, &v);
    std::vector<float> far_(pos.size(), 1e9f);
    std::vector<int> side(pos.size(), 0);
    using E = std::pair<float, int>;
    std::priority_queue<E, std::vector<E>, std::greater<E>> q;
    for (size_t i = 0; i < pos.size(); ++i)
        for (const P3& g : g_glove) if (Dist2(pos[i], g) < 1.0f) { far_[i] = 0; side[i] = Eye(g, v).x < 0 ? 0 : 1; q.push({0.0f, (int)i}); break; }
    while (!q.empty()) {
        const auto [c, n] = q.top();
        q.pop();
        if (c > far_[n]) continue;
        for (const auto& [m, l] : to[n]) if (c + l < far_[m]) { far_[m] = c + l; side[m] = side[n]; q.push({c + l, m}); }
    }
    std::vector<uint16_t> all;
    std::vector<Known> known;
    UINT fore = 0;
    Sum sum[2] = {};
    for (size_t s = 0; s < g_shirt.size(); ++s) {
        const Strip& st = g_shirt[s];
        Known k{};
        k.ib = st.ib; k.nv = st.nv; k.prims = st.prims; k.start = st.start;
        for (int h = 0; h < 2; ++h) {
            k.fore[h] = (UINT)all.size();
            for (size_t i = 0; i + 2 < st.tri.size(); i += 3) {
                const int a = node[s][st.tri[i]], b = node[s][st.tri[i + 1]], c = node[s][st.tri[i + 2]];
                if (side[a] == h && std::max({far_[a], far_[b], far_[c]}) <= 10.5f) all.insert(all.end(), st.tri.begin() + i, st.tri.begin() + i + 3);
            }
            k.foreN[h] = ((UINT)all.size() - k.fore[h]) / 3;
            fore += k.foreN[h];
        }
        for (size_t i = 0; i < st.v.size(); ++i) {
            const int n = node[s][i], h = side[n];
            if (far_[n] >= 6 && far_[n] <= 9) { k.elbow[h].push_back((uint16_t)i); Put(sum[h].e, Eye(st.v[i], v)); ++sum[h].en; }
            if (far_[n] < 1) { k.hand[h].push_back((uint16_t)i); Put(sum[h].h, Eye(st.v[i], v)); ++sum[h].hn; }
        }
        known.push_back(std::move(k));
    }
    if (fore < 12 || all.empty()) return false;
    UINT ringN = 0;
    for (int h = 0; h < 2; ++h) {
        g_joint[h].ok = false;
        if (!Mean(sum[h], g_joint[h])) continue;
        const Joint& j = g_joint[h];
        const P3 a = Unit(Add(j.elbow, j.hand, -1));
        for (size_t s = 0; s < g_shirt.size(); ++s) {
            const Strip& st = g_shirt[s];
            Known& k = known[s];
            std::map<uint16_t, uint16_t> where;
            auto use = [&](uint16_t i) { const auto [it, fresh] = where.try_emplace(i, (uint16_t)k.ring[h].size()); if (fresh) k.ring[h].push_back(i); return it->second; };
            for (size_t i = 0; i + 2 < st.tri.size(); i += 3) {
                const uint16_t* t3 = &st.tri[i];
                float off[3];
                bool arm = true;
                for (int e = 0; e < 3; ++e) {
                    const int n = node[s][t3[e]];
                    arm = arm && side[n] == h && far_[n] <= 13;
                    off[e] = Dot(Add(Eye(st.v[t3[e]], v), j.hand, -1), a) - kRingAt;
                }
                if (!arm) continue;
                Seg g{};
                int got = 0;
                for (int e = 0; e < 3; ++e) {   // the way the triangle is turned: in over the first point, out over the second
                    const int f = (e + 1) % 3;
                    if ((off[e] < 0) == (off[f] < 0)) continue;
                    const int which = off[e] < 0 ? 0 : 1;
                    g.a[which] = use(t3[e]); g.b[which] = use(t3[f]);
                    g.w[which] = off[e] / (off[e] - off[f]);
                    ++got;
                }
                if (got == 2) k.seg[h].push_back(g);
            }
            ringN += (UINT)k.seg[h].size();
        }
    }
    if (g_ib) g_ib->Release();
    g_ib = nullptr;
    void* p = nullptr;
    if (FAILED(d->CreateIndexBuffer((UINT)all.size() * 2, D3DUSAGE_WRITEONLY, D3DFMT_INDEX16, D3DPOOL_DEFAULT, &g_ib, nullptr)) || !g_ib || FAILED(g_ib->Lock(0, 0, &p, 0)) || !p) {
        if (g_ib) g_ib->Release();
        g_ib = nullptr;
        return false;
    }
    std::copy(all.begin(), all.end(), (uint16_t*)p);
    g_ib->Unlock();
    g_known = std::move(known);
    Log("first person: the arms are %u of the shirt's triangles (%u strips, %u points, gloves %u), the rings %u pieces", fore, (unsigned)g_shirt.size(), (unsigned)pos.size(), (unsigned)g_glove.size(), ringN);
    return true;
}
}  // namespace

DWORD ArmsSeenAt() { return g_seenAt; }
void ArmsForget() { g_known.clear(); g_state = kIdle; g_tries = 0; }
void ArmsRelease() {
    if (g_ib) g_ib->Release();
    g_ib = nullptr;
    ArmsForget();
}

void ArmsWorldBegin(bool firstPerson) {
    g_shirt.clear();
    g_glove.clear();
    g_sum[0] = g_sum[1] = {};
    if (g_state == kFailed && GetTickCount() > g_retryAt && g_tries < 5) g_state = kIdle;
    if (g_state == kWanted) g_state = firstPerson ? kCollecting : kIdle;
}

void ArmsGloves(IDirect3DDevice9* d, D3DPRIMITIVETYPE, INT base, UINT minIdx, UINT nv, UINT, UINT) {
    g_seenAt = GetTickCount();
    if (g_state == kCollecting && nv < 4000) Points(d, base, minIdx, nv, g_glove);
}

Arms ArmsShirt(IDirect3DDevice9* d, ArmsDraw_t draw, D3DPRIMITIVETYPE t, INT base, UINT minIdx, UINT nv, UINT start, UINT prims) {
    IDirect3DIndexBuffer9* ib = nullptr;
    if (FAILED(d->GetIndices(&ib)) || !ib) return Arms::Unknown;
    ib->Release();   // the game holds it
    if (g_state == kCollecting) {
        Strip s{ib, nv, prims, start};
        if (g_shirt.size() < kMostStrips && nv < 4000 && Points(d, base, minIdx, nv, s.v) && Triangles(d, t, minIdx, nv, start, prims, s.tri)) g_shirt.push_back(std::move(s));
        return Arms::Done;   // a frame without arms, once
    }
    if (g_state == kFailed) return Arms::Unknown;
    for (const Known& k : g_known) {
        if (k.ib != ib || k.nv != nv || k.prims != prims || k.start != start) continue;
        if (!g_ib) break;
        if (!k.foreN[0] && !k.foreN[1]) return Arms::Done;   // the trunk
        d->SetIndices(g_ib);
        const INT b = base + (INT)minIdx;
        D3DMATRIX v, p;
        d->GetTransform(D3DTS_VIEW, &v);
        d->GetTransform(D3DTS_PROJECTION, &p);
        const float f = p._34 < 0 ? -1.0f : 1.0f;
        Sum now[2] = {};
        LARGE_INTEGER t0, t1, hz;
        QueryPerformanceCounter(&t0);
        static Now points;   // the game's thread only
        const bool read = Read(d, base, minIdx, k, v, now, points);
        QueryPerformanceCounter(&t1);
        QueryPerformanceFrequency(&hz);
        g_readMs += (t1.QuadPart - t0.QuadPart) * 1000.0 / hz.QuadPart;
        ++g_readN;
        for (int h = 0; h < 2; ++h) {
            Put(g_sum[h].e, now[h].e); Put(g_sum[h].h, now[h].h); g_sum[h].en += now[h].en; g_sum[h].hn += now[h].hn;
            if (!k.foreN[h]) continue;
            P3 from, a;
            Row rows[kRows];
            // elbow and hand as in the last frame, the same for all strips
            if (!read || !Spine(g_joint[h], h ? 1.0f : -1.0f, f, from, a, rows)) {
                draw(d, D3DPT_TRIANGLELIST, b, 0, nv, k.fore[h], k.foreN[h]);
                continue;
            }
            float end = kRingAt;   // the forearm as far as its ring goes now
            for (size_t i = 0; i < k.seg[h].size(); ++i) for (int e = 0; e < 2; ++e) {
                const Seg& s = k.seg[h][i];
                P3 pa, pb;
                std::memcpy(&pa, &points.ring[h][s.a[e] * points.stride], 12);
                std::memcpy(&pb, &points.ring[h][s.b[e] * points.stride], 12);
                end = std::max(end, Dot(Add(Eye(Add(pa, Add(pb, pa, -1), s.w[e]), points.toEye), g_joint[h].hand, -1), a));
            }
            float c[4];   // planes are given in the world
            const float d0 = Dot(a, g_joint[h].hand) + std::min(end, kRingAt + 1.5f) + 0.05f;
            for (int i = 0; i < 4; ++i) c[i] = -(v.m[i][0] * a.x + v.m[i][1] * a.y + v.m[i][2] * a.z) + v.m[i][3] * d0;
            d->SetClipPlane(0, c);
            d->SetRenderState(D3DRS_CLIPPLANEENABLE, 1);
            draw(d, D3DPT_TRIANGLELIST, b, 0, nv, k.fore[h], k.foreN[h]);
            const float pl[4] = {v._13 * f, v._23 * f, v._33 * f, v._43 * f - 1.0f};   // not right at the eyes
            d->SetClipPlane(0, pl);
            Sleeve(d, k, h, points, from, a, rows);
            d->SetRenderState(D3DRS_CLIPPLANEENABLE, 0);
            d->SetIndices(g_ib);
        }
        d->SetIndices(ib);
        return Arms::Done;
    }
    g_state = kWanted;   // a strip not seen before: all of them again in the next frame
    return Arms::Done;
}

void ArmsWorldEnd(IDirect3DDevice9* d) {
    if (g_state != kCollecting) {
        for (int h = 0; h < 2; ++h) if (g_sum[h].en) Mean(g_sum[h], g_joint[h]);
        static DWORD at = 0;
        if (g_test.on && g_readN && GetTickCount() - at > 5000) {
            at = GetTickCount();
            const Joint* j = g_joint;
            Log("arms test: %.3f ms a read, elbows %.1f %.1f %.1f and %.1f %.1f %.1f, hands %.1f %.1f %.1f and %.1f %.1f %.1f", g_readMs / g_readN, j[0].elbow.x, j[0].elbow.y, j[0].elbow.z, j[1].elbow.x, j[1].elbow.y,
                j[1].elbow.z, j[0].hand.x, j[0].hand.y, j[0].hand.z, j[1].hand.x, j[1].hand.y, j[1].hand.z);
            g_readMs = 0;
            g_readN = 0;
        }
        return;
    }
    if (WorkOut(d)) { g_state = kIdle; g_tries = 0; }
    else {
        ++g_tries;
        g_state = kFailed;
        g_retryAt = GetTickCount() + 2000;
        Log("first person: the arms couldn't be told from the body (%u strips, gloves %u points), try %d", (unsigned)g_shirt.size(), (unsigned)g_glove.size(), g_tries);
    }
    g_shirt.clear();
    g_glove.clear();
}
