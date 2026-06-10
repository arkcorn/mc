// Seeded gradient (Perlin) noise, 2D and 3D, plus fractal Brownian motion.
#pragma once
#include <cstdint>

uint32_t hashU32(uint32_t x);
// Stateless integer hash of 2D/3D coordinates with a seed; used for
// deterministic per-column decoration placement.
uint32_t hashCoords2(int x, int z, uint32_t seed);
uint32_t hashCoords3(int x, int y, int z, uint32_t seed);
// Uniform float in [0,1) from a hash.
inline float hashToFloat(uint32_t h) { return (h >> 8) * (1.0f / 16777216.0f); }

struct PerlinNoise {
    uint8_t perm[512];

    explicit PerlinNoise(uint32_t seed = 0);
    // ~[-1, 1]
    float noise2(float x, float y) const;
    float noise3(float x, float y, float z) const;
    // fbm: sum of octaves, normalized to ~[-1, 1]
    float fbm2(float x, float y, int octaves, float lacunarity = 2.0f, float gain = 0.5f) const;
    float fbm3(float x, float y, float z, int octaves, float lacunarity = 2.0f, float gain = 0.5f) const;
};
