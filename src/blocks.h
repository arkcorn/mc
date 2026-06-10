// Block ids, per-block properties, and texture-atlas tile assignments.
#pragma once
#include <cstdint>

// Tile indices into the 16x16-tile (256x256 px) texture atlas.
enum Tile : uint8_t {
    T_GRASS_TOP = 0, T_GRASS_SIDE, T_DIRT, T_STONE, T_COBBLE, T_PLANKS,
    T_BEDROCK, T_SAND, T_GRAVEL, T_LOG_SIDE, T_LOG_TOP, T_LEAVES,
    T_BIRCH_SIDE, T_BIRCH_LEAVES, T_SPRUCE_SIDE, T_SPRUCE_LEAVES,
    T_GLASS = 16, T_WATER, T_LAVA, T_SANDSTONE_SIDE, T_SANDSTONE_TOP,
    T_SNOW, T_GRASS_SIDE_SNOW, T_COAL_ORE, T_IRON_ORE, T_GOLD_ORE,
    T_DIAMOND_ORE, T_REDSTONE_ORE, T_TORCH, T_FLOWER_RED, T_FLOWER_YELLOW,
    T_TALLGRASS,
    T_DEADBUSH = 32, T_CACTUS_SIDE, T_CACTUS_TOP, T_BRICKS, T_STONEBRICK,
    T_MOSSY_COBBLE, T_OBSIDIAN, T_BOOKSHELF, T_GLOWSTONE,
    T_CRACK_0 = 41,  // ..T_CRACK_0+9 = ten destroy stages
};

enum BlockId : uint8_t {
    B_AIR = 0,
    B_STONE, B_GRASS, B_DIRT, B_COBBLE, B_PLANKS, B_BEDROCK, B_SAND,
    B_GRAVEL, B_OAK_LOG, B_OAK_LEAVES, B_BIRCH_LOG, B_BIRCH_LEAVES,
    B_SPRUCE_LOG, B_SPRUCE_LEAVES, B_GLASS, B_WATER, B_LAVA, B_SANDSTONE,
    B_SNOWY_GRASS, B_SNOW_BLOCK, B_COAL_ORE, B_IRON_ORE, B_GOLD_ORE,
    B_DIAMOND_ORE, B_REDSTONE_ORE, B_TORCH, B_POPPY, B_DANDELION,
    B_TALLGRASS, B_DEADBUSH, B_CACTUS, B_BRICKS, B_STONE_BRICKS,
    B_MOSSY_COBBLE, B_OBSIDIAN, B_BOOKSHELF, B_GLOWSTONE,
    BLOCK_COUNT
};

enum BlockGeom : uint8_t {
    GEOM_NONE,    // air
    GEOM_CUBE,
    GEOM_CROSS,   // flowers, tall grass
    GEOM_LIQUID,
    GEOM_TORCH,
    GEOM_CACTUS,  // cube with inset sides
};

enum TintType : uint8_t {
    TINT_NONE,
    TINT_GRASS,    // biome grass color (grass top, tall grass)
    TINT_FOLIAGE,  // biome foliage color (oak leaves)
    TINT_BIRCH,    // fixed birch leaf color
    TINT_SPRUCE,   // fixed spruce leaf color
};

enum SupportType : uint8_t {
    SUP_NONE,
    SUP_SOIL,        // needs grass/dirt below (flowers, tall grass)
    SUP_SAND,        // dead bush
    SUP_SAND_CACTUS, // cactus: sand or cactus below
    SUP_SOLID_TOP,   // torch: any solid block below
};

struct BlockDef {
    const char* name;
    // tile per face: +X, -X, +Y(top), -Y(bottom), +Z, -Z
    uint8_t tiles[6];
    BlockGeom geom;
    bool solid;        // has collision
    bool opaque;       // fully blocks light & hides neighbor faces
    uint8_t opacity;   // light attenuation (opaque=15, water=2, leaves=1)
    uint8_t emission;  // emitted block light, 0..15
    bool replaceable;  // placing a block here overwrites it (air, water, plants)
    bool gravity;      // falls when unsupported (sand, gravel)
    TintType tint;
    SupportType support;
    float breakTime;   // seconds to break (with an "appropriate tool"); <0 = unbreakable
    bool inPicker;     // shown in the E block picker
};

extern const BlockDef BLOCKS[BLOCK_COUNT];

inline const BlockDef& blockDef(uint8_t id) { return BLOCKS[id]; }
inline bool blockOpaque(uint8_t id) { return BLOCKS[id].opaque; }
inline bool blockSolid(uint8_t id) { return BLOCKS[id].solid; }
inline uint8_t blockOpacity(uint8_t id) { return BLOCKS[id].opacity; }
inline uint8_t blockEmission(uint8_t id) { return BLOCKS[id].emission; }
inline bool blockIsLeaves(uint8_t id) {
    return id == B_OAK_LEAVES || id == B_BIRCH_LEAVES || id == B_SPRUCE_LEAVES;
}
inline bool blockIsLiquid(uint8_t id) { return id == B_WATER || id == B_LAVA; }
