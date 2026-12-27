#pragma once
#include <windows.h>

// Warning when a controller mapper is at work (see mapper.cpp). [Controls] MapperWarning.
void MapperPoll();                                        // game thread, every frame
bool MapperOpen();                                        // the box is on the screen
bool __cdecl MTXE_MapperText(void* params, void* script);
bool __cdecl MTXE_MapperClosed(void* params, void* script);
void MapperTestShow();                                    // background test: as if DS4Windows and Steam Input had been found
