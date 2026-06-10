// Block-break particle system (CPU simulated, billboarded at render time).
#pragma once
#include "vmath.h"
#include <cstdint>
#include <vector>

struct World;

struct Particle {
    Vec3 pos, vel;
    float size;
    float life, maxLife;
    uint16_t u, v;        // top-left of a 4x4 px patch in the atlas
    uint8_t sky, blk;     // sampled light
};

struct Particles {
    std::vector<Particle> list;
    void spawnBlockBreak(World& w, int x, int y, int z, uint8_t blockId);
    void update(World& w, float dt);
};
