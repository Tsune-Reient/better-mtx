#pragma once
#include <d3d9.h>

struct CamView;

// Ground Fog ([Display] GroundFog, 1.6, part of Better lighting; user 2026-12-27: "volumetric fog on dusty environments or on maps where it would
// look fitting if it has one naturally, or on the ground when they are crossed by the bike"): mist over swamps and under trees, blown dust in the
// desert, and the dust a bike leaves hanging over its way. It lies on the ground wherever that is: the ground's height round the camera is learned
// from the picture's depth, a few hundred places at a time, into a map that goes with the camera. Bikes part the mist and stir up the dust.
bool FogOn();                           // the setting, and neither the 60 fps guard nor Classic has it off
void FogFrame();                        // each frame: what the bikes stir, and the map
void FogLook(IDirect3DDevice9* d);      // after PhotoFxRelight: looks at the depth of some places
// For PS_Fog: constants c9..c15 and the two textures. False: nothing to draw here (the plain haze then).
struct FogSet { float k[7][4], tall[4]; IDirect3DTexture9 *ground, *noise; };
bool FogSetup(IDirect3DDevice9* d, const CamView& c, FogSet& out);
void FogReset();                        // another level
void FogRelease();
