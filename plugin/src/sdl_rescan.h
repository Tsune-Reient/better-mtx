#pragma once
#include <SDL3/SDL.h>
// SDL looks at a controller once, when it arrives. One that another program held then (DS4Windows, even stopped) stays unseen
// after it is let go: switching SDL's own drivers off and on makes it look again. SDL thread, only while no controller is open.
inline void SdlLookAgain() {
    SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI, "0");
    SDL_UpdateGamepads();
    SDL_ResetHint(SDL_HINT_JOYSTICK_HIDAPI);
    SDL_UpdateGamepads();
}
