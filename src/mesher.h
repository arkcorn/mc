// Chunk meshing: solid pass (opaque + alpha-tested cutouts + lava) and a
// translucent water pass. Smooth lighting and ambient occlusion are baked
// per-vertex, Minecraft style; biome tints and per-face directional shading
// are baked into the vertex color.
#pragma once
#include "world.h"
#include <cstdint>
#include <vector>

// 20 bytes per vertex.
struct ChunkVert {
    int16_t x, y, z;      // position relative to chunk origin, in 1/16 block units
    uint16_t u, v;        // texture coords in atlas pixels (0..256)
    uint8_t sky, blk;     // light levels 0..15
    uint8_t ao;           // 0..3
    uint8_t flags;        // unused/reserved
    uint8_t r, g, b, a;   // tint * face shade
    uint8_t _pad[2];
};
static_assert(sizeof(ChunkVert) == 20, "vertex packing");

struct MeshData {
    std::vector<ChunkVert> verts;
    std::vector<uint32_t> indices;
    int minY = CHUNK_Y, maxY = 0;
    bool empty() const { return indices.empty(); }
};

// Requires the chunk and its 8 neighbors to be CS_LIT.
void meshChunk(const World& w, Chunk* c, MeshData& solid, MeshData& water);
