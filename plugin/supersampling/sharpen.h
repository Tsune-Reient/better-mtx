#pragma once
#include "engine.h"

extern int sharpening; // -1 without supersampling, 0 off, 1..10 in 10% steps
void InstallSharpening(IDirect3DDevice9* device, HWND window);
