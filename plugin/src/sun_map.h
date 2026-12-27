#pragma once
#include <d3d9.h>

#include "camera.h"

// Shadows of the world itself (1.6, part of Realistic Lighting; user 2026-12-27: "lets also add global shadows which also affects the blocks at the
// side of the ramp, the ramps, or any structure and use the position of the sun as reference"). The track seen from the sun, as depth, in two maps:
// a fine one round the camera, a coarse one far out. The world doesn't move, so a map is only drawn again when the camera has gone some way, a few
// meshes each frame into a second copy that then takes its place. PS_Sunlit (photo.hlsl) reads them for every pixel of the picture.
struct SunMaps {
    IDirect3DTexture9* map[2] = {};   // fine, coarse
    float rows[2][3][4] = {};         // a place in the world (inches, 1) -> across, down (0..1), depth (0..1)
    float depth = 1;                  // inches from depth 0 to 1
    float texel[2] = {};              // inches of one of their pixels
    int size = 1;
    float k = 1;                      // 0..1 while they come in
};
void SunMapSeen();   // every lit frame, also without a sun: which track this is
bool SunMapDraw(IDirect3DDevice9* d, const CamView& cv, const float toSun[3], SunMaps& out);   // false: nothing to read yet
void SunMapRelease();

// The game's scenes and their meshes (sun_map.cpp), also for lamps.cpp
struct WorldScene { const unsigned char* const* mesh; int n, solid; };
bool WorldSceneAt(int i, WorldScene& s, const void*& id);                        // i 0..5; false: none there, or the sky
bool WorldMeshShown(const unsigned char* mesh);
IDirect3DBaseTexture9* WorldTexture(const unsigned* material, bool& adds);       // its first texture; adds: only adds light to what is behind it
