// Minecraft-style voxel lighting: a 0..15 sky channel propagated down from
// the open sky (no attenuation straight down at full strength) and a 0..15
// block channel emitted by torches/lava/glowstone, both spread by BFS flood
// fill with per-block attenuation and properly removed on edits.
#pragma once
#include <cstdint>

struct World;
struct Chunk;

// Initial lighting of a freshly generated chunk. Requires the 8 neighbor
// chunks to be present in the world map. Sets chunk state to CS_LIT.
void lightInitChunk(World& w, Chunk* c);

// Incremental relight after a single block change at (x,y,z).
void lightOnBlockChanged(World& w, int x, int y, int z, uint8_t oldId, uint8_t newId);
