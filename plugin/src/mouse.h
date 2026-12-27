#pragma once
#include <cstdint>
#include <d3d9.h>

// Mouse in the menus (mouse.cpp): pointing at an item selects it, a click chooses it (on an option box: its left / right
// side changes the value), right click = back, wheel = up / down.
// Every frame on the game thread, outside any script call (player 1's pad update).
void MousePoll();
// What the menu gets from the mouse this frame: bit 0 up, 1 right, 2 down, 3 left, 4 back (Circle), 5 choose (Cross).
uint32_t MouseMenuPad();
// A menu is open and the pointer is in use: the window shows it / the messages are taken every frame (display.cpp).
bool MouseInMenu();
// Fullscreen has no Windows pointer: draws one over the finished frame (render thread = game thread).
void MouseDraw(IDirect3DDevice9* dev);
// Script CFunction for mtxe_mouse_focus: item = the menu item to select.
bool __cdecl MTXE_MouseTarget(void* params, void* script);
bool __cdecl MTXE_MouseFocused(void* params, void* script);   // the script took it (not a greyed out item)
