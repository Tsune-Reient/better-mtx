#pragma once
#include "camera.h"

// Wheel tracks (1.6, part of Extra Dirt, drawn into Realistic Lighting's light; user 2026-12-26: "add an erode mechanic where the
// wheel leaves an imprint or track on mud/dirt/grass when driving"): both of player 1's wheels and the other riders' rear wheels
// leave a groove with their knobs in it and soil pushed up beside it, deeper where the wheel spins, slides or lands, for about
// the last kilometre. It is light and shade on the ground (PS_Track), the game's ground itself keeps its shape.
struct TrackVertex { float p[3], a[4], s[4]; };   // VS_Track
// A wheel now: where it stands, across it (level, unit), whether it leaves a track, how deep (inches) and wide (inches).
void TrackWheel(const void* rider, int wheel, bool mine, const float at[3], const float side[3], bool down, float deep, float wide, float most);
// The tracks in the picture, as triangles; returns how many vertices (0: none).
int TracksBuild(const CamView& cv, const TrackVertex*& out);
// The white water behind a wheel (user 2026-12-27: "i dont see ... the white water streak"): where it is in the water now (y the water's),
// how much it stirs up 0..1, the water's clock. It spreads and fades for kWakeLife seconds (PS_Wake).
void WakeWheel(const void* rider, const float at[3], const float side[3], bool in, float strength, float clock);
int WakeBuild(const CamView& cv, float clock, const TrackVertex*& out);
void TracksClear();
