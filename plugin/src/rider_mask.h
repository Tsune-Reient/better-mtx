#pragma once
#include <string>
struct IDirect3DDevice9;
// Speed Blur: the riders' draws mark the stencil of our readable depth during the world (rider_mask.cpp).
void RiderMaskWorldBegin(IDirect3DDevice9* d);   // after PhotoFxDepthBegin
void RiderMaskWorldEnd(IDirect3DDevice9* d);     // the world is done (before PhotoFxDepthEnd)
// The last world pass marked the riders: the stencil of our depth holds 1 on their pixels.
bool RiderMaskReady();
// Where the exhaust of the bike at pos ends, world, as this picture has it: one place, or two for a bike with two silencers. 0: not in the picture, too far
// off for its real mesh, or not looked at yet.
void RiderPipesFolder(const std::string& folder);   // where what it found is kept; at the start
int RiderPipes(const float pos[3], float (&at)[2][3]);
