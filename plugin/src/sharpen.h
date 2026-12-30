#pragma once
#include <d3d9.h>

// Supersampling's last step, and Sharpening (sharpen.cpp): the finished picture, menus included, shrunk to the window's size and sharpened, before it is shown.
void SharpenFrame(IDirect3DDevice9* dev, HWND window);   // right before Present, outside a scene
void SharpenRelease();                                   // before a device reset
