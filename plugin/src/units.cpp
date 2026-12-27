// Metric / imperial (1.6). The game only knows mph and feet:
//  * Speedometer (UpdateHUDMeter 0x5948B0): bike speed BP+0x598 (m/s) * [0x634938] (2.24) -> "%d". Only this code uses that
//    factor.
//  * Wheelie and jump distances: inches * [0x61B410] (1/12) through "%s %3.1f ft." (0x482C1F, two texts) and "%3.1f ft"
//    (0x485089). Other code reads the same 1/12 (0x4AEE41, 0x4B28DF, 0x4E6ABE), so the constant itself stays.
//  * The dial's picture (HUD_Speed02, 128 x 128, in panelsprites and bits) has "mph" painted on: its pixels are changed in
//    the loaded texture (UnitsUiDraw), the flat inside of the dial makes that clean.
// Each instruction gets a factor / text of ours instead; switching only changes those, so it works at any time.
#include "units.h"

#include <windows.h>
#include <d3d9.h>

#include <cmath>
#include <cstdint>
#include <cstring>
#include <unordered_set>

#include "config.h"
#include "log.h"
#include "test.h"
#include "units_label.h"

namespace {

float g_speed = 2.24f, g_distance = 0.083333f;
char g_textNamed[16] = "%s %3.1f ft.", g_text[16] = "%3.1f ft";
bool g_ok = false;

struct Site { uintptr_t at; uint8_t op[2]; int opLen; uint32_t was; const void* now; };
const Site kSites[] = {
    {0x594A63, {0xD8, 0x0D}, 2, 0x634938, &g_speed},      // fmul dword ptr [..]
    {0x482C1F, {0xD8, 0x0D}, 2, 0x61B410, &g_distance},
    {0x485089, {0xD8, 0x0D}, 2, 0x61B410, &g_distance},
    {0x482C57, {0x68, 0}, 1, 0x61B3F0, g_textNamed},      // push the text
    {0x482C9A, {0x68, 0}, 1, 0x61B3F0, g_textNamed},
    {0x485092, {0x68, 0}, 1, 0x61B46C, g_text},
};

// ---- three figures in the dial (user 2026-12-27: "so the speedometer doesnt get out of bounds when going past 100")
// The number is written from its right end to the left, 27 of the menus' units a figure, and the dial has room for two of them. With three it is
// drawn smaller, and a little higher so it stays in the dial's middle; with two it is the game's own again.
// An element: +0xD8 its scale, +0xC4 its place, +0x84 the same while it moves (0x590840 sets the first).
void __fastcall SpeedText(uint8_t* e, void*, const char* text) {
    ((void(__fastcall*)(void*, void*, const char*))0x598BB0)(e, nullptr, text);
    constexpr float kSmall = 0.70f, kUp = 3.5f;
    float &sx = *(float*)(e + 0xD8), &sy = *(float*)(e + 0xDC);
    static struct { const uint8_t* e; float x, y; bool tight; } known[2];   // split screen: two dials
    auto* k = &known[0];
    if (k->e != e) k = &known[1];
    if (k->e != e) { *k = known[0]; known[0] = {e, sx, sy, false}; k = &known[0]; }
    const float f = k->tight ? kSmall : 1.0f;
    if (std::fabs(sx - k->x * f) > 0.001f || std::fabs(sy - k->y * f) > 0.001f) { k->x = sx; k->y = sy; k->tight = false; }   // a new dial at the same address
    const bool tight = std::strlen(text) > 2;
    if (tight == k->tight) return;
    k->tight = tight;
    const float up = tight ? -kUp : kUp;
    *(float*)(e + 0x88) += up;
    *(float*)(e + 0xC8) += up;
    ((void(__fastcall*)(void*, void*, float, float, int, int))0x590840)(e, nullptr, tight ? kSmall : 1.0f, tight ? kSmall : 1.0f, 1, 1);
    static bool told = false;
    if (!told) { told = true; Log("units: three figures in the speedometer, drawn smaller (%.2f to %.2f)", k->x, sx); }
}
void InstallSpeedText() {
    const uint8_t was[5] = {0xE8, 0x0E, 0x41, 0x00, 0x00};
    uint8_t* const p = (uint8_t*)0x594A9D;
    DWORD old;
    if (std::memcmp(p, was, 5) || !VirtualProtect(p, 5, PAGE_EXECUTE_READWRITE, &old)) { Log("units: the speedometer's number stays as it is"); return; }
    *(int32_t*)(p + 1) = (int32_t)((uintptr_t)&SpeedText - (uintptr_t)(p + 5));
    VirtualProtect(p, 5, old, &old);
    FlushInstructionCache(GetCurrentProcess(), p, 5);
}

// ---- the dial's label
// The label's box in the picture, "mph" included. The game keeps its pictures upside down: label row y is row kRow - y.
constexpr int kX = 31, kRow = 70;
constexpr uint32_t kInside = 0x66000000, kOrange = 0xFFC06E04;
uint32_t g_mph[kLabelH][kLabelW];                   // the game's own pixels
bool g_haveMph = false;

uint32_t LabelPixel(int x, int y) {
    const uint32_t f = kLabelFill[y][x], l = kLabelLine[y][x], a = 0x66 + (0xFF - 0x66) * l / 255;
    return a << 24 | 0xC0 * f / 255 << 16 | 0x6E * f / 255 << 8 | 0x04 * f / 255;
}
// The box holds: 1 the game's "mph", 2 our "km/h", 0 something else (another picture).
int LabelOf(const D3DLOCKED_RECT& r) {
    auto px = [&](int x, int y) { return ((const uint32_t*)((const uint8_t*)r.pBits + (kLabelH - 1 - y) * r.Pitch))[x]; };
    if (px(0, 0) == kInside && px(9, 3) == kOrange && px(10, 3) == kOrange && px(12, 3) == kOrange && px(23, 3) == kOrange) return 1;
    for (int y = 0; y < kLabelH; ++y)
        for (int x = 0; x < kLabelW; ++x)
            if (px(x, y) != LabelPixel(x, y)) return 0;
    return 2;
}
void Relabel(IDirect3DTexture9* tex) {
    D3DSURFACE_DESC d;
    if (FAILED(tex->GetLevelDesc(0, &d)) || d.Width != 128 || d.Height != 128) return;
    if (d.Format != D3DFMT_A8R8G8B8) return;
    const RECT box{kX, kRow - kLabelH + 1, kX + kLabelW, kRow + 1};
    D3DLOCKED_RECT r;
    if (FAILED(tex->LockRect(0, &r, &box, D3DLOCK_READONLY))) return;
    const int now = LabelOf(r);
    if (now == 1 && !g_haveMph) {
        for (int y = 0; y < kLabelH; ++y) std::memcpy(g_mph[y], (const uint8_t*)r.pBits + y * r.Pitch, sizeof g_mph[y]);
        g_haveMph = true;
    }
    tex->UnlockRect(0);
    if (!now || !g_haveMph || (now == 2) == g_cfg.metric || FAILED(tex->LockRect(0, &r, &box, 0))) return;
    for (int y = 0; y < kLabelH; ++y)
        for (int x = 0; x < kLabelW; ++x)
            ((uint32_t*)((uint8_t*)r.pBits + y * r.Pitch))[x] = g_cfg.metric ? LabelPixel(x, kLabelH - 1 - y) : g_mph[y][x];
    tex->UnlockRect(0);
    Log("units: speedometer label %s", g_cfg.metric ? "km/h" : "mph");
}

}  // namespace

// Only pictures of the dial's size are looked at: 94 units wide, 0.9 of it in split screen.
bool UnitsDialSize(float w, float h) {
    if (!g_ok || (!g_cfg.metric && !g_haveMph)) return false;   // never metric: nothing to do
    return h > 70 && h < 100 && (std::fabs(w - 94.0f) < 0.6f || std::fabs(w - 84.6f) < 0.6f);
}

void UnitsUiDraw(IDirect3DDevice9* dev) {
    static std::unordered_set<const void*> seen;   // render thread; looked at again now and then (addresses are reused)
    static DWORD since = 0;
    static bool metric = false;
    if (GetTickCount() - since > 2000 || metric != g_cfg.metric) { seen.clear(); since = GetTickCount(); metric = g_cfg.metric; }
    IDirect3DBaseTexture9* t = nullptr;
    if (FAILED(dev->GetTexture(0, &t)) || !t) return;
    if (seen.insert(t).second && t->GetType() == D3DRTYPE_TEXTURE) Relabel((IDirect3DTexture9*)t);
    t->Release();
}

void UnitsApply() {
    if (!g_ok) return;
    const bool metric = g_cfg.metric;
    g_speed = (metric ? 3.6f : 2.24f) * (g_test.on ? g_test.fast : 1.0f);
    g_distance = metric ? 0.0254f : 0.083333f;
    strcpy_s(g_textNamed, metric ? "%s %3.1f m" : "%s %3.1f ft.");
    strcpy_s(g_text, metric ? "%3.1f m" : "%3.1f ft");
    Log("units: %s", metric ? "km/h and metres" : "mph and feet");
}

void InstallUnits() {
    InstallSpeedText();
    for (const Site& s : kSites)   // all or nothing: never a metric number with an imperial name
        if (std::memcmp((void*)s.at, s.op, s.opLen) || *(const uint32_t*)(s.at + s.opLen) != s.was) {
            Log("units: unexpected bytes at %08X, speed and distances stay mph / ft", (unsigned)s.at);
            return;
        }
    for (const Site& s : kSites) {
        const uint32_t v = (uint32_t)(uintptr_t)s.now;
        void* p = (void*)(s.at + s.opLen);
        DWORD old;
        if (!VirtualProtect(p, 4, PAGE_EXECUTE_READWRITE, &old)) { Log("units: can't patch %08X", (unsigned)s.at); return; }
        std::memcpy(p, &v, 4);
        VirtualProtect(p, 4, old, &old);
        FlushInstructionCache(GetCurrentProcess(), p, 4);
    }
    g_ok = true;
    UnitsApply();
}
