// Race vignette (user 2026-12-21: "add a vignette effect when in race for that focused look (part of advanced display),
// two types of vignetting: around the sides (like photomode), and from the top (just like GTA VI)").
//  * Sides: darker towards the corners (r from the middle, no flat part: no ring); Top: a shade from the top edge eased out by half way down, as in
//    GTA VI's footage. Both can be on. Off by default (Advanced Display).
//  * From the first riding in a level until it ends (riding, the pause menu, the game's cutscenes): it fades in over a
//    third of a second, and out for loading and the front end. Photo mode draws it itself (Vignette / Top Shade, preset).
//  * Cost: part of the picture's last pass (Vig in photo.hlsl), so next to nothing. Where there is none (Better Lighting, Speed Blur and Smooth
//    Edges all off, or the game's own anti-aliasing on), one pass multiplied onto the picture.
#include "vignette.h"
#include <windows.h>
#include <d3d9.h>
#include <algorithm>
#include "camera.h"
#include "config.h"
#include "discord.h"
#include "patches.h"
#include "photo_engine.h"
#include "photo_fx.h"
#include "photo_mode.h"
#include "terrain.h"
#include "test.h"

namespace {
float g_fade = 0;          // 0..1
ULONGLONG g_last = 0;      // ms
int g_kind = 0;            // the last one drawn, kept while fading out after it was switched off
bool g_inLevel = false;    // ridden since the level began (no loading screen or front end since)
}  // namespace

// Riding in a level, its cutscenes and its pause menu included.
bool InLevel() { return g_inLevel; }

int VignetteChosen() { return TestOff(kOffVig) ? 0 : std::clamp(g_test.on && g_test.vignette >= 0 ? g_test.vignette : g_cfg.vignette, 0, 3); }

static void Step(float& sides, float& top) {
    sides = top = 0;
    int kind = VignetteChosen();
    const ULONGLONG now = GetTickCount64();
    const float dt = g_last ? std::min((now - g_last) / 1000.0f, 0.1f) : 0.0f;
    g_last = now;
    // From the first moment of riding in a level until it ends: riding, the pause menu (user 2026-12-21: "i wish it
    // stayed even on the pause menu") and the game's cutscenes ("on cutaway scenes especially for quests, the screen
    // effect disappears"). Out for loading (no world drawn), the front end and photo mode (its own vignette); a race's
    // intro before the start stays without it ("more of a cue").
    if (PlayerRiding()) g_inLevel = true;
    if (GameInFrontEnd() || CameraMsSinceWorld() > 400) g_inLevel = false;
    if (GameCloseUpMenu()) { g_fade = 0; return; }   // Select Rider, the Trick Book: their page isn't the ride (user 2026-12-27: "its background dims")
    const bool riding = kind > 0 && !PhotoActive() && g_inLevel;
    g_fade = std::clamp(g_fade + (riding ? dt : -dt) / 0.33f, 0.0f, 1.0f);
    if (kind > 0) g_kind = kind;
    if (g_fade <= 0 || PhotoActive() || !g_kind) return;
    const float e = g_fade * g_fade * (3 - 2 * g_fade);
    sides = (g_kind & 1) ? 0.55f * e : 0.0f;   // (0.45 and 0.55 until 1.6; user 2026-12-29: "somewhat strengthen vignette and top shade")
    top = (g_kind & 2) ? 0.67f * e : 0.0f;
}
static float g_sides = 0, g_top = 0;
void VignetteFrame(bool photo) {
    g_sides = g_top = 0;
    if (!photo) Step(g_sides, g_top);
    PhotoFxVignetteWant(g_sides, g_top);
}
void VignetteBeforeUi(IDirect3DDevice9* dev) { if (!PhotoFxVignetteDone()) PhotoFxVignette(dev, g_sides, g_top); }