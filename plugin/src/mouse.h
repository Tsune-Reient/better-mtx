#pragma once
#include <cstdint>
#include <d3d9.h>
#include <windows.h>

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
// The pointer for a window and borderless: the game's own yellow arrow, in a size that fits the picture (Windows' arrow without its file).
HCURSOR MousePointer();
// Mouse steering ([Controls] Steering=mouse): what it adds to player 1's stick now, -1 to 1 (0 off the bike).
float MouseSteer();
// Photo Mode: turns the row under the pointer by this many steps; false when there is none.
bool MouseTurnRow(int steps);
// Script CFunction for mtxe_mouse_focus: item = the menu item to select.
bool __cdecl MTXE_MouseTarget(void* params, void* script);
bool __cdecl MTXE_MouseFocused(void* params, void* script);   // the script took it (not a greyed out item)
