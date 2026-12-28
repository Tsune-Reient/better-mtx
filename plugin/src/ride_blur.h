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
// The 60 fps guard's steps, each with the ones before (ride_blur.cpp): 1 the same effects drawn more cheaply,
bool RideBlurGuardLite();
bool RideBlurGuardCrowd();      // 2 ambient occlusion off (at a race's start already with 1: a full field close together),
bool RideBlurGuardGrainOff();   // 3 the ground's clods and grain right in front of the wheel off
// The level chosen (0 off, 1-3), whatever the guard does: photo mode's Motion Blur preset
int RideBlurChosen();
