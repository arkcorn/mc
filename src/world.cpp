#include "world.h"
#include "light.h"
#include <algorithm>

void World::markDirtyAround(int wx, int wy, int wz) {
    (void)wy;
    int cx = floorDiv(wx, CHUNK_X), cz = floorDiv(wz, CHUNK_Z);
    int lx = wx & 15, lz = wz & 15;
    for (int dz = -1; dz <= 1; dz++)
        for (int dx = -1; dx <= 1; dx++) {
            if (dx == -1 && lx != 0) continue;
            if (dx == 1 && lx != 15) continue;
            if (dz == -1 && lz != 0) continue;
            if (dz == 1 && lz != 15) continue;
            Chunk* c = chunk(cx + dx, cz + dz);
            if (c) c->dirty = true;
        }
}

bool World::setBlock(int x, int y, int z, uint8_t id) {
    if (y < 0 || y >= CHUNK_Y) return false;
    Chunk* c = chunkAtWorld(x, z);
    if (!c || c->state < CS_LIT) return false;
    int lx = x & 15, lz = z & 15;
    uint8_t old = c->block(lx, y, lz);
    if (old == id) return false;
    c->blocks[Chunk::idx(lx, y, lz)] = id;

    // heightmap
    int col = lz * CHUNK_X + lx;
    int h = c->heightmap[col];
    if (blockOpacity(id) > 0 && y >= h)
        c->heightmap[col] = (uint8_t)(y + 1);
    else if (blockOpacity(id) == 0 && y == h - 1)
        c->recomputeHeight(lx, lz);

    lightOnBlockChanged(*this, x, y, z, old, id);
    markDirtyAround(x, y, z);
    if (simulateCascades) {
        notifyNeighbors(x, y, z);
        blockUpdate(x, y, z);  // e.g. sand placed in mid-air falls immediately
    }
    if (onEdit) onEdit(x, y, z, id);
    return true;
}

void World::setBlockOrDefer(int x, int y, int z, uint8_t id) {
    if (y < 0 || y >= CHUNK_Y) return;
    Chunk* c = chunkAtWorld(x, z);
    if (c && c->state >= CS_LIT) {
        setBlock(x, y, z, id);  // fires onEdit itself on success
        return;
    }
    if (c) {
        // generated but not lit yet: write straight into the block array;
        // lighting and meshing will pick it up later
        int lx = x & 15, lz = z & 15;
        if (c->blocks[Chunk::idx(lx, y, lz)] == id) return;
        c->blocks[Chunk::idx(lx, y, lz)] = id;
        c->recomputeHeight(lx, lz);
        c->dirty = true;
        if (onEdit) onEdit(x, y, z, id);
        return;
    }
    uint32_t idx = (uint32_t)Chunk::idx(x & 15, y, z & 15);
    pendingEdits[chunkKey(floorDiv(x, CHUNK_X), floorDiv(z, CHUNK_Z))]
        .push_back((idx << 8) | id);
    if (onEdit) onEdit(x, y, z, id);
}

void World::applyPendingTo(Chunk* c) {
    auto it = pendingEdits.find(chunkKey(c->cx, c->cz));
    if (it == pendingEdits.end()) return;
    for (uint32_t packed : it->second)
        c->blocks[packed >> 8] = (uint8_t)(packed & 0xFF);
    pendingEdits.erase(it);
    c->computeAllHeights();
    c->dirty = true;
}

void World::notifyNeighbors(int x, int y, int z) {
    static const int D[6][3] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0},
                                {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
    for (auto& d : D) blockUpdate(x + d[0], y + d[1], z + d[2]);
}

void World::blockUpdate(int x, int y, int z) {
    uint8_t id = block(x, y, z);
    const BlockDef& def = blockDef(id);

    if (def.gravity) {
        uint8_t below = block(x, y - 1, z);
        if (!blockSolid(below) && y > 0) scheduleTick(x, y, z, 0.15);
        return;
    }
    bool ok = true;
    uint8_t below = block(x, y - 1, z);
    switch (def.support) {
        case SUP_SOIL:
            ok = below == B_GRASS || below == B_DIRT || below == B_SNOWY_GRASS;
            break;
        case SUP_SAND: ok = below == B_SAND; break;
        case SUP_SAND_CACTUS: ok = below == B_SAND || below == B_CACTUS; break;
        case SUP_SOLID_TOP: ok = blockSolid(below) && blockOpaque(below); break;
        default: break;
    }
    if (!ok) setBlock(x, y, z, B_AIR);
}

void World::runScheduledTicks() {
    for (size_t i = 0; i < pendingTicks.size();) {
        if (pendingTicks[i].time > now) {
            i++;
            continue;
        }
        ScheduledTick t = pendingTicks[i];
        pendingTicks[i] = pendingTicks.back();
        pendingTicks.pop_back();

        uint8_t id = block(t.x, t.y, t.z);
        if (blockDef(id).gravity) {
            uint8_t below = block(t.x, t.y - 1, t.z);
            if (!blockSolid(below) && t.y > 0) {
                setBlock(t.x, t.y, t.z, B_AIR);
                setBlock(t.x, t.y - 1, t.z, id);  // blockUpdate reschedules if still unsupported
            }
        }
    }
}

void World::runRandomTicks(int centerCx, int centerCz, int radiusChunks) {
    for (int dz = -radiusChunks; dz <= radiusChunks; dz++)
        for (int dx = -radiusChunks; dx <= radiusChunks; dx++) {
            Chunk* c = chunk(centerCx + dx, centerCz + dz);
            if (!c || c->state < CS_LIT) continue;
            for (int n = 0; n < 3; n++) {
                uint32_t r = rng();
                int lx = r & 15, lz = (r >> 4) & 15, y = (r >> 8) % CHUNK_Y;
                int wx = c->cx * CHUNK_X + lx, wz = c->cz * CHUNK_Z + lz;
                uint8_t id = c->block(lx, y, lz);
                if (id == B_GRASS) {
                    // dies under an opaque block
                    if (blockOpacity(block(wx, y + 1, wz)) >= 13)
                        setBlock(wx, y, wz, B_DIRT);
                } else if (id == B_DIRT) {
                    // spreads from adjacent grass when open above
                    if (blockOpacity(block(wx, y + 1, wz)) != 0) continue;
                    uint32_t r2 = rng();
                    int ox = (int)(r2 % 3) - 1, oy = (int)((r2 >> 2) % 3) - 1,
                        oz = (int)((r2 >> 4) % 3) - 1;
                    if (block(wx + ox, y + oy, wz + oz) == B_GRASS &&
                        skyLight(wx, y + 1, wz) >= 6)
                        setBlock(wx, y, wz, B_GRASS);
                }
            }
        }
}
