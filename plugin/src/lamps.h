#pragma once
#include <vector>

// The lamps of a place at night or indoors (1.6; user 2026-12-27: "apply the same lens flare effect for stage lights at night, with its matching glow"):
// the game hangs a halo of added light on every one of them, and those are found in the level's meshes.
struct Lamp { float at[3], size, rgb[3]; };   // inches; the halo's radius; its colour, the strongest channel 1
const std::vector<Lamp>& LampsHere();
