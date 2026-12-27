#pragma once
#include <d3d9.h>

#include "camera.h"

// Realistic Lighting ([Display] RealisticLighting, 1.6; user 2026-12-26: "improved lighting/reflections ... something that
// shines or shows roughness so the game wont look flat all while keeping the framerate stable"). Two parts:
//  * bikes, helmets, goggles, boots and pads get a second, additive draw with the sun's highlight and a reflection of
//    sky and ground, per pixel; the texture gives the roughness (lighting.cpp, PS_Gloss);
//  * the world gets one pass over the finished picture: bumps from its own texture, lit by the same sun, with a
//    highlight and a sheen at flat angles (PhotoFxRelight, PS_Relight).
bool LightingOn();                                  // the setting, and the 60 fps guard hasn't switched it off
// World begins (after the depth is bound): finds which index buffers belong to which part of the riders and bikes.
void LightingWorldBegin(IDirect3DDevice9* d);
// The first draw of player 1's rider or bike this frame: its matrices and the level's light.
void LightingCapture(IDirect3DDevice9* d, const D3DMATRIX& world);
// After a rider's or bike's own draw: the same triangles again with PS_Gloss, if the part shines.
using DrawIndexed_t = HRESULT(__stdcall*)(IDirect3DDevice9*, D3DPRIMITIVETYPE, INT, UINT, UINT, UINT, UINT);
void LightingGloss(IDirect3DDevice9* d, DrawIndexed_t draw, D3DPRIMITIVETYPE t, INT base, UINT minIdx, UINT nv, UINT start, UINT prims);
// The world is done and its depth readable: the pass over the picture.
void LightingWorldPass(IDirect3DDevice9* d);
void LightingTimerMark(int stage);                  // tests: GPU time, 1 world done, 2 / 3 round the pass, 4 the picture is done
// First person: what the index buffer about to be drawn belongs to on the player's rider: kPartShirt (arms and trunk in one), the
// gloves, the elbow pads, 0 anything else.
enum { kPartShirt = 1, kPartGloves = 2, kPartPads = 3 };
int LightingPart(IDirect3DDevice9* d);
bool LightingBikeMesh(IDirect3DDevice9* d);         // the index buffer about to be drawn is a bike's (also with Realistic Lighting off, while there is Extra Dirt)
// The light where the player is (user 2026-12-27: "make the rider model respond to that light and darken accordingly especially on that cave
// area on the quarry"): from the ground under him, against how bright the level's ground gets. rgb 0..255.
void LightingGround(const float rgb[3], const float own[3]);   // own: without the shadows and pockets we lay on it
void LightingGroundReset();                         // another level
struct SurfacePart;
bool LightingRiderPart(IDirect3DDevice9* d, const D3DMATRIX& world, bool mine, SurfacePart& out);   // Surface Detail: what the index buffer of a rider's draw belongs to, and its light
bool LightingShadeBegin(IDirect3DDevice9* d);       // the next draws (riders) in that light, until ...
void LightingShadeEnd(IDirect3DDevice9* d);
float LightingShadow();                             // what is left of the ground's light in the riders' shadow 0..1, < 0: the game's own
float LightingGpuMs();
float LightingGpuPeek();   // the last answer again
void LightingCostFrame();   // background test (cost=)                              // the graphics card's time for a frame's picture, the middle one since the last call; 0 = unknown
void LightingRelease();                             // device reset

// The level's light as the game sets it for riders and bikes (world space); false before the first ride.
struct LevelLight { float toSun[3], sun[3], ambient[3]; };
bool LightingLevel(LevelLight& out);
// Player 1's bike as drawn this frame: world matrix, and the view and projection of the world.
bool LightingBike(D3DMATRIX& world, D3DMATRIX& view, D3DMATRIX& proj);
