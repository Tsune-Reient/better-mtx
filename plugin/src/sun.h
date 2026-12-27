#pragma once
#include <d3d9.h>

#include "camera.h"

// Sun Rays ([Display] SunRays, 1.6; user 2026-12-26: "godrays/lens flares around the sun"): rays from the sky round the sun (drawn
// by PhotoFxRelight into Realistic Lighting's half-size light, so they cost no full-size pass) and a glow with lens flares where
// the sun itself can be seen (an occlusion query, no waiting). Only with Realistic Lighting on.
struct SunView { bool on = false; float uv[2] = {}, colour[3] = {}, strength = 0; };
bool SunShade(float out[3], float& k);    // the direction the world's shadows go by and how much they count (0..1), fixed for as long as the track lasts
bool SunDirection(float out[3]);          // towards the painted sun (world), false while there is none
SunView SunNow(const CamView& cv, float aspect);
void SunFrame(IDirect3DDevice9* d);       // the world is drawn and its depth still bound: is the sun visible; its glow and flares
void SunLook(IDirect3DDevice9* d);        // after PhotoFxRelight, depth readable: where in the sky the level's sun is painted
void SunRelease();                        // device reset
