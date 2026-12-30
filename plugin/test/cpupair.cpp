// Which of the game's two busiest threads run at the same moment, inside Present and outside it, and how busy the graphics card is meanwhile:
// cpupair <seconds> <address of g_bmtxInPresent in BetterMTX.asi, hex, from its map>. For tests only.
#include <windows.h>
#include <psapi.h>
#include <tlhelp32.h>
#include <winternl.h>
#include <d3dkmthk.h>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <vector>
int main(int argc, char** argv) {
    if (argc < 3) return 1;
    const double seconds = atof(argv[1]);
    const DWORD rva = strtoul(argv[2], nullptr, 16);
    DWORD pid = 0;
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS | TH32CS_SNAPTHREAD, 0);
    PROCESSENTRY32 pe{sizeof pe};
    for (BOOL ok = Process32First(snap, &pe); ok; ok = Process32Next(snap, &pe)) if (!_stricmp(pe.szExeFile, "MTX.exe") && pe.cntThreads) pid = pe.th32ProcessID;
    HANDLE proc = OpenProcess(PROCESS_VM_READ | PROCESS_QUERY_INFORMATION, FALSE, pid);
    if (!proc) { puts("no game"); return 1; }
    HMODULE mods[512]; DWORD bytes = 0, base = 0;
    EnumProcessModules(proc, mods, sizeof mods, &bytes);
    for (DWORD i = 0; i < bytes / sizeof *mods; ++i) { char n[260] = ""; GetModuleBaseNameA(proc, mods[i], n, 260); if (!_stricmp(n, "BetterMTX.asi")) base = (DWORD)(ULONG_PTR)mods[i]; }
    struct T { HANDLE h; DWORD id; ULONG64 a, b; };
    std::vector<T> ts;
    THREADENTRY32 te{sizeof te};
    for (BOOL ok = Thread32First(snap, &te); ok; ok = Thread32Next(snap, &te)) if (te.th32OwnerProcessID == pid)
        if (HANDLE h = OpenThread(THREAD_QUERY_INFORMATION, FALSE, te.th32ThreadID)) { T t{h, te.th32ThreadID}; QueryThreadCycleTime(h, &t.a); ts.push_back(t); }
    Sleep(2000);
    for (T& t : ts) QueryThreadCycleTime(t.h, &t.b);
    std::sort(ts.begin(), ts.end(), [](const T& x, const T& y) { return x.b - x.a > y.b - y.a; });
    if (ts.size() < 2) return 1;
    // the card
    D3DKMT_ENUMADAPTERS2 ea{};
    D3DKMTEnumAdapters2(&ea);
    std::vector<D3DKMT_ADAPTERINFO> ad(ea.NumAdapters);
    ea.pAdapters = ad.data();
    D3DKMTEnumAdapters2(&ea);
    auto card = [&](const LUID& l, bool mine) {
        D3DKMT_QUERYSTATISTICS q{};
        q.Type = mine ? D3DKMT_QUERYSTATISTICS_PROCESS_NODE : D3DKMT_QUERYSTATISTICS_NODE;
        q.AdapterLuid = l; q.hProcess = proc;
        if (mine) q.QueryProcessNode.NodeId = 0; else q.QueryNode.NodeId = 0;
        if (D3DKMTQueryStatistics(&q)) return (LONGLONG)-1;
        return mine ? q.QueryResult.ProcessNodeInformation.RunningTime.QuadPart : q.QueryResult.NodeInformation.GlobalInformation.RunningTime.QuadPart;
    };
    std::vector<LONGLONG> g0, g1;
    for (UINT i = 0; i < ea.NumAdapters; ++i) { g0.push_back(card(ad[i].AdapterLuid, true)); g1.push_back(card(ad[i].AdapterLuid, false)); }
    LARGE_INTEGER f, t0, t, n;
    QueryPerformanceFrequency(&f); QueryPerformanceCounter(&t0);
    t = t0;
    struct R { double dt; ULONG64 a, b; int in; };
    std::vector<R> rows;
    ULONG64 a = 0, b = 0;
    QueryThreadCycleTime(ts[0].h, &a); QueryThreadCycleTime(ts[1].h, &b);
    int frames = 0, was = 0;
    while ((t.QuadPart - t0.QuadPart) < seconds * f.QuadPart) {
        do { YieldProcessor(); QueryPerformanceCounter(&n); } while (n.QuadPart - t.QuadPart < f.QuadPart / 4000);
        ULONG64 a2, b2; int in = 0;
        QueryThreadCycleTime(ts[0].h, &a2); QueryThreadCycleTime(ts[1].h, &b2);
        ReadProcessMemory(proc, (void*)(ULONG_PTR)(base + rva), &in, 4, nullptr);
        rows.push_back({double(n.QuadPart - t.QuadPart) / f.QuadPart, a2 - a, b2 - b, in});
        if (in && !was) ++frames;
        was = in; a = a2; b = b2; t = n;
    }
    const double all = double(t.QuadPart - t0.QuadPart) / f.QuadPart;
    std::vector<double> r;
    for (const R& q : rows) r.push_back(q.a / q.dt);
    std::sort(r.begin(), r.end());
    const double full = r[r.size() * 9 / 10];
    double s[2][2][2] = {}, w[2] = {};
    for (const R& q : rows) { s[q.in != 0][q.a > 0.5 * full * q.dt][q.b > 0.5 * full * q.dt] += q.dt; w[q.in != 0] += q.dt; }
    printf("%d frames, %.2f ms each\n", frames, all * 1000 / std::max(frames, 1));
    for (int i = 0; i < 2; ++i) printf("%s %5.2f ms a frame: both %4.1f, main alone %4.1f, second alone %4.1f, neither %4.1f\n", i ? "in Present    " : "before Present", w[i] * 1000 / std::max(frames, 1),
        s[i][1][1] * 1000 / std::max(frames, 1), s[i][1][0] * 1000 / std::max(frames, 1), s[i][0][1] * 1000 / std::max(frames, 1), s[i][0][0] * 1000 / std::max(frames, 1));
    for (UINT i = 0; i < ea.NumAdapters; ++i) { const LONGLONG p = card(ad[i].AdapterLuid, true) - g0[i], g = card(ad[i].AdapterLuid, false) - g1[i]; if (g > 0) printf("card %u: %.1f %% busy, the game %.1f %% (%.2f ms a frame)\n", i, g / 1e5 / all, p / 1e5 / all, p / 1e4 / std::max(frames, 1)); }
}
