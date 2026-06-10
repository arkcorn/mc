// Chunked voxel world: storage, block access in world coordinates, block
// updates (falling sand, support checks), scheduled and random ticks.
#pragma once
#include "blocks.h"
#include <cstdint>
#include <cstring>
#include <functional>
#include <unordered_map>
#include <vector>

constexpr int CHUNK_X = 16;
constexpr int CHUNK_Y = 128;
constexpr int CHUNK_Z = 16;
constexpr int SEA_LEVEL = 62;

inline int floorDiv(int a, int b) { return (a >= 0) ? a / b : -((-a + b - 1) / b); }
inline uint64_t chunkKey(int cx, int cz) {
    return ((uint64_t)(uint32_t)cx << 32) | (uint32_t)cz;
}

enum ChunkState {
    CS_GENERATED = 1,  // terrain filled, not yet lit (all chunks in the map are >= this)
    CS_LIT = 2,        // sky/block light initialized; meshable
};

struct ChunkMeshGL {
    unsigned vao = 0, vbo = 0, ebo = 0;
    int indexCount = 0;
};

struct Chunk {
    int cx = 0, cz = 0;
    int state = CS_GENERATED;
    bool dirty = false;  // needs (re)meshing
    bool hasMesh = false;
    uint8_t blocks[CHUNK_X * CHUNK_Y * CHUNK_Z];
    uint8_t light[CHUNK_X * CHUNK_Y * CHUNK_Z];  // sky<<4 | block
    uint8_t heightmap[CHUNK_X * CHUNK_Z];        // y of first cell ABOVE the topmost light-blocking block
    uint8_t biomes[CHUNK_X * CHUNK_Z];
    ChunkMeshGL meshSolid, meshWater;
    int meshMinY = 0, meshMaxY = CHUNK_Y;

    Chunk() {
        std::memset(blocks, 0, sizeof(blocks));
        std::memset(light, 0, sizeof(light));
        std::memset(heightmap, 0, sizeof(heightmap));
        std::memset(biomes, 0, sizeof(biomes));
    }
    static int idx(int x, int y, int z) { return (y * CHUNK_Z + z) * CHUNK_X + x; }
    uint8_t block(int x, int y, int z) const { return blocks[idx(x, y, z)]; }
    int sky(int x, int y, int z) const { return light[idx(x, y, z)] >> 4; }
    int blk(int x, int y, int z) const { return light[idx(x, y, z)] & 15; }
    void setSky(int x, int y, int z, int v) {
        uint8_t& l = light[idx(x, y, z)];
        l = (uint8_t)((l & 0x0F) | (v << 4));
    }
    void setBlk(int x, int y, int z, int v) {
        uint8_t& l = light[idx(x, y, z)];
        l = (uint8_t)((l & 0xF0) | v);
    }
    void recomputeHeight(int x, int z) {
        int y = CHUNK_Y - 1;
        while (y >= 0 && blockOpacity(block(x, y, z)) == 0) y--;
        heightmap[z * CHUNK_X + x] = (uint8_t)(y + 1);
    }
    void computeAllHeights() {
        for (int z = 0; z < CHUNK_Z; z++)
            for (int x = 0; x < CHUNK_X; x++) recomputeHeight(x, z);
    }
};

struct ScheduledTick {
    int x, y, z;
    double time;
};

struct World {
    uint32_t seed = 0;
    std::unordered_map<uint64_t, Chunk*> chunks;
    std::vector<ScheduledTick> pendingTicks;
    double now = 0;  // game time in seconds (excludes paused time)
    uint32_t rngState = 12345;

    ~World() {
        for (auto& kv : chunks) delete kv.second;
    }
    uint32_t rng() {
        rngState ^= rngState << 13;
        rngState ^= rngState >> 17;
        rngState ^= rngState << 5;
        return rngState;
    }

    Chunk* chunk(int cx, int cz) const {
        auto it = chunks.find(chunkKey(cx, cz));
        return it == chunks.end() ? nullptr : it->second;
    }
    Chunk* chunkAtWorld(int wx, int wz) const {
        return chunk(floorDiv(wx, CHUNK_X), floorDiv(wz, CHUNK_Z));
    }

    uint8_t block(int x, int y, int z) const {
        if (y < 0) return B_BEDROCK;
        if (y >= CHUNK_Y) return B_AIR;
        Chunk* c = chunkAtWorld(x, z);
        return c ? c->block(x & 15, y, z & 15) : (uint8_t)B_AIR;
    }
    int skyLight(int x, int y, int z) const {
        if (y >= CHUNK_Y) return 15;
        if (y < 0) return 0;
        Chunk* c = chunkAtWorld(x, z);
        return c ? c->sky(x & 15, y, z & 15) : 0;
    }
    int blockLight(int x, int y, int z) const {
        if (y < 0 || y >= CHUNK_Y) return 0;
        Chunk* c = chunkAtWorld(x, z);
        return c ? c->blk(x & 15, y, z & 15) : 0;
    }
    int heightAt(int wx, int wz, int fallback) const {
        Chunk* c = chunkAtWorld(wx, wz);
        return c ? c->heightmap[(wz & 15) * CHUNK_X + (wx & 15)] : fallback;
    }
    uint8_t biomeAt(int wx, int wz) const {
        Chunk* c = chunkAtWorld(wx, wz);
        return c ? c->biomes[(wz & 15) * CHUNK_X + (wx & 15)] : 2;
    }

    // Marks the containing chunk (and adjacent chunks when on a border) as
    // needing a remesh.
    void markDirtyAround(int wx, int wy, int wz);

    // Full edit path: writes the block, updates heightmap + lighting, marks
    // meshes dirty and notifies neighbors (sand falls, torches pop...).
    // Returns false if the position is not editable.
    bool setBlock(int x, int y, int z, uint8_t id);

    // --- multiplayer support ---
    // Fired after every successful setBlock (including cascaded changes like
    // falling sand). The server uses this to record + broadcast edits.
    std::function<void(int, int, int, uint8_t)> onEdit;
    // Joined clients disable cascades; the server simulates them and sends
    // the resulting block changes over the wire.
    bool simulateCascades = true;
    // Edits addressed to chunks that don't exist yet (idx<<8 | blockId),
    // applied when the chunk is generated.
    std::unordered_map<uint64_t, std::vector<uint32_t>> pendingEdits;
    // Network-edit entry point: live edit if the chunk is lit, direct block
    // write if only generated, queued otherwise. Fires onEdit in all cases
    // where something will change.
    void setBlockOrDefer(int x, int y, int z, uint8_t id);
    // Apply queued edits to a freshly generated chunk (before lighting).
    void applyPendingTo(Chunk* c);

    void scheduleTick(int x, int y, int z, double delay) {
        pendingTicks.push_back({x, y, z, now + delay});
    }
    void runScheduledTicks();
    // grass spread / death around the player
    void runRandomTicks(int centerCx, int centerCz, int radiusChunks);

    void notifyNeighbors(int x, int y, int z);
    void blockUpdate(int x, int y, int z);
};
