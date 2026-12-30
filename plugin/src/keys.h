#pragma once
#include <windows.h>

// Keyboard and mouse buttons held in the game window, from the window messages the game thread takes off its queue
// (keys.cpp). Replaces GetKeyboardState / GetAsyncKeyState on the game thread, which now and then stall it for
// 2-10 ms (2026-12-19 measurement).
void KeysInstall(HWND gameWindow);   // once the game window exists (any thread)
bool KeyHeld(int vk);                // false while another program is in front
bool KeysFront();                    // the game is the program in front (clears the table when it isn't)
void KeysTestDown(int vk);           // background test: as if its release had been missed
void KeysTestMove(int dx, int dy);   // background test: the mouse moved
void KeysCheck();                    // forgets the keys that count as held but aren't (asks Windows: not every frame)
bool KeyDown(int vk);                // the table alone: after KeysFront(), for loops over all keys
// Mouse movement in screen pixels and wheel clicks (120 per notch) since the last call (game thread).
void KeysTakeMouse(int& dx, int& dy, int& wheel);
// Where the pointer was last seen (screen) and how often the left / right button went down so far; false before the first
// mouse message (game thread).
bool KeysMouse(POINT& p, unsigned& left, unsigned& right);
// Puts the pointer at (x, y) on screen without that jump counting as movement (game thread).
void KeysMouseRecenter(int x, int y);
