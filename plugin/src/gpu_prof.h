// Background tests, prof: the graphics card's time for every pass of a frame, by its name. Nothing outside tests.
#pragma once
struct IDirect3DDevice9;
void ProfMark(IDirect3DDevice9* d, const char* name);   // what was drawn since the last mark counts as name
void ProfFrame(IDirect3DDevice9* d);                    // right before Present
void ProfRelease();
