#pragma once
#include <cstdint>
#include <string>

struct SurfaceMap;
struct BigTexture;

// Surface Detail's maps kept on the disk (user 2026-12-27: "For the normals, we can precache them so you dont have to load everytime"):
// BetterMTX-maps.cache beside the settings. Made on the player's own PC from the textures the game loads, never shipped.
// Only the maps' own thread (surface.cpp) calls Get and Put.
void MapCacheFolder(const std::string& folder);                                  // where; before the first map
uint64_t MapCacheKey(const void* raw, size_t bytes, int w, int h, int format);   // a texture's: by its picture, so a mod's texture has its own
bool MapCacheGet(uint64_t key, SurfaceMap& out);
void MapCachePut(uint64_t key, const SurfaceMap& m);
// the sharper textures (upscale.h), in BetterMTX-textures.cache
bool BigCacheGet(uint64_t key, BigTexture& out);
void BigCachePut(uint64_t key, const BigTexture& t);
void BigCacheCounts(int& found, int& made, double& mb);
void MapCacheCounts(int& found, int& made, double& mb);
