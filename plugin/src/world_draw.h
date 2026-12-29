#pragma once
#include <windows.h>
#include <d3d9.h>

// The game's world drawing, faster, with the same picture (world_draw.cpp).
void InstallWorldDraw();
// tests (over): how many pixels each kind of draw shades, one frame every two seconds
enum { kOverSolidOurs, kOverSolidGame, kOverLeafOurs, kOverLeafGame, kOverRim, kOverKinds };
bool OverBegin(IDirect3DDevice9* d, int kind);   // true: OverEnd after the draw
void OverEnd();
void OverFrame(IDirect3DDevice9* d);
