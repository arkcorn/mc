#include "noise.h"
#include <cmath>

uint32_t hashU32(uint32_t x) {
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    x ^= x >> 16;
    return x;
}

uint32_t hashCoords2(int x, int z, uint32_t seed) {
    uint32_t h = seed;
    h = hashU32(h ^ (uint32_t)x);
    h = hashU32(h ^ (uint32_t)z);
    return h;
}

uint32_t hashCoords3(int x, int y, int z, uint32_t seed) {
    uint32_t h = seed;
    h = hashU32(h ^ (uint32_t)x);
    h = hashU32(h ^ (uint32_t)y);
    h = hashU32(h ^ (uint32_t)z);
    return h;
}

PerlinNoise::PerlinNoise(uint32_t seed) {
    for (int i = 0; i < 256; i++) perm[i] = (uint8_t)i;
    // Fisher-Yates shuffle driven by the seed
    uint32_t state = seed * 0x9E3779B9u + 1;
    for (int i = 255; i > 0; i--) {
        state = hashU32(state);
        int j = state % (i + 1);
        uint8_t t = perm[i];
        perm[i] = perm[j];
        perm[j] = t;
    }
    for (int i = 0; i < 256; i++) perm[256 + i] = perm[i];
}

static inline float fade(float t) { return t * t * t * (t * (t * 6 - 15) + 10); }
static inline float lerpV(float t, float a, float b) { return a + t * (b - a); }

static inline float grad2(int h, float x, float y) {
    switch (h & 7) {
        case 0: return  x + y;
        case 1: return -x + y;
        case 2: return  x - y;
        case 3: return -x - y;
        case 4: return  x;
        case 5: return -x;
        case 6: return  y;
        default: return -y;
    }
}

static inline float grad3(int h, float x, float y, float z) {
    h &= 15;
    float u = h < 8 ? x : y;
    float v = h < 4 ? y : (h == 12 || h == 14 ? x : z);
    return ((h & 1) ? -u : u) + ((h & 2) ? -v : v);
}

float PerlinNoise::noise2(float x, float y) const {
    int X = (int)std::floor(x) & 255;
    int Y = (int)std::floor(y) & 255;
    x -= std::floor(x);
    y -= std::floor(y);
    float u = fade(x), v = fade(y);
    int a = perm[X] + Y, b = perm[X + 1] + Y;
    float res = lerpV(v,
        lerpV(u, grad2(perm[a], x, y), grad2(perm[b], x - 1, y)),
        lerpV(u, grad2(perm[a + 1], x, y - 1), grad2(perm[b + 1], x - 1, y - 1)));
    return res;
}

float PerlinNoise::noise3(float x, float y, float z) const {
    int X = (int)std::floor(x) & 255;
    int Y = (int)std::floor(y) & 255;
    int Z = (int)std::floor(z) & 255;
    x -= std::floor(x);
    y -= std::floor(y);
    z -= std::floor(z);
    float u = fade(x), v = fade(y), w = fade(z);
    int A = perm[X] + Y, AA = perm[A] + Z, AB = perm[A + 1] + Z;
    int B = perm[X + 1] + Y, BA = perm[B] + Z, BB = perm[B + 1] + Z;
    return lerpV(w,
        lerpV(v,
            lerpV(u, grad3(perm[AA], x, y, z),         grad3(perm[BA], x - 1, y, z)),
            lerpV(u, grad3(perm[AB], x, y - 1, z),     grad3(perm[BB], x - 1, y - 1, z))),
        lerpV(v,
            lerpV(u, grad3(perm[AA + 1], x, y, z - 1),     grad3(perm[BA + 1], x - 1, y, z - 1)),
            lerpV(u, grad3(perm[AB + 1], x, y - 1, z - 1), grad3(perm[BB + 1], x - 1, y - 1, z - 1))));
}

float PerlinNoise::fbm2(float x, float y, int octaves, float lacunarity, float gain) const {
    float sum = 0, amp = 1, freq = 1, norm = 0;
    for (int i = 0; i < octaves; i++) {
        sum += amp * noise2(x * freq, y * freq);
        norm += amp;
        amp *= gain;
        freq *= lacunarity;
    }
    return sum / norm;
}

float PerlinNoise::fbm3(float x, float y, float z, int octaves, float lacunarity, float gain) const {
    float sum = 0, amp = 1, freq = 1, norm = 0;
    for (int i = 0; i < octaves; i++) {
        sum += amp * noise3(x * freq, y * freq, z * freq);
        norm += amp;
        amp *= gain;
        freq *= lacunarity;
    }
    return sum / norm;
}
