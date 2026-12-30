#pragma once
#include <cstdint>

#include "camera.h"

struct IDirect3DDevice9;
struct IDirect3DSurface9;

// Ruts ([Display] Ruts, 1.6, with Extra Dirt on; user 2026-12-28: "ruts that actually goes under with the rider"): the wheels dig grooves that stay,
// deepen with every pass and are a real hole: bike, rider and suspension go down into them. See ruts.cpp.
bool RutsOn();
void InstallRuts();                                  // the two places in the game's drawing where the hole is opened and closed
// After the game's own look at the ground under a bike's wheels (terrain.cpp, every bike, every physics step): digs, and lets the wheels down.
// back: what was taken off each wheel's change of compression (m), for the vibration, which shouldn't feel a rut's rounding.
void RutsBike(uintptr_t bp, float (&back)[2]);
bool RutsLaid(const unsigned char* mesh);             // a see-through picture lying on the soil: must not write depth
bool RutsAcross(int n, float (&at)[3]);                // tests: a rut across the n-th nearest of them
bool RutsDeepest(float (&at)[3], float& deep);         // tests: the deepest place
bool RutsGround(const float at[3], float (&rgb)[3]);   // the ground's own colour there, unlit, 0..255; false: not known
bool RutsFloor(const float at[3], float& y, float (&rgb)[3]);   // the level's ground near there, its height and own colour (anywhere, not only where it is worn); false: none, or not known
float RutsDepth(const float at[3]);                  // inches under the ground there
void RutsClear(const char* why);                                    // another track, or a race begun again
// In the light's pass, after the sun's shadows: the hole is opened again for everything that reads the depth, and lit. pic: the picture, ds: our depth.
void RutsLight(IDirect3DDevice9* d, IDirect3DSurface9* pic, IDirect3DSurface9* ds, unsigned w, unsigned h, const CamView& cv, const float toSun[3], float shade);
void RutsRelease();
void RutsFell(int cause);   // the player falls off: the last steps go into the log if a pause was just before
