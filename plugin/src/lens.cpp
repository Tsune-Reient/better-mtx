// First person's glass (see lens.h).
#include "lens.h"

#include <windows.h>
#include <d3d9.h>

#include <algorithm>
#include <cmath>

#include "camera.h"
#include "config.h"
#include "discord.h"
#include "dirt.h"
#include "lighting.h"
#include "patches.h"
#include "photo_engine.h"
#include "photo_fx.h"
#include "photo_mode.h"
#include "terrain.h"
#include "test.h"

namespace {
struct Speck { float u, v, r, k, life; };   // where (uv), radius (picture heights), how much it covers, 1 fresh .. 0 gone
constexpr int kSpecks = 14;
Speck g_s[kSpecks];
unsigned g_seed = 12345;
float Rnd(float a, float b) { g_seed = g_seed * 1664525u + 1013904223u; return a + (b - a) * (g_seed >> 8) / 16777215.0f; }
bool On() { return CameraFirstPerson() && !PhotoActive() && !GameInFrontEnd() && !GameCloseUpMenu(); }
}  // namespace

void LensDirt(float amount) {
    if (!On() || !DirtOn() || Rnd(0, 1) > amount) return;
    for (Speck& s : g_s) {
        if (s.life > 0) continue;
        // left and right, more and bigger ones towards the edge; the middle stays clear (user 2026-12-27: "more noticeable on the sides while
        // keeping the middle line of sight clear")
        const float q = std::sqrt(Rnd(0, 1)), d = 0.30f + 0.19f * q;
        s = {0.5f + (Rnd(0, 1) < 0.5f ? -d : d), Rnd(0.08f, 0.94f), (Rnd(0, 1) < 0.3f ? Rnd(0.026f, 0.042f) : Rnd(0.010f, 0.024f)) * (0.65f + 0.35f * q), Rnd(0.55f, 0.80f), 1};
        return;
    }
}

void LensFrame(IDirect3DDevice9* dev) {
    static ULONGLONG was = 0;
    const ULONGLONG now = GetTickCount64();
    const float dt = EngineGamePaused() ? 0.0f : std::min((now - was) / 1000.0f, 0.1f);
    was = now;
    if (g_test.on && g_test.noLens) return;
    if (!On()) { for (Speck& s : g_s) s.life = 0; return; }
    const float speed = std::fabs(TerrainDirt().speed), wind = std::clamp(speed / 22.0f, 0.0f, 1.0f);
    float c[kSpecks][4] = {};
    int n = 0;
    for (Speck& s : g_s) {
        if (s.life <= 0) continue;
        s.life -= dt * (0.07f + 0.36f * wind);   // about 3 s at speed, a quarter of a minute standing
        s.u += (s.u - 0.5f) * wind * 0.05f * dt; s.v += (s.v - 0.5f) * wind * 0.05f * dt;
        if (s.life <= 0) continue;
        const float e = std::min(s.life * 1.6f, 1.0f);
        c[n][0] = s.u; c[n][1] = s.v; c[n][2] = s.r * (1.0f + 0.25f * (1 - s.life)); c[n][3] = s.k * e;
        ++n;
    }
    PhotoFxLens(dev, LightingOn() ? 0.006f : 0.0f, &c[0][0], n);
}
