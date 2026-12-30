// Faster world drawing, the picture the same (measured in a race with eight riders at Boggstown, 2026-12-29: the graphics card busy 96 % of the time).
//
// 0x5BCA30 (scene, flags, view) draws one scene. With flag 1 its solid meshes (list [scene+0x1C], the first [scene+0x2C]): what is in view and at most
// 600 in away is drawn while it looks for it, the rest afterwards from the list at 0x770C50, all in the order of their materials (0x5BDFB0: draw order
// [material+0x24], shader, material). [mesh+0x70] is then how near the mesh comes to the camera. Every mesh goes through 0x5B6040, which sets the
// material up (0x5B2980) whatever the one before it had.
// Sorting the solid meshes near to far was tried: the ground is shaded once a pixel already (48 % of the picture either way).
//  * A mesh with the same material as the one before doesn't set it up again.
//  * The meshes' headers lie all over the memory: they are fetched ahead, or the processor waits for each.
#include "world_draw.h"

#include <intrin.h>

#include <algorithm>
#include <cstring>
#include <vector>

#include "log.h"
#include "terrain.h"
#include "test.h"

namespace {

constexpr uintptr_t kPass = 0x5BCA30, kSetUp = 0x5B6111;

const uint8_t* g_material = nullptr;   // set up last in this pass
uint32_t g_materialState = 0;
int g_same = 0, g_other = 0;    // tests

void __cdecl PassBegins(const uint8_t* scene, uint32_t flags) {
    g_material = nullptr;
    if (!scene || scene[0x40] || TestOld(kOldFetch)) return;
    const uint8_t* const* list = *(const uint8_t* const* const*)(scene + 0x1C);
    const int all = *(const int*)(scene + 0x20), solid = *(const int*)(scene + 0x2C);
    if (!list || all <= 0 || solid < 0 || solid > all) return;
    const int from = flags & 1 ? 0 : solid, to = flags & 2 ? all : solid;
    for (int i = from; i < to; ++i) _mm_prefetch((const char*)list[i], _MM_HINT_T0);
}

void __fastcall SetUp(const uint8_t* material) {   // 0x5B6111, for 0x5B2980
    // a material forced on everything, or another way of blending: always
    const bool plain = !*(const uint32_t*)0x7658BC && !*(const uint32_t*)0x7658B8 && !*(const uint32_t*)0x7658C0;
    const uint32_t state = *(const uint32_t*)0x7657FC;
    if (plain && material == g_material && state == g_materialState && !TestOld(kOldMaterial)) { ++g_same; return; }
    ++g_other;
    ((void(__fastcall*)(const uint8_t*))0x5B2980)(material);
    g_material = plain ? material : nullptr;
    g_materialState = *(const uint32_t*)0x7657FC;
}

uintptr_t g_passOn = kPass + 7;
__declspec(naked) void EnterStub() {
    __asm {
        pushad
        mov eax, [esp + 36]
        mov ecx, [esp + 40]
        push ecx
        push eax
        call PassBegins
        add esp, 8
        popad
        sub esp, 0x14
        mov edx, [esp + 0x1C]
        jmp dword ptr [g_passOn]
    }
}
void Write(uintptr_t at, const void* p, size_t n) {
    DWORD old;
    VirtualProtect((void*)at, n, PAGE_EXECUTE_READWRITE, &old);
    std::memcpy((void*)at, p, n);
    VirtualProtect((void*)at, n, old, &old);
    FlushInstructionCache(GetCurrentProcess(), (void*)at, n);
}
void Branch(uintptr_t at, uint8_t op, const void* to, size_t n) {
    uint8_t b[16];
    std::memset(b, 0x90, sizeof b);
    b[0] = op;
    const int32_t rel = (int32_t)((uintptr_t)to - (at + 5));
    std::memcpy(b + 1, &rel, 4);
    Write(at, b, n);
}

// ---- tests: pixels shaded ----------------------------------------------------------------------------------------------
struct Query { IDirect3DQuery9* q; int kind; };
std::vector<Query> g_queries;
size_t g_used = 0;
bool g_counting = false;
int g_wait = 0;

}  // namespace

bool OverBegin(IDirect3DDevice9* d, int kind) {
    if (!g_counting) return false;
    if (g_used == g_queries.size()) {
        IDirect3DQuery9* q = nullptr;
        if (g_queries.size() >= 6000 || FAILED(d->CreateQuery(D3DQUERYTYPE_OCCLUSION, &q))) return false;
        g_queries.push_back({q, 0});
    }
    g_queries[g_used].kind = kind;
    g_queries[g_used].q->Issue(D3DISSUE_BEGIN);
    return true;
}
void OverEnd() { g_queries[g_used++].q->Issue(D3DISSUE_END); }
void OverFrame(IDirect3DDevice9* d) {
    if (!g_test.on || !g_test.over || !d) return;
    if (g_counting) { g_counting = false; g_wait = 6; return; }
    static int n = 0;
    static double sum[2][kOverKinds] = {};
    static int sums[2] = {};
    static bool was = false;
    if (g_wait && !--g_wait && g_used) {
        double px[kOverKinds] = {};
        for (size_t i = 0; i < g_used; ++i) { DWORD c = 0; while (g_queries[i].q->GetData(&c, 4, D3DGETDATA_FLUSH) == S_FALSE) Sleep(0); px[g_queries[i].kind] += c; }
        D3DVIEWPORT9 vp{};
        d->GetViewport(&vp);
        const double all = std::max(1.0, (double)vp.Width * vp.Height) / 100;
        for (int k = 0; k < kOverKinds; ++k) sum[was][k] += px[k] / all;
        ++sums[was];
        Log("over test %s: %d draws; %% of the picture shaded: solid with our shaders %.0f, solid with the game's %.0f, cut out with ours %.0f, cut out with the game's %.0f, soft rims %.0f", was ? "old" : "new", (int)g_used, px[0] / all, px[1] / all, px[2] / all, px[3] / all, px[4] / all);
        if (sums[0] && sums[1] && sums[1] % 4 == 0) for (int o = 0; o < 2; ++o) Log("over test, average %s of %d: solid ours %.0f, game's %.0f, cut out ours %.0f, game's %.0f, rims %.0f", o ? "old" : "new", sums[o], sum[o][0] / sums[o], sum[o][1] / sums[o], sum[o][2] / sums[o], sum[o][3] / sums[o], sum[o][4] / sums[o]);
    }
    if (++n % 40 || g_wait || !PlayerRiding()) return;
    g_used = 0;
    g_counting = true;
    was = g_test.old != 0;
}

void InstallWorldDraw() {
    static const uint8_t kPassWas[7] = {0x83, 0xEC, 0x14, 0x8B, 0x54, 0x24, 0x1C}; static const uint8_t kSetUpWas[5] = {0xE8, 0x6A, 0xC8, 0xFF, 0xFF};
    if (std::memcmp((const void*)kPass, kPassWas, 7) || std::memcmp((const void*)kSetUp, kSetUpWas, 5)) { Log("world: unexpected bytes, the game's own way"); return; }
    Branch(kPass, 0xE9, (const void*)&EnterStub, 7);
    Branch(kSetUp, 0xE8, (const void*)&SetUp, 5);
    Log("world: no repeated material set-up, meshes fetched ahead");
}
