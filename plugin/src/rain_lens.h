#pragma once
struct IDirect3DDevice9;

// Rain on the camera (1.7; user 2026-12-29: "for the rain, lets add camera effects like how forza horizon did so it will look like the rain went into the
// camera and responds to it when on full speed"): drops land on the glass, run down and leave beads behind, and the wind of the ride drives them outwards and
// off its edges. Only while the game itself rains (the Bayou). See rain_lens.cpp.
void InstallRainLens();                      // the places where the game starts and stops its rain
void RainLensFrame(IDirect3DDevice9* dev);   // the 3D picture is done, the HUD not yet drawn
