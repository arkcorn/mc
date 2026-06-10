#include "blocks.h"

#define F1(t)              {t, t, t, t, t, t}
#define F3(side, top, bot) {side, side, top, bot, side, side}

const BlockDef BLOCKS[BLOCK_COUNT] = {
    // name            tiles                                              geom         solid  opaque opac emit repl  grav  tint          support          time   pick
    {"Air",            F1(0),                                             GEOM_NONE,   false, false, 0,   0,  true,  false, TINT_NONE,    SUP_NONE,        0.0f,  false},
    {"Stone",          F1(T_STONE),                                       GEOM_CUBE,   true,  true,  15,  0,  false, false, TINT_NONE,    SUP_NONE,        1.7f,  true},
    {"Grass Block",    F3(T_GRASS_SIDE, T_GRASS_TOP, T_DIRT),             GEOM_CUBE,   true,  true,  15,  0,  false, false, TINT_GRASS,   SUP_NONE,        0.65f, true},
    {"Dirt",           F1(T_DIRT),                                        GEOM_CUBE,   true,  true,  15,  0,  false, false, TINT_NONE,    SUP_NONE,        0.55f, true},
    {"Cobblestone",    F1(T_COBBLE),                                      GEOM_CUBE,   true,  true,  15,  0,  false, false, TINT_NONE,    SUP_NONE,        1.8f,  true},
    {"Oak Planks",     F1(T_PLANKS),                                      GEOM_CUBE,   true,  true,  15,  0,  false, false, TINT_NONE,    SUP_NONE,        1.2f,  true},
    {"Bedrock",        F1(T_BEDROCK),                                     GEOM_CUBE,   true,  true,  15,  0,  false, false, TINT_NONE,    SUP_NONE,       -1.0f,  false},
    {"Sand",           F1(T_SAND),                                        GEOM_CUBE,   true,  true,  15,  0,  false, true,  TINT_NONE,    SUP_NONE,        0.55f, true},
    {"Gravel",         F1(T_GRAVEL),                                      GEOM_CUBE,   true,  true,  15,  0,  false, true,  TINT_NONE,    SUP_NONE,        0.65f, true},
    {"Oak Log",        F3(T_LOG_SIDE, T_LOG_TOP, T_LOG_TOP),              GEOM_CUBE,   true,  true,  15,  0,  false, false, TINT_NONE,    SUP_NONE,        1.5f,  true},
    {"Oak Leaves",     F1(T_LEAVES),                                      GEOM_CUBE,   true,  false, 1,   0,  false, false, TINT_FOLIAGE, SUP_NONE,        0.25f, true},
    {"Birch Log",      F3(T_BIRCH_SIDE, T_LOG_TOP, T_LOG_TOP),            GEOM_CUBE,   true,  true,  15,  0,  false, false, TINT_NONE,    SUP_NONE,        1.5f,  true},
    {"Birch Leaves",   F1(T_BIRCH_LEAVES),                                GEOM_CUBE,   true,  false, 1,   0,  false, false, TINT_BIRCH,   SUP_NONE,        0.25f, true},
    {"Spruce Log",     F3(T_SPRUCE_SIDE, T_LOG_TOP, T_LOG_TOP),           GEOM_CUBE,   true,  true,  15,  0,  false, false, TINT_NONE,    SUP_NONE,        1.5f,  true},
    {"Spruce Leaves",  F1(T_SPRUCE_LEAVES),                               GEOM_CUBE,   true,  false, 1,   0,  false, false, TINT_SPRUCE,  SUP_NONE,        0.25f, true},
    {"Glass",          F1(T_GLASS),                                       GEOM_CUBE,   true,  false, 0,   0,  false, false, TINT_NONE,    SUP_NONE,        0.3f,  true},
    {"Water",          F1(T_WATER),                                       GEOM_LIQUID, false, false, 2,   0,  true,  false, TINT_NONE,    SUP_NONE,        0.0f,  true},
    {"Lava",           F1(T_LAVA),                                        GEOM_LIQUID, false, false, 15,  15, true,  false, TINT_NONE,    SUP_NONE,        0.0f,  true},
    {"Sandstone",      F3(T_SANDSTONE_SIDE, T_SANDSTONE_TOP, T_SANDSTONE_TOP), GEOM_CUBE, true, true, 15, 0,  false, false, TINT_NONE,    SUP_NONE,        1.5f,  true},
    {"Snowy Grass",    F3(T_GRASS_SIDE_SNOW, T_SNOW, T_DIRT),             GEOM_CUBE,   true,  true,  15,  0,  false, false, TINT_NONE,    SUP_NONE,        0.65f, true},
    {"Snow Block",     F1(T_SNOW),                                        GEOM_CUBE,   true,  true,  15,  0,  false, false, TINT_NONE,    SUP_NONE,        0.5f,  true},
    {"Coal Ore",       F1(T_COAL_ORE),                                    GEOM_CUBE,   true,  true,  15,  0,  false, false, TINT_NONE,    SUP_NONE,        2.0f,  true},
    {"Iron Ore",       F1(T_IRON_ORE),                                    GEOM_CUBE,   true,  true,  15,  0,  false, false, TINT_NONE,    SUP_NONE,        2.2f,  true},
    {"Gold Ore",       F1(T_GOLD_ORE),                                    GEOM_CUBE,   true,  true,  15,  0,  false, false, TINT_NONE,    SUP_NONE,        2.2f,  true},
    {"Diamond Ore",    F1(T_DIAMOND_ORE),                                 GEOM_CUBE,   true,  true,  15,  0,  false, false, TINT_NONE,    SUP_NONE,        2.5f,  true},
    {"Redstone Ore",   F1(T_REDSTONE_ORE),                                GEOM_CUBE,   true,  true,  15,  0,  false, false, TINT_NONE,    SUP_NONE,        2.2f,  true},
    {"Torch",          F1(T_TORCH),                                       GEOM_TORCH,  false, false, 0,   14, false, false, TINT_NONE,    SUP_SOLID_TOP,   0.05f, true},
    {"Poppy",          F1(T_FLOWER_RED),                                  GEOM_CROSS,  false, false, 0,   0,  true,  false, TINT_NONE,    SUP_SOIL,        0.05f, true},
    {"Dandelion",      F1(T_FLOWER_YELLOW),                               GEOM_CROSS,  false, false, 0,   0,  true,  false, TINT_NONE,    SUP_SOIL,        0.05f, true},
    {"Tall Grass",     F1(T_TALLGRASS),                                   GEOM_CROSS,  false, false, 0,   0,  true,  false, TINT_GRASS,   SUP_SOIL,        0.05f, true},
    {"Dead Bush",      F1(T_DEADBUSH),                                    GEOM_CROSS,  false, false, 0,   0,  true,  false, TINT_NONE,    SUP_SAND,        0.05f, false},
    {"Cactus",         F3(T_CACTUS_SIDE, T_CACTUS_TOP, T_CACTUS_TOP),     GEOM_CACTUS, true,  false, 0,   0,  false, false, TINT_NONE,    SUP_SAND_CACTUS, 0.4f,  true},
    {"Bricks",         F1(T_BRICKS),                                      GEOM_CUBE,   true,  true,  15,  0,  false, false, TINT_NONE,    SUP_NONE,        1.8f,  true},
    {"Stone Bricks",   F1(T_STONEBRICK),                                  GEOM_CUBE,   true,  true,  15,  0,  false, false, TINT_NONE,    SUP_NONE,        1.8f,  true},
    {"Mossy Cobble",   F1(T_MOSSY_COBBLE),                                GEOM_CUBE,   true,  true,  15,  0,  false, false, TINT_NONE,    SUP_NONE,        1.8f,  true},
    {"Obsidian",       F1(T_OBSIDIAN),                                    GEOM_CUBE,   true,  true,  15,  0,  false, false, TINT_NONE,    SUP_NONE,        6.0f,  true},
    {"Bookshelf",      F3(T_BOOKSHELF, T_PLANKS, T_PLANKS),               GEOM_CUBE,   true,  true,  15,  0,  false, false, TINT_NONE,    SUP_NONE,        1.2f,  true},
    {"Glowstone",      F1(T_GLOWSTONE),                                   GEOM_CUBE,   true,  true,  15,  15, false, false, TINT_NONE,    SUP_NONE,        0.4f,  true},
};

#undef F1
#undef F3
