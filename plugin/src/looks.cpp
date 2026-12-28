// A look for each place (see looks.h).
#include "looks.h"

#include <algorithm>
#include <cstring>
#include <iterator>

#include "discord.h"
#include "log.h"
#include "test.h"
#include "patches.h"

namespace {
PlaceLook kLooks[] = {
    // level                 tint                  lift  colour leaf contrast  haze colour          most  far    sky    sun
    // free ride maps
    {"level_Compound",      {1.02f, 1.0f, 0.98f}, 0.10f, 0.88f, -0.42f, 1.06f, {0.69f, 0.71f, 0.73f}, 0.20f, 10000, 0.35f, 0.35f, 0.45f, 0.12f, 5200, 0.4f},   // a sunny private garden (user 2026-12-27: "just overly saturated", "looks weird if everything looks too sharpened"; 2026-12-28: its emerald lawn to a natural green)
    {"level_Everglades",    {1.01f, 1, 0.99f}, 0.12f, 0.94f, -0.35f, 1.05f, {0.67f, 0.68f, 0.66f}, 0.26f, 9000, 0.5f, 0.35f, 0.65f, 0.2f, 1900, 0.4f},   // wet air over the swamp, grey rather than green (user 2026-12-28)
    {"level_RockQuarry",    {1.0f, 0.975f, 0.93f}, 0.06f, 1.12f, 0.3f, 0.97f, {0.66f, 0.61f, 0.53f}, 0.26f, 10000, 0.45f, 0.14f, 0.3f, 0.12f, 5200},   // stone dust; its ground is nearly white: held back (user 2026-12-27: "too overexposed")
    {"level_Redwoods",      {1.02f, 1.0f, 0.99f}, 0.30f, 0.97f, 0.65f, 1.06f, {0.68f, 0.68f, 0.69f}, 0.24f, 7500, 0.35f, 0.5f, 1.55f, 0.45f, 1700},   // a forest park, sun through the gaps, in the game's own muted colours and a little more (user 2026-12-28: "colorgrade redwood like the classic one ... a bit more saturation than the og"; it was much greener; after their two photos of redwoods: grey mist, warm light, brown trunks, only the leaves vivid)
    // motocross
    {"level_BuddsCreek",    {1.06f, 1, 0.9f}, 0.3f, 1.16f, 0.5f, 1.04f, {0.74f, 0.67f, 0.52f}, 0.28f, 9000, 0.4f, 0.5f, 0.7f, 0.22f, 5200},   // a golden autumn day
    {"level_Broome",        {1, 1.02f, 1}, 0.18f, 1.13f, 0.8f, 1.04f, {0.68f, 0.76f, 0.80f}, 0.26f, 11000, 0.4f, 0.3f, 0.55f, 0.14f, 5200},   // clear air from the ocean
    {"level_Southwick",     {1.04f, 1, 0.95f}, 0.12f, 1.05f, 0.6f, 1.04f, {0.78f, 0.74f, 0.64f}, 0.24f, 10000, 0.4f, 0.4f, 0.45f, 0.14f, 5200},   // sand and sun
    {"level_Washougal",       {1.05f, 1, 0.93f}, 0.12f, 1.14f, 0.3f, 1.05f, {0.8f, 0.72f, 0.58f}, 0.26f, 9000, 0.45f, 0.42f, 0.4f, 0.14f, 5200},   // desert, wind turbines, dry air
    {"level_Bayou",         {0.99f, 1.02f, 0.92f}, 0.20f, 1.10f, 0.8f, 1.03f, {0.62f, 0.68f, 0.52f}, 0.34f, 7000, 0.5f, 0.42f, 0.9f, 0.3f, 1800, 0.5f},   // a swamp in the heat
    {"level_europe",        {0.97f, 1, 1.03f}, 0.18f, 1.08f, 0.7f, 1.04f, {0.66f, 0.73f, 0.72f}, 0.30f, 8000, 0.5f, 0.25f, 0.65f, 0.18f, 5200},   // under a cool, high sky
    {"level_Hawaii",          {1.02f, 1.02f, 1}, 0.3f, 1.16f, 0.9f, 1.04f, {0.64f, 0.78f, 0.82f}, 0.2f, 12000, 0.35f, 0.4f, 0.6f, 0.16f, 5200},   // full of colour
    {"level_Australia",       {1.05f, 1, 0.93f}, 0.15f, 1.08f, 0.3f, 1.04f, {0.84f, 0.68f, 0.52f}, 0.28f, 9000, 0.5f, 0.42f, 0.45f, 0.15f, 5200},   // red earth
    // supercross: floodlights in the dust of a full house
    {"level_Miami",         {1.03f, 1, 0.97f}, 0, 1.06f, 0, 1.05f, {0.6f, 0.55f, 0.5f}, 0.2f, 6000, 0.2f, 0.15f},
    {"level_Phoenix",       {1.06f, 1, 0.93f}, 0.15f, 1.06f, 0, 1.05f, {0.68f, 0.56f, 0.44f}, 0.24f, 6000, 0.25f, 0.2f},
    {"level_Paddock",       {1.06f, 1, 0.93f}, 0.15f, 1.06f, 0, 1.05f, {0.68f, 0.56f, 0.44f}, 0.24f, 6000, 0.25f, 0.2f},   // behind the start menu: the game lights it as Phoenix
    {"level_Portland",      {0.97f, 1, 1.04f}, 0.04f, 1, 0, 1.04f, {0.58f, 0.63f, 0.7f}, 0.3f, 6000, 0.4f, 0.1f},
    {"level_Denver",        {0.98f, 1, 1.04f}, 0.06f, 1.04f, 0, 1.06f, {0.54f, 0.6f, 0.7f}, 0.2f, 7000, 0.2f, 0.1f},
    {"level_Minneapolis",   {0.96f, 1, 1.06f}, 0.14f, 1, 0, 1.06f, {0.5f, 0.57f, 0.7f}, 0.24f, 5500, 0.2f, 0.1f},
    {"level_Atlanta",       {1.04f, 1, 0.95f}, 0, 1.05f, 0, 1.05f, {0.6f, 0.54f, 0.46f}, 0.24f, 5500, 0.2f, 0.15f},
    {"level_SaintLouis",    {1.03f, 1, 0.96f}, 0, 1.04f, 0, 1.05f, {0.58f, 0.55f, 0.5f}, 0.22f, 6000, 0.2f, 0.15f},
    {"level_Daytona",       {1.04f, 1.01f, 0.95f}, 0.12f, 1.12f, 0, 1.05f, {0.7f, 0.68f, 0.62f}, 0.2f, 9000, 0.3f, 0.3f, 0, 0, 1100, 0.6f},
    // the Track Editor's stadium: tracks the player made and the PSP's 32 (user 2026-12-28: "the new arena lights dont carry over to the dirtworx tracks and the psp extras")
    {"level_TrackEditorPlayLevel", {1.02f, 1, 0.98f}, 0.04f, 1.05f, 0, 1.05f, {0.56f, 0.56f, 0.56f}, 0.22f, 7000, 0.2f, 0.12f},
    {"level_TrackEditor", {1.02f, 1, 0.98f}, 0.04f, 1.05f, 0, 1.05f, {0.56f, 0.56f, 0.56f}, 0.22f, 7000, 0.2f, 0.12f},   // its test ride
    // freestyle
    {"level_Freestyle_1",   {1.05f, 1, 0.92f}, 0, 1.08f, 0, 1.05f, {0.66f, 0.58f, 0.44f}, 0.22f, 6000, 0.2f, 0.2f},
    {"level_Freestyle_2",   {1, 1, 1.02f}, 0, 1.08f, 0, 1.05f, {0.6f, 0.62f, 0.66f}, 0.2f, 6000, 0.2f, 0.2f},
    {"level_Freestyle_3",   {1.03f, 1, 0.97f}, 0, 1.08f, 0, 1.05f, {0.64f, 0.6f, 0.54f}, 0.2f, 6000, 0.2f, 0.2f},
    {"level_Freestyle_4",   {1.02f, 1, 0.98f}, 0, 1.06f, 0, 1.05f, {0.62f, 0.6f, 0.56f}, 0.2f, 6000, 0.2f, 0.2f},
    {"level_Freestyle_5",   {1, 1, 1.03f}, 0, 1.1f, 0, 1.06f, {0.56f, 0.6f, 0.68f}, 0.2f, 6000, 0.2f, 0.2f},
};
// (User 2026-12-27: "since redwood is the only forest that actually looks good with the new lighting system, can we do the same across all the outdoor
// maps?": every one of them has pockets of sun, under trees through the leaves and in the open as wide soft light between clouds, beams and full colours since; fewer where nothing grows.)
// what hangs in the air there (fog.cpp)
const struct Air { const char* level; float mist, high, wind, dust, most, rgb[3], tall, tallHigh; } kAir[] = {
    {"level_Compound",    0.22f, 45, 10, 0.45f, 0.45f, {0.73f, 0.74f, 0.74f}, 0.035f, 420},
    {"level_Everglades",  0.95f, 42, 9,  0.15f, 0.62f, {0.71f, 0.72f, 0.70f}, 0.075f, 330},   // over the swamp
    {"level_Bayou",       0.90f, 46, 8,  0.15f, 0.60f, {0.62f, 0.66f, 0.55f}, 0.085f, 330},
    {"level_Redwoods",    0.75f, 60, 10, 0.25f, 0.55f, {0.73f, 0.73f, 0.74f}, 0.075f, 520},   // under the trees
    {"level_europe",      0.60f, 55, 12, 0.30f, 0.50f, {0.70f, 0.74f, 0.78f}, 0.07f, 480},
    {"level_BuddsCreek",  0.34f, 50, 12, 0.70f, 0.50f, {0.80f, 0.74f, 0.62f}, 0.05f, 430},   // an autumn morning
    {"level_RockQuarry",  0.80f, 62, 55, 1.00f, 0.66f, {0.80f, 0.73f, 0.61f}, 0.15f, 430},   // a mine at work: stone dust over the ground and in the air (user 2026-12-27: "so it looks like a dusty mining site")
    {"level_Washougal",   0.55f, 32, 90, 1.00f, 0.60f, {0.84f, 0.75f, 0.62f}, 0.085f, 420},   // sand on the wind
    {"level_Australia",   0.50f, 32, 70, 1.00f, 0.60f, {0.84f, 0.66f, 0.50f}, 0.08f, 400},
    {"level_Southwick",   0.32f, 30, 60, 1.00f, 0.55f, {0.82f, 0.77f, 0.68f}, 0.055f, 380},
    {"level_Broome",      0.26f, 45, 20, 0.70f, 0.50f, {0.74f, 0.77f, 0.76f}, 0.04f, 420},
    {"level_Hawaii",      0.24f, 45, 20, 0.60f, 0.50f, {0.72f, 0.78f, 0.78f}, 0.04f, 420},
    // floodlit: a thin smoke, dark by itself, that the beams light (user 2026-12-27: "make the light that gets hit with the fog (outdoor or indoor arena) more noticeable")
    {"level_Denver",      0.30f, 60, 10, 0.75f, 0.42f, {0.27f, 0.30f, 0.37f}, 0.045f, 700},
    {"level_Minneapolis", 0.26f, 60, 4,  0.75f, 0.40f, {0.36f, 0.40f, 0.47f}, 0.045f, 700},
    {"level_Atlanta",     0.26f, 60, 4,  0.75f, 0.40f, {0.36f, 0.35f, 0.33f}, 0.045f, 700},
    {"level_SaintLouis",  0.28f, 60, 4,  0.75f, 0.40f, {0.36f, 0.35f, 0.32f}, 0.045f, 700},
    {"level_TrackEditorPlayLevel", 0.28f, 60, 8, 0.75f, 0.42f, {0.31f, 0.32f, 0.35f}, 0.045f, 700},
    {"level_TrackEditor", 0.28f, 60, 8, 0.75f, 0.42f, {0.31f, 0.32f, 0.35f}, 0.045f, 700},
    {"level_Freestyle_2", 0.28f, 60, 4,  0.75f, 0.42f, {0.33f, 0.34f, 0.37f}, 0.05f, 700},
    {"level_Freestyle_5", 0.32f, 60, 4,  0.75f, 0.44f, {0.30f, 0.32f, 0.40f}, 0.055f, 700},
};
constexpr float kDenser = 1.35f;   // user 2026-12-27: "make the volumetric fogs look dense but not too strong"
// Under floodlights (user 2026-12-27: "For the arenass (indoor night), can we dynamically harmonize the lighting so it actually looks like how real
// life arenas would behave"): white light on the track, in pools the bike rides through, the stands in the dark behind it, dust in the beams.
const struct Lamps { const char* level; float arena, beam, rgb[3], tint[3]; } kLamps[] = {
    {"level_Denver",      1.0f, 1.0f, {0.93f, 0.98f, 1.06f}, {0.97f, 1.00f, 1.05f}},   // an open stadium in a clear night
    {"level_Minneapolis", 0.9f, 1.1f, {0.92f, 0.98f, 1.08f}, {0.96f, 1.00f, 1.05f}},   // under a white dome
    {"level_Atlanta",     1.0f, 1.0f, {1.02f, 1.00f, 0.95f}, {0.99f, 1.00f, 1.00f}},
    {"level_SaintLouis",  1.0f, 1.2f, {1.02f, 1.00f, 0.95f}, {0.98f, 1.00f, 1.01f}},   // a dome: its yellow floor under white light
    {"level_TrackEditorPlayLevel", 1.0f, 1.1f, {0.98f, 1.00f, 1.01f}, {0.99f, 1.00f, 1.02f}},   // an open stadium at night, its sand under white light
    {"level_TrackEditor", 1.0f, 1.1f, {0.98f, 1.00f, 1.01f}, {0.99f, 1.00f, 1.02f}},
    {"level_Freestyle_2", 1.0f, 1.1f, {0.98f, 1.00f, 1.00f}, {1.00f, 1.00f, 1.01f}},
    {"level_Freestyle_5", 0.9f, 1.3f, {0.96f, 0.98f, 1.06f}, {1.00f, 1.00f, 1.03f}},   // a show
};
// Where each sky has its sun painted (measured 2026-12-27 from pictures all the way round, degrees; round from +z to +x) and how deep the shadows are
const struct Sun { const char* level; float at, up, shade; bool overcast; } kSuns[] = {
    {"level_Compound", 25, 46, 0.80f}, {"level_Redwoods", 25, 48, 0.60f}, {"level_RockQuarry", -63, 42, 0.80f}, {"level_Southwick", -64, 46, 0.80f},
    {"level_Washougal", -100, 40, 0.85f}, {"level_BuddsCreek", 25, 32, 0.70f},   // (behind clouds, where they are brightest)
    {"level_Australia", -64, 47, 0.80f}, {"level_Daytona", -130, 16, 0.70f}, {"level_Portland", -100, 18, 0.65f}, {"level_Freestyle_1", 137, 22, 0.70f},
    {"level_Miami", 139, 21, 0.60f},   // low behind the grandstand, as its painted shadows have it (user 2026-12-28: "the sun sometimes never appears at all esp on los angeles")
    {"level_Hawaii", 10, 45, 0.80f}, {"level_Freestyle_3", 10, 40, 0.75f}, {"level_Everglades", 10, 42, 0.60f}, {"level_Broome", 10, 40, 0.75f}, {"level_Phoenix", 10, 40, 0.60f}, {"level_Paddock", 10, 40, 0},   // none painted: where the game's light comes from
    {"level_Bayou", 10, 55, 0.30f, true}, {"level_europe", 10, 55, 0.35f, true},   // under a closed sky: faint shadows, no sun
};
}  // namespace

static const PlaceLook* Look() {
    // (also behind the start menu, where the game shows a race on one of its tracks: user 2026-12-27, "so it remains consistent")
    static bool filled = false;
    if (!filled) {
        filled = true;
        for (PlaceLook& l : kLooks) {
            l.dust = 0.75f; l.mistMost = 0.5f;   // the arenas: only what the bikes stir up
            for (int i = 0; i < 3; ++i) l.mistRgb[i] = l.haze[i];
            for (const Lamps& a : kLamps)
                if (!std::strcmp(a.level, l.level)) { l.arena = a.arena; l.beam = a.beam; std::memcpy(l.lamp, a.rgb, sizeof a.rgb); std::memcpy(l.tint, a.tint, sizeof a.tint); }
            for (const Sun& a : kSuns) if (!std::strcmp(a.level, l.level)) { l.sunAt = a.at; l.sunUp = a.up; l.shade = a.shade; l.overcast = a.overcast; }
            for (const Air& a : kAir)
                if (!std::strcmp(a.level, l.level)) { l.mist = a.mist * kDenser; l.mistHigh = a.high; l.wind = a.wind; l.dust = a.dust; l.mistMost = std::min(a.most + 0.10f, 0.74f); std::memcpy(l.mistRgb, a.rgb, sizeof a.rgb); l.tall = a.tall * kDenser; l.tallHigh = a.tallHigh; }
        }
    }
    const uint8_t* sk = *(const uint8_t* const*)0x6D2C28;
    const uint32_t level = sk ? *(const uint32_t*)(sk + 0x408) : 0;
    static uint32_t at = 0;   // the level looked up last: every rider draw asks
    static const PlaceLook* is = nullptr;
    if (level == at) return is;
    at = level;
    is = nullptr;
    for (const PlaceLook& l : kLooks) if (LevelIs(l.level)) { is = &l; break; }
    return is;
}
const PlaceLook* LookHere() {
    static const PlaceLook* was = nullptr;
    const PlaceLook* l = Look();
    static uint32_t level = 0;
    if (const uint8_t* sk = *(const uint8_t**)0x6D2C28; g_test.on && sk && *(const uint32_t*)(sk + 0x408) != level) { level = *(const uint32_t*)(sk + 0x408); Log("look test: level %08X", level); }
    if (l != was) { was = l; Log("look: %s%s", l ? l->level : "none", GameInFrontEnd() ? " (behind the start menu)" : ""); }
    return l;
}
