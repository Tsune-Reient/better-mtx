#pragma once
#include <d3d9.h>
#include <cstdint>
#include <vector>

// Water (part of Realistic Lighting, 1.6; user 2026-12-26: "for the water in the quarry, can we try and apply reflections and
// better water splash and response to the water part (this includes all racetracks with water)"). The game's water surfaces are
// known by their materials (water.cpp has the list for every track); their triangles are drawn again into Realistic Lighting's
// half-size light (PhotoFxRelight, PS_Water): what the picture shows above the water mirrored in it, the sky, the sun's glitter,
// small waves, and rings where wheels go through it. Extra Dirt's splashes ask it where the water is.
struct WaterMesh { IDirect3DVertexBuffer9* vb; IDirect3DIndexBuffer9* ib; UINT offset, stride, verts, start, prims; DWORD fvf; uint32_t material; };
struct WaterRing { float x, z, radius, strength; };

// what the water itself looks like: its colour where it is deep, how far one sees into it (inches), 1 = a pool: clear, with the sun's net on the bottom
struct WaterKind { float rgb[3], clear, pool; };
const WaterKind& WaterLooks(const WaterMesh& m);

void InstallWater();
const unsigned char* WaterMeshDrawn();   // the world mesh of the current draw (0x5B6352), whatever it is
void WaterWorldBegin();                                  // a new frame's world
// a world draw (rider_mask.cpp's hook): kept for later if it is water (true)
bool WaterDraw(IDirect3DDevice9* d, UINT verts, UINT start, UINT prims);
// this frame's water: the draws, and the world's view and projection. Empty: none in the picture.
bool WaterMaterial(uint32_t material);   // is a material (its checksum) water?
const std::vector<WaterMesh>& WaterNow(D3DMATRIX& view, D3DMATRIX& proj);
// the rings now (up to 12), and round where; 0 = none
int WaterRings(WaterRing out[12], float centre[2], float& reach);
float WaterClock();                                      // seconds the waves have moved (stands still while paused)
void WaterFrame(float dt);                               // the rings spread
void WaterTouch(float x, float z, float strength);       // a wheel in the water there: a ring
bool WaterAt(float x, float z, float& y);                // the water's height there, false: no water
// The colours of the picture's sky and of what stands at the horizon, looked at now and then: what water and bikes mirror where the picture ends.
void SkyLook(IDirect3DDevice9* d);                       // after PhotoFxRelight
void SkySeen(float low[3], float high[3], const float unknown[3]);   // 0..1; unknown: used until something has been seen
void SkyForget();                                        // another level
void WaterRelease();                                     // device reset
