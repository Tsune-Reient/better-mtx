#pragma once
#include <cstdint>

// Up up down down left right left right B A Start, on a controller or with the arrow keys, B, A and Enter: every track, bike and rider is open until the
// game is closed (user 2026-12-27: "a secret konami code where it just unlocks every map in the game for testing"). Saves aren't touched.
void KonamiTick(uint8_t* pad);   // player 1's packet, after everything else has written it (patches.cpp)
