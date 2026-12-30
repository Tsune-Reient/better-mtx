#include "gpu_prof.h"

#include <windows.h>
#include <d3d9.h>

#include <algorithm>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "log.h"
#include "test.h"

namespace {
constexpr int kMarks = 110;
struct Frame {
    IDirect3DQuery9 *dis = nullptr, *freq = nullptr, *q[kMarks] = {};
    const char* name[kMarks] = {};
    int n = 0, no = 0;
    bool pending = false, old = false;   // old: drawn the old way (cpuab)
};
Frame g_f[5];
int g_at = 0;
bool g_open = false;
int g_no = 0;
struct Ends { int no = -1; UINT64 first = 0, last = 0, hz = 0; } g_ends[16];   // each frame's first and last mark: what lies between two frames (Present)
std::map<std::string, std::vector<float>> g_ms, g_was;   // g_was: the old way's
DWORD g_told = 0;

void Issue(IDirect3DDevice9* d, Frame& f, const char* name) {
    if (f.n >= kMarks) return;
    if (!f.q[f.n] && FAILED(d->CreateQuery(D3DQUERYTYPE_TIMESTAMP, &f.q[f.n]))) { f.q[f.n] = nullptr; return; }
    f.q[f.n]->Issue(D3DISSUE_END);
    f.name[f.n++] = name;
}
void Read() {
    for (Frame& f : g_f) {
        if (!f.pending) continue;
        BOOL dis = TRUE;
        UINT64 hz = 0, t[kMarks] = {};
        if (f.dis->GetData(&dis, sizeof dis, 0) != S_OK || f.freq->GetData(&hz, sizeof hz, 0) != S_OK) continue;
        bool all = true;
        for (int i = 0; i < f.n && all; ++i) all = f.q[i]->GetData(&t[i], 8, 0) == S_OK;
        if (!all) continue;
        f.pending = false;
        if (dis || !hz) continue;
        std::map<std::string, float> sum;
        for (int i = 1; i < f.n; ++i) if (t[i] >= t[i - 1]) sum[f.name[i]] += (float)((double)(t[i] - t[i - 1]) * 1000.0 / (double)hz);
        if (f.n > 1) sum["~ whole frame"] = (float)((double)(t[f.n - 1] - t[0]) * 1000.0 / (double)hz);
        if (f.n > 1) {
            g_ends[f.no & 15] = {f.no, t[0], t[f.n - 1], hz};
            const Ends& a = g_ends[(f.no - 1) & 15];
            if (a.no == f.no - 1 && t[0] >= a.last) { sum["~ from a frame's end to the next one's start (Present)"] = (float)((double)(t[0] - a.last) * 1000.0 / (double)hz); sum["~ from a frame's start to the next one's"] = (float)((double)(t[0] - a.first) * 1000.0 / (double)hz); }
        }
        for (auto& [k, v] : sum) (f.old ? g_was : g_ms)[k].push_back(v);
    }
}
}  // namespace

void ProfMark(IDirect3DDevice9* d, const char* name) {
    if (!g_test.on || !g_test.prof || !d) return;
    Frame& f = g_f[g_at];
    if (!g_open) {
        Read();
        if (f.pending) return;
        if (!f.dis && (FAILED(d->CreateQuery(D3DQUERYTYPE_TIMESTAMPDISJOINT, &f.dis)) || FAILED(d->CreateQuery(D3DQUERYTYPE_TIMESTAMPFREQ, &f.freq)))) { g_test.prof = 0; return; }
        f.n = 0;
        f.no = ++g_no;
        f.old = g_test.old || (g_test.offAB && g_test.off);
        f.dis->Issue(D3DISSUE_BEGIN);
        g_open = true;
    }
    Issue(d, f, name);
}
void ProfFrame(IDirect3DDevice9* d) {
    if (!g_test.on || !g_test.prof || !g_open) return;
    Frame& f = g_f[g_at];
    ProfMark(d, "the 2D");
    f.dis->Issue(D3DISSUE_END);
    f.freq->Issue(D3DISSUE_END);
    f.pending = true;
    g_open = false;
    g_at = (g_at + 1) % 5;
    if (!g_told) g_told = GetTickCount();
    if (GetTickCount() - g_told < (DWORD)g_test.prof * 1000) return;
    g_told = GetTickCount();
    // each by a lower quarter: another program's work in the middle of a pass counts into it now and then
    std::vector<std::pair<float, std::string>> v;
    float all = 0;
    for (auto& [k, x] : g_ms) {
        if (x.size() < 10) continue;
        std::sort(x.begin(), x.end());
        const float q = x[x.size() / 4];
        v.push_back({q, k});
        if (k[0] != '~') all += q;
        char b[160];
        sprintf_s(b, "%-44s %.3f ms (middle %.3f, %d times)", k.c_str(), q, x[x.size() / 2], (int)x.size());
        if (auto& y = g_was[k]; y.size() >= 10) {
            std::sort(y.begin(), y.end());
            sprintf_s(b, "%-30s %.3f ms (middle %.3f) | the old way %.3f (%.3f) | saved %.3f (%.3f)", k.c_str(), q, x[x.size() / 2], y[y.size() / 4], y[y.size() / 2], y[y.size() / 4] - q, y[y.size() / 2] - x[x.size() / 2]);
        }
        v.back().second = b;
    }
    std::sort(v.begin(), v.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    Log("prof: ---- %.2f ms in all", all);
    for (const auto& e : v) Log("prof: %s", e.second.c_str());
    g_ms.clear();
    g_was.clear();
}
void ProfRelease() {
    for (Frame& f : g_f) {
        if (f.dis) f.dis->Release();
        if (f.freq) f.freq->Release();
        for (IDirect3DQuery9* q : f.q) if (q) q->Release();
        f = Frame{};
    }
    g_open = false;
}
