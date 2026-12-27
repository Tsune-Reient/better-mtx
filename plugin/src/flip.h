// Windows' newer way of showing a window's picture (Direct3D 9Ex, "flip"): the picture is handed over as it is instead of being copied, and a
// borderless window can go straight to the screen. Direct3D 9Ex has no managed textures, which the game uses for everything: each becomes a
// texture of the card's with a twin in ordinary memory that the game reads and writes, copied across when it has finished writing.
#pragma once
struct IDirect3D9;
struct IDirect3DDevice9;

IDirect3D9* FlipCreate9(unsigned sdk);        // null: not there, the usual way then
bool FlipOn();                                // the device is a 9Ex one
void FlipInstall(IDirect3DDevice9* dev);      // the texture and buffer hooks
void FlipFailed();                            // the device couldn't be made: the usual way
