#pragma once
#include <cstdint>

#include "camera.h"

struct IDirect3DDevice9;

// Clods that stay where they fell (1.7, with Ruts on; user 2026-12-29: "can we make the dirt clods stay on the ground during a race so we can rlly see
// destruction as the race goes?"). They pile up lap by lap, wheels crush those they roll over, and a new race begins with a clean track. See litter.cpp.
void LitterLand(const float at[3], float size, const float dug[3]);   // one has come down near there; dug: the colour of the ground it was torn from, 0..255
// a bike's wheel at work that nobody sees throwing (the others): what it leaves behind it. work 0..1, back: level, unit
void LitterSpray(const float at[3], const float back[3], float speed, float work, float dt, const float dug[3]);
void LitterCrush(const float a[3], const float b[3]);                 // a wheel rolled from a to b
void LitterClear();
// In the ruts' light pass (ruts.cpp sets the states): vp world -> picture, sun to the sun and how much its shadows count, flat: inches to which grooves are real holes
void LitterDraw(IDirect3DDevice9* d, const CamView& cv, const float (&vp)[4][4], const float (&sun)[4], float flat, float zoom = 1);   // zoom: seen that many times as far (Photo Mode)
void LitterRelease();
