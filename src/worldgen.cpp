#include "worldgen.h"
#include "vmath.h"
#include <algorithm>
#include <cmath>

const char* biomeName(uint8_t b) {
    static const char* names[BIOME_COUNT] = {"Ocean",  "Beach",  "Plains", "Forest",
                                             "Desert", "Tundra", "Mountains"};
    return b < BIOME_COUNT ? names[b] : "?";
}

void biomeGrassColor(uint8_t b, uint8_t rgb[3]) {
    static const uint8_t c[BIOME_COUNT][3] = {
        {145, 189, 89},  // ocean
        {145, 189, 89},  // beach
        {145, 189, 89},  // plains
        {121, 192, 90},  // forest
        {191, 183, 85},  // desert
        {128, 180, 151}, // tundra
        {138, 182, 137}, // mountains
    };
    rgb[0] = c[b][0]; rgb[1] = c[b][1]; rgb[2] = c[b][2];
}

void biomeFoliageColor(uint8_t b, uint8_t rgb[3]) {
    static const uint8_t c[BIOME_COUNT][3] = {
        {119, 171, 47},
        {119, 171, 47},
        {119, 171, 47},
        {89, 176, 60},
        {174, 164, 42},
        {96, 161, 123},
        {88, 162, 113},
    };
    rgb[0] = c[b][0]; rgb[1] = c[b][1]; rgb[2] = c[b][2];
}

WorldGen::WorldGen(uint32_t s)
    : seed(s),
      continental(s ^ 0xC0117EE7u),
      ridges(s ^ 0x51DEC0DEu),
      mountainMask(s ^ 0x3A55EEDu),
      detail(s ^ 0xD37A11u),
      temperature(s ^ 0x7E3D9A1u),
      moisture(s ^ 0x30157u),
      cave1(s ^ 0xCAFE1u),
      cave2(s ^ 0xCAFE2u),
      cave3(s ^ 0xCAFE3u),
      flowerPatch(s ^ 0xF10E5u) {}

int WorldGen::surfaceHeight(int x, int z) const {
    float fx = (float)x, fz = (float)z;
    float base = continental.fbm2(fx / 380.0f, fz / 380.0f, 5);
    float h = 64.0f + base * 21.0f;

    float r = 1.0f - std::fabs(ridges.fbm2(fx / 230.0f, fz / 230.0f, 4));
    float mask = smoothstepf(0.18f, 0.65f, mountainMask.fbm2(fx / 520.0f, fz / 520.0f, 3));
    h += r * r * 52.0f * mask;

    h += detail.fbm2(fx / 28.0f, fz / 28.0f, 3) * 3.5f;
    return std::clamp((int)h, 4, CHUNK_Y - 12);
}

uint8_t WorldGen::biomeFor(int x, int z, int h) const {
    if (h < SEA_LEVEL - 3) return BIOME_OCEAN;
    float t = temperature.fbm2(x / 620.0f, z / 620.0f, 3) * 0.5f + 0.5f;
    float m = moisture.fbm2(x / 480.0f, z / 480.0f, 3) * 0.5f + 0.5f;
    if (h > 92) return BIOME_MOUNTAINS;
    if (h <= SEA_LEVEL + 2) return BIOME_BEACH;
    if (t < 0.34f) return BIOME_TUNDRA;
    if (t > 0.62f && m < 0.42f) return BIOME_DESERT;
    if (m > 0.52f) return BIOME_FOREST;
    return BIOME_PLAINS;
}

bool WorldGen::carved(int x, int y, int z, int surfH) const {
    if (y <= 4 || y > surfH + 1) return false;
    // don't cut tunnels into the ocean floor near the water
    if (surfH < SEA_LEVEL && y > surfH - 10) return false;

    float fx = (float)x, fy = (float)y, fz = (float)z;
    // spaghetti tunnels: intersection of two noise "ribbons"
    float w = 0.085f + 0.030f * (1.0f - std::min(1.0f, fy / 96.0f));
    float a = cave1.fbm3(fx / 88.0f, fy / 44.0f, fz / 88.0f, 2);
    if (std::fabs(a) < w) {
        float b = cave2.fbm3(fx / 88.0f, fy / 44.0f, fz / 88.0f, 2);
        if (std::fabs(b) < w) return true;
    }
    // cheese caverns deep underground
    if (y < surfH - 8) {
        float cz = cave3.fbm3(fx / 110.0f, fy / 56.0f, fz / 110.0f, 3);
        if (cz > 0.40f) return true;
    }
    return false;
}

namespace {

// Writes a block into chunk c if (wx,wy,wz) lies inside it.
inline void stamp(Chunk* c, int wx, int wy, int wz, uint8_t id, bool onlyAir) {
    if (wy < 0 || wy >= CHUNK_Y) return;
    int lx = wx - c->cx * CHUNK_X, lz = wz - c->cz * CHUNK_Z;
    if (lx < 0 || lx >= CHUNK_X || lz < 0 || lz >= CHUNK_Z) return;
    uint8_t& b = c->blocks[Chunk::idx(lx, wy, lz)];
    if (onlyAir && b != B_AIR) return;
    // trunks may punch through leaves/plants but not terrain
    if (!onlyAir && b != B_AIR && !blockIsLeaves(b) && blockDef(b).geom != GEOM_CROSS) return;
    b = id;
}

void stampOakTree(Chunk* c, int wx, int h, int wz, uint32_t rnd, bool birch) {
    uint8_t log = birch ? B_BIRCH_LOG : B_OAK_LOG;
    uint8_t leaf = birch ? B_BIRCH_LEAVES : B_OAK_LEAVES;
    int trunkH = (birch ? 5 : 4) + (int)(rnd % 3);
    int top = h + trunkH;
    // canopy: radius-2 layers, then radius-1 cap
    for (int y = top - 2; y <= top - 1; y++)
        for (int dz = -2; dz <= 2; dz++)
            for (int dx = -2; dx <= 2; dx++) {
                if (dx == 0 && dz == 0) continue;
                if (std::abs(dx) == 2 && std::abs(dz) == 2 &&
                    (hashCoords3(wx + dx, y, wz + dz, 0x7EAFu) & 3) == 0)
                    continue;  // ragged corners
                stamp(c, wx + dx, y, wz + dz, leaf, true);
            }
    for (int dz = -1; dz <= 1; dz++)
        for (int dx = -1; dx <= 1; dx++) {
            if (std::abs(dx) == 1 && std::abs(dz) == 1) {
                if ((hashCoords3(wx + dx, top, wz + dz, 0x7EB0u) & 1) == 0)
                    stamp(c, wx + dx, top, wz + dz, leaf, true);
                continue;
            }
            stamp(c, wx + dx, top, wz + dz, leaf, true);
        }
    stamp(c, wx, top + 1, wz, leaf, true);
    stamp(c, wx + 1, top + 1, wz, leaf, true);
    stamp(c, wx - 1, top + 1, wz, leaf, true);
    stamp(c, wx, top + 1, wz + 1, leaf, true);
    stamp(c, wx, top + 1, wz - 1, leaf, true);
    for (int y = h; y < top; y++) stamp(c, wx, y, wz, log, false);
}

void stampSpruceTree(Chunk* c, int wx, int h, int wz, uint32_t rnd) {
    int trunkH = 7 + (int)(rnd % 3);
    int top = h + trunkH;
    stamp(c, wx, top + 1, wz, B_SPRUCE_LEAVES, true);
    for (int y = top; y >= h + 2; y--) {
        int layer = top - y;
        int r = (layer % 2 == 0) ? 1 : 2;
        if (layer == 0) r = 1;
        if (y < h + 4) r = 2;
        for (int dz = -r; dz <= r; dz++)
            for (int dx = -r; dx <= r; dx++) {
                if (dx == 0 && dz == 0) continue;
                if (r == 2 && std::abs(dx) == 2 && std::abs(dz) == 2) continue;
                if (r == 1 && layer % 2 == 1) continue;  // skip-ring rhythm
                stamp(c, wx + dx, y, wz + dz, B_SPRUCE_LEAVES, true);
            }
    }
    for (int y = h; y < top + 1; y++) stamp(c, wx, y, wz, B_SPRUCE_LOG, false);
}

}  // namespace

void WorldGen::generate(Chunk* c) const {
    const int bx = c->cx * CHUNK_X, bz = c->cz * CHUNK_Z;

    // ----- terrain columns -----
    for (int z = 0; z < CHUNK_Z; z++)
        for (int x = 0; x < CHUNK_X; x++) {
            int wx = bx + x, wz = bz + z;
            int h = surfaceHeight(wx, wz);
            uint8_t biome = biomeFor(wx, wz, h);
            c->biomes[z * CHUNK_X + x] = biome;

            for (int y = 0; y < CHUNK_Y; y++) {
                uint8_t id = B_AIR;
                if (y == 0) {
                    id = B_BEDROCK;
                } else if (y <= 3 && hashToFloat(hashCoords3(wx, y, wz, seed ^ 0xBEDu)) <
                                         0.75f - 0.2f * y) {
                    id = B_BEDROCK;
                } else if (y < h - 4) {
                    id = B_STONE;
                } else if (y < h - 1) {
                    switch (biome) {
                        case BIOME_DESERT: id = (y >= h - 3) ? B_SAND : B_SANDSTONE; break;
                        case BIOME_BEACH:
                        case BIOME_OCEAN: id = B_SAND; break;
                        case BIOME_MOUNTAINS: id = B_STONE; break;
                        default: id = B_DIRT; break;
                    }
                } else if (y == h - 1) {
                    switch (biome) {
                        case BIOME_DESERT:
                        case BIOME_BEACH: id = B_SAND; break;
                        case BIOME_OCEAN:
                            id = hashToFloat(hashCoords2(wx, wz, seed ^ 0x6Au)) < 0.35f
                                     ? B_GRAVEL
                                     : B_SAND;
                            break;
                        case BIOME_TUNDRA: id = B_SNOWY_GRASS; break;
                        case BIOME_MOUNTAINS:
                            id = h > 104 ? B_SNOW_BLOCK : (h > 96 ? B_STONE : B_GRASS);
                            break;
                        default: id = B_GRASS; break;
                    }
                } else if (y < SEA_LEVEL) {
                    id = B_WATER;
                }
                c->blocks[Chunk::idx(x, y, z)] = id;
            }

            // caves
            for (int y = 5; y <= h + 1 && y < CHUNK_Y; y++) {
                uint8_t cur = c->block(x, y, z);
                if (cur != B_STONE && cur != B_DIRT && cur != B_GRASS &&
                    cur != B_SAND && cur != B_SANDSTONE && cur != B_SNOWY_GRASS &&
                    cur != B_GRAVEL)
                    continue;
                if (carved(wx, y, wz, h))
                    c->blocks[Chunk::idx(x, y, z)] = (y <= 10) ? B_LAVA : B_AIR;
            }
        }

    // ----- ore veins (random walks, clipped to this chunk) -----
    struct OreSpec { uint8_t id; int count, sizeMin, sizeMax, yMin, yMax; };
    static const OreSpec ORES[] = {
        {B_COAL_ORE,     14, 6, 16, 8, 100},
        {B_IRON_ORE,     10, 4, 9,  6, 60},
        {B_GOLD_ORE,      4, 3, 7,  6, 32},
        {B_REDSTONE_ORE,  6, 4, 8,  6, 15},
        {B_DIAMOND_ORE,   3, 3, 7,  6, 15},
    };
    uint32_t oreRnd = hashCoords2(c->cx, c->cz, seed ^ 0x09E5u);
    auto next = [&oreRnd]() { oreRnd = hashU32(oreRnd + 0x9E3779B9u); return oreRnd; };
    for (const auto& ore : ORES)
        for (int v = 0; v < ore.count; v++) {
            int px = next() % CHUNK_X;
            int pz = next() % CHUNK_Z;
            int py = ore.yMin + (int)(next() % (uint32_t)(ore.yMax - ore.yMin + 1));
            int size = ore.sizeMin + (int)(next() % (uint32_t)(ore.sizeMax - ore.sizeMin + 1));
            for (int s = 0; s < size; s++) {
                if (px >= 0 && px < CHUNK_X && pz >= 0 && pz < CHUNK_Z && py > 0 &&
                    py < CHUNK_Y && c->block(px, py, pz) == B_STONE)
                    c->blocks[Chunk::idx(px, py, pz)] = ore.id;
                uint32_t r = next();
                px += (int)(r % 3) - 1;
                py += (int)((r >> 2) % 3) - 1;
                pz += (int)((r >> 4) % 3) - 1;
            }
        }

    // ----- trees (consider the 3x3 chunk neighborhood so canopies that
    //        originate in neighbors are stamped into this chunk too) -----
    for (int ncz = c->cz - 1; ncz <= c->cz + 1; ncz++)
        for (int ncx = c->cx - 1; ncx <= c->cx + 1; ncx++)
            for (int z = 0; z < CHUNK_Z; z++)
                for (int x = 0; x < CHUNK_X; x++) {
                    int wx = ncx * CHUNK_X + x, wz = ncz * CHUNK_Z + z;
                    float r = hashToFloat(hashCoords2(wx, wz, seed ^ 0x7EE5u));
                    int h = -1;
                    uint8_t biome;
                    float density;
                    if (r > 0.03f) continue;  // cheap early-out
                    h = surfaceHeight(wx, wz);
                    if (h <= SEA_LEVEL) continue;
                    biome = biomeFor(wx, wz, h);
                    switch (biome) {
                        case BIOME_FOREST: density = 0.022f; break;
                        case BIOME_PLAINS: density = 0.0022f; break;
                        case BIOME_TUNDRA: density = 0.012f; break;
                        case BIOME_MOUNTAINS: density = h < 90 ? 0.004f : 0.0f; break;
                        default: density = 0.0f; break;
                    }
                    if (r >= density) continue;
                    // no floating trees over cave entrances
                    if (carved(wx, h - 1, wz, h) || carved(wx, h, wz, h)) continue;
                    uint32_t rnd = hashCoords2(wx, wz, seed ^ 0x753EEDu);
                    if (biome == BIOME_TUNDRA || (biome == BIOME_MOUNTAINS))
                        stampSpruceTree(c, wx, h, wz, rnd);
                    else
                        stampOakTree(c, wx, h, wz, rnd,
                                     biome == BIOME_FOREST && (rnd & 7) == 0);
                }

    // ----- small decorations (single-column, this chunk only) -----
    for (int z = 0; z < CHUNK_Z; z++)
        for (int x = 0; x < CHUNK_X; x++) {
            int wx = bx + x, wz = bz + z;
            uint8_t biome = c->biomes[z * CHUNK_X + x];
            int h = surfaceHeight(wx, wz);
            if (h <= SEA_LEVEL || h >= CHUNK_Y - 4) continue;
            uint8_t ground = c->block(x, h - 1, z);
            if (c->block(x, h, z) != B_AIR) continue;

            float r = hashToFloat(hashCoords2(wx, wz, seed ^ 0xDEC0u));
            if (biome == BIOME_DESERT && ground == B_SAND) {
                if (r < 0.0035f) {
                    int ch = 1 + (int)(hashCoords2(wx, wz, seed ^ 0xCACu) % 3);
                    // cacti need clear horizontal neighbors; approximate with
                    // a flatness check of the four adjacent columns
                    bool flat = surfaceHeight(wx + 1, wz) <= h &&
                                surfaceHeight(wx - 1, wz) <= h &&
                                surfaceHeight(wx, wz + 1) <= h &&
                                surfaceHeight(wx, wz - 1) <= h;
                    if (flat)
                        for (int i = 0; i < ch; i++) stamp(c, wx, h + i, wz, B_CACTUS, true);
                } else if (r < 0.012f) {
                    stamp(c, wx, h, wz, B_DEADBUSH, true);
                }
            } else if (ground == B_GRASS) {
                float patch = flowerPatch.noise2(wx / 22.0f, wz / 22.0f);
                if (biome == BIOME_PLAINS || biome == BIOME_FOREST) {
                    float grassDensity = biome == BIOME_FOREST ? 0.10f : 0.07f;
                    if (r < grassDensity) {
                        stamp(c, wx, h, wz, B_TALLGRASS, true);
                    } else if (patch > 0.30f && r < grassDensity + 0.025f) {
                        stamp(c, wx, h, wz,
                              (hashCoords2(wx, wz, seed ^ 0xF10u) & 1) ? B_POPPY
                                                                       : B_DANDELION,
                              true);
                    }
                }
            }
        }

    c->computeAllHeights();
    c->state = CS_GENERATED;
}
