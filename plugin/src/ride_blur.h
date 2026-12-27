#pragma once
#include <d3d9.h>

// Speed Blur while riding (ride_blur.cpp; [Camera] SpeedBlur): photo mode's panning blur during the game, cheap.
// At the start of the world render (camera.cpp's FrameSetupHook): true when this frame gets the blur, so the depth
// buffer is made readable for it.
bool RideBlurFrameStart();
// After the world, before the game's 2D drawing (DrawAllHook): the blur over the 3D picture.
void RideBlurBeforeUi(IDirect3DDevice9* dev);
// Device lost / reset: drop the GPU queries.
void RideBlurDeviceLost();
// Background test (bshot=N): the photos, once the picture is finished (after the vignette)
void RideBlurTestShot(IDirect3DDevice9* dev);
// The 60 fps guard's last step: Smooth Edges off while the game misses 60 fps (photo_fx.cpp asks)
bool RideBlurGuardEdgesOff();
bool RideBlurGuardRough();       // step 2: the light layer another size smaller, no relief
bool RideBlurGuardGrainOff();    // step 3: the ground's clods and grain right in front of the wheel
bool RideBlurGuardGroundOff();   // step 4: all of the ground's Surface Detail
// ...and before that Realistic Lighting and Extra Dirt (lighting.cpp, dirt.cpp ask)
bool RideBlurGuardLightingOff();
bool RideBlurGuardCrowd();   // no room for the finest things: a full field close together, or step 2 and beyond
bool RideBlurGuardLite();          // the first step: the same effects drawn more cheaply
// The level chosen (0 off, 1-3), whatever the guard does: photo mode's Motion Blur preset
int RideBlurChosen();
