#include "particles.h"
#include "blocks.h"
#include "noise.h"
#include "textures.h"
#include "world.h"
#include <cmath>

void Particles::spawnBlockBreak(World& w, int x, int y, int z, uint8_t blockId) {
    const BlockDef& def = blockDef(blockId);
    int tile = def.tiles[0];
    int tu = (tile % ATLAS_TILES) * TILE_PX, tv = (tile / ATLAS_TILES) * TILE_PX;
    int sky = w.skyLight(x, y, z), blk = w.blockLight(x, y, z);
    uint32_t rnd = hashCoords3(x, y, z, 0x9A47C0DEu) ^ (uint32_t)(w.now * 1000);

    for (int i = 0; i < 40; i++) {
        rnd = hashU32(rnd + 1);
        float rx = hashToFloat(rnd);
        rnd = hashU32(rnd + 1);
        float ry = hashToFloat(rnd);
        rnd = hashU32(rnd + 1);
        float rz = hashToFloat(rnd);
        rnd = hashU32(rnd + 1);
        float rs = hashToFloat(rnd);

        Particle p;
        p.pos = {x + 0.1f + rx * 0.8f, y + 0.1f + ry * 0.8f, z + 0.1f + rz * 0.8f};
        Vec3 fromCenter = {p.pos.x - (x + 0.5f), p.pos.y - (y + 0.5f), p.pos.z - (z + 0.5f)};
        p.vel = fromCenter * (3.0f + rs * 3.0f);
        p.vel.y += 2.5f + rs * 2.0f;
        p.size = 0.06f + rs * 0.07f;
        p.maxLife = p.life = 0.5f + rs * 0.7f;
        p.u = (uint16_t)(tu + (int)(rx * 12));
        p.v = (uint16_t)(tv + (int)(rz * 12));
        p.sky = (uint8_t)sky;
        p.blk = (uint8_t)blk;
        list.push_back(p);
    }
    if (list.size() > 4000) list.erase(list.begin(), list.begin() + (list.size() - 4000));
}

void Particles::update(World& w, float dt) {
    for (size_t i = 0; i < list.size();) {
        Particle& p = list[i];
        p.life -= dt;
        if (p.life <= 0) {
            list[i] = list.back();
            list.pop_back();
            continue;
        }
        p.vel.y -= 18.0f * dt;
        Vec3 np = p.pos + p.vel * dt;
        // simple collision: stop on solid cells
        if (blockSolid(w.block((int)std::floor(np.x), (int)std::floor(p.pos.y),
                               (int)std::floor(p.pos.z))))
            { p.vel.x = 0; np.x = p.pos.x; }
        if (blockSolid(w.block((int)std::floor(np.x), (int)std::floor(np.y),
                               (int)std::floor(p.pos.z))))
            { if (p.vel.y < 0) { p.vel.x *= 0.6f; p.vel.z *= 0.6f; } p.vel.y = 0; np.y = p.pos.y; }
        if (blockSolid(w.block((int)std::floor(np.x), (int)std::floor(np.y),
                               (int)std::floor(np.z))))
            { p.vel.z = 0; np.z = p.pos.z; }
        p.pos = np;
        p.sky = (uint8_t)w.skyLight((int)std::floor(p.pos.x), (int)std::floor(p.pos.y),
                                    (int)std::floor(p.pos.z));
        p.blk = (uint8_t)w.blockLight((int)std::floor(p.pos.x), (int)std::floor(p.pos.y),
                                      (int)std::floor(p.pos.z));
        i++;
    }
}
