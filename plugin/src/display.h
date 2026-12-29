#pragma once
#include <windows.h>

#include <string>

// [Display] WindowMode = fullscreen | windowed | borderless, WindowSize (see display.cpp).
void InstallDisplayMode();
// Switch the window mode while the game runs (game thread). Windowed <-> borderless moves the window; to or from
// fullscreen goes through the game's own lost-device reset on the next frame.
void DisplaySetMode(const std::string& mode);
// Window size in windowed mode (fit, 720p ... 2160p, WxH): applied at once (game thread).
void DisplaySetWindowSize(const std::string& size);
// Supersampling 1 (off) .. 4: the device is reset at that size on the next frame (game thread).
void DisplaySetSupersampling(int scale);
// For the mouse in the menus (mouse.cpp): the picture's size, whether the game has the screen to itself (no Windows
// pointer then), and a screen position as 0..1 across / down the picture (false outside it).
void DisplayPictureSize(unsigned& w, unsigned& h);
bool DisplayExclusive();
HWND DisplayWindow();   // the game's window, null before it is there
bool DisplayToPicture(POINT screen, float& u, float& v);
