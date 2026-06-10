// Procedural terrain: biomes from temperature/moisture noise, fbm heightmap
// with ridged mountains, 3D-noise caves with lava pools, ore veins, trees,
// cacti and plants. Fully deterministic from the world seed, so chunks can
// be generated on worker threads with no shared state. Tree placement is
// computed from pure functions of (x,z), letting each chunk stamp the parts
// of neighboring chunks' trees that overlap it.
#pragma once
#include "noise.h"
#include "world.h"

enum Biome : uint8_t {
    BIOME_OCEAN,
    BIOME_BEACH,
    BIOME_PLAINS,
    BIOME_FOREST,
    BIOME_DESERT,
    BIOME_TUNDRA,
    BIOME_MOUNTAINS,
    BIOME_COUNT
};

const char* biomeName(uint8_t b);
// Per-biome grass / foliage tints (RGB 0..255), Minecraft-like.
void biomeGrassColor(uint8_t b, uint8_t rgb[3]);
void biomeFoliageColor(uint8_t b, uint8_t rgb[3]);

struct WorldGen {
    uint32_t seed;
    PerlinNoise continental, ridges, mountainMask, detail, temperature, moisture,
        cave1, cave2, cave3, flowerPatch;

    explicit WorldGen(uint32_t seed_);

    int surfaceHeight(int x, int z) const;
    uint8_t biomeFor(int x, int z, int h) const;
    bool carved(int x, int y, int z, int surfH) const;

    void generate(Chunk* c) const;  // thread-safe
};
