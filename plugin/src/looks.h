#pragma once

// A look for each place (1.6, part of Realistic Lighting; user 2026-12-27: "can we do something for all the freeroam maps, and other
// arenas/areas so we can try and match the lighting and vibe with the location"). The game's levels keep their own painted light; this
// goes over the finished picture (Mood in photo.hlsl) and puts the place's air between the camera and what is far away (PS_Haze).
struct PlaceLook {
    const char* level = nullptr;                          // level_X; null: no look
    float tint[3] = {1, 1, 1}, lift = 0;                  // over everything, most in the shade; the dark parts up (+) or down (-)
    float colour = 1, leaf = 0, contrast = 1;             // 1 = the game's own; leaves greener 0..1; round the middle
    float haze[3] = {1, 1, 1}, hazeMost = 0;              // its colour in the shade; how much of it at the most (0 none)
    float hazeFar = 6000, hazeSky = 0, hazeSun = 0;       // inches until two thirds of that; on the sky at the horizon 0..1; the sun's glow in it
    float spots = 0, beams = 0;                           // sun through gaps in the leaves: how much brighter it makes the ground, and the air (PS_Dapple)
    float wide = 1100;                                    // inches until the gaps repeat: up to 3000 light through leaves (canopy.h), about 5000 the soft light between clouds, for open ground
    float crisp = 1;                                      // Surface Detail's bumps, grain and shine on the ground and walls: 1 as made
    float sunAt = 0, sunUp = 0, shade = 0.75f; bool overcast = false;            // where its sky has the sun: degrees round from +z to +x, and up (0: not known, none); how deep the shadows it throws are
    // An arena at night or under a roof (PS_Arena): how much the floodlights make of it 0..1, how much they show in the air, their colour
    float arena = 0, beam = 0, lamp[3] = {1.0f, 0.98f, 0.94f};
    // Ground Fog (fog.cpp): how thick it lies here by itself (0 none; 1 hides two thirds of what is 25 m off), its height (inches), how it drifts
    // (inches/s), how much dust the bikes leave hanging, the most of it all, its colour
    float mist = 0, mistHigh = 45, wind = 12, dust = 0.8f, mistMost = 0.7f, mistRgb[3] = {0.7f, 0.72f, 0.7f};
    float tall = 0, tallHigh = 400;                       // the same air higher up, thinner: in 1000 inches, and its height. Seen from above and far off
};
// The look of the level being ridden, null for none (the front end, the PSP tracks).
const PlaceLook* LookHere();
