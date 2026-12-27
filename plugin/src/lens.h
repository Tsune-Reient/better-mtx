#pragma once
struct IDirect3DDevice9;

// First person's glass (1.6; user 2026-12-27: "will slight abberation make the firstperson riding look more realistic", "a slight speck of
// dirt that sticks on the screen for first person which goes away after a few seconds of speeding, and it shouldnt be distracting"):
// a slight colour fringe towards the corners (with Realistic Lighting) and now and then a small, out of focus speck of mud away from the
// middle (with Extra Dirt). First person only, before the HUD.
void LensDirt(float amount);             // dirt flies: the chance (0..1) that a bit of it hits the glass
void LensFrame(IDirect3DDevice9* dev);   // the 3D picture is done, the HUD not yet drawn
