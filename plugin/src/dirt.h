#pragma once
#include <d3d9.h>

// Extra Dirt ([Display] ExtraDirt, 1.6; user 2026-12-26: "more particles"): clods and dust thrown up by player 1's rear wheel
// and by landings, on top of the game's own dust. Drawn into the particle layer (photo_fx.h), so the Speed Blur treats
// them as it does the game's.
bool DirtOn();                          // the setting
bool DirtHardGround();                  // this level's unnamed ground is paving, planks or road
void DirtFrame(IDirect3DDevice9* d);    // the world is drawn and its depth still bound: move and draw them
int DirtTakeoffs(unsigned long* at);   // tests: how many so far, and when the last one was (GetTickCount)
void DirtLook(IDirect3DDevice9* d);     // after PhotoFxRelight: the ground's colour under the bike, for the dirt it throws
bool DirtGround(float (&rgb)[3]);       // the colour of the ground under the bike, as the picture shows it; false: not known, or Extra Dirt is off
// The mud on a bike (user 2026-12-27: "make it respond to mud dynamically (especially the chassis)"): more the longer it rides on soft ground, from
// slides and landings; water washes it off. For the bike drawn at at; false: none, or Extra Dirt is off.
struct DirtMuck { float mud = 0, wet = 0, rgb[3] = {0.40f, 0.31f, 0.21f}; };   // 0..1, 0..1, its colour as a texture has it
bool DirtMud(const float at[3], bool mine, DirtMuck& out);
float DirtDustOf(int terrain);          // how much dust this ground gives, 0..1 (paving 0)
void DirtWash();                        // game thread, outside the drawing: after a bath, the dirt from falls off the rider's clothes too
void DirtRelease();                     // device reset
