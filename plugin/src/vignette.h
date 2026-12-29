#pragma once
// Race vignette (Advanced Display > Vignette, [Display] Vignette: 0 off, 1 sides, 2 top, 3 both). vignette.cpp.
struct IDirect3DDevice9;
// Each frame, before the picture's last pass: how strong it is now (fades in while riding, out in menus; nothing in photo mode)
void VignetteFrame(bool photo);
// ... and before the HUD: drawn, if that pass hasn't
void VignetteBeforeUi(IDirect3DDevice9* dev);
// The kind chosen (0 off, 1 sides, 2 top, 3 both): photo mode's Vignette / Top Shade presets
int VignetteChosen();
bool InLevel();   // riding in a level, its cutscenes and pause menu included
