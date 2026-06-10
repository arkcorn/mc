// Procedural generation of the 256x256 block-texture atlas (16x16 tiles of
// 16x16 px), animated water/lava frames, and sun/moon sprites. No image
// files are used anywhere in the project.
#pragma once
#include <cstdint>

constexpr int TILE_PX = 16;
constexpr int ATLAS_TILES = 16;
constexpr int ATLAS_PX = TILE_PX * ATLAS_TILES;  // 256

void buildAtlas(uint8_t* rgba /* ATLAS_PX*ATLAS_PX*4 */, uint32_t seed);

constexpr int LIQUID_FRAMES = 32;
void buildWaterFrame(int frame, uint8_t* rgba /* 16*16*4 */);
void buildLavaFrame(int frame, uint8_t* rgba /* 16*16*4 */);

constexpr int CELESTIAL_PX = 32;
void buildSunTexture(uint8_t* rgba /* 32*32*4 */);
void buildMoonTexture(uint8_t* rgba /* 32*32*4 */);
