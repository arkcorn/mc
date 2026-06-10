#include "mesher.h"
#include "textures.h"
#include "worldgen.h"
#include <algorithm>
#include <cmath>

namespace {

const int DIRS[6][3] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};

// CCW corners viewed from outside; order (bottom0, bottom1, top1, top0) for
// side faces so that the shared UV table keeps textures upright.
const int FACE_CORNERS[6][4][3] = {
    {{1, 0, 1}, {1, 0, 0}, {1, 1, 0}, {1, 1, 1}},  // +X
    {{0, 0, 0}, {0, 0, 1}, {0, 1, 1}, {0, 1, 0}},  // -X
    {{0, 1, 1}, {1, 1, 1}, {1, 1, 0}, {0, 1, 0}},  // +Y
    {{0, 0, 0}, {1, 0, 0}, {1, 0, 1}, {0, 0, 1}},  // -Y
    {{0, 0, 1}, {1, 0, 1}, {1, 1, 1}, {0, 1, 1}},  // +Z
    {{1, 0, 0}, {0, 0, 0}, {0, 1, 0}, {1, 1, 0}},  // -Z
};
const int FACE_UV[4][2] = {{0, 1}, {1, 1}, {1, 0}, {0, 0}};  // v=1 is texture bottom
const float FACE_SHADE[6] = {0.6f, 0.6f, 1.0f, 0.5f, 0.8f, 0.8f};
// tangent axes per face axis (x->y,z ; y->x,z ; z->x,y)
const int TAN[3][2] = {{1, 2}, {0, 2}, {0, 1}};

// Fast access to the 3x3 chunk neighborhood in local coordinates
// x,z in [-16,31], y unrestricted.
struct Sampler {
    Chunk* nb[3][3] = {};

    uint8_t block(int x, int y, int z) const {
        if (y < 0) return B_BEDROCK;
        if (y >= CHUNK_Y) return B_AIR;
        Chunk* c = nb[(z + 16) >> 4][(x + 16) >> 4];
        if (!c) return B_AIR;
        return c->blocks[Chunk::idx(x & 15, y, z & 15)];
    }
    int sky(int x, int y, int z) const {
        if (y >= CHUNK_Y) return 15;
        if (y < 0) return 0;
        Chunk* c = nb[(z + 16) >> 4][(x + 16) >> 4];
        return c ? c->sky(x & 15, y, z & 15) : 0;
    }
    int blk(int x, int y, int z) const {
        if (y < 0 || y >= CHUNK_Y) return 0;
        Chunk* c = nb[(z + 16) >> 4][(x + 16) >> 4];
        return c ? c->blk(x & 15, y, z & 15) : 0;
    }
    bool opaqueAt(int x, int y, int z) const { return blockOpaque(block(x, y, z)); }
};

struct Builder {
    const Sampler& s;
    MeshData& md;

    void quad(const float pos[4][3], const float uvpx[4][2], const int skyL[4],
              const int blkL[4], const int ao[4], const uint8_t tint[3], float shade,
              bool flip) {
        uint32_t base = (uint32_t)md.verts.size();
        for (int k = 0; k < 4; k++) {
            ChunkVert v{};
            v.x = (int16_t)std::lround(pos[k][0] * 16.0f);
            v.y = (int16_t)std::lround(pos[k][1] * 16.0f);
            v.z = (int16_t)std::lround(pos[k][2] * 16.0f);
            v.u = (uint16_t)std::lround(uvpx[k][0]);
            v.v = (uint16_t)std::lround(uvpx[k][1]);
            v.sky = (uint8_t)skyL[k];
            v.blk = (uint8_t)blkL[k];
            v.ao = (uint8_t)ao[k];
            v.r = (uint8_t)(tint[0] * shade);
            v.g = (uint8_t)(tint[1] * shade);
            v.b = (uint8_t)(tint[2] * shade);
            v.a = 255;
            md.verts.push_back(v);
            md.minY = std::min(md.minY, (int)(pos[k][1]));
            md.maxY = std::max(md.maxY, (int)(pos[k][1] + 1));
        }
        static const uint32_t I0[6] = {0, 1, 2, 2, 3, 0};
        static const uint32_t I1[6] = {1, 2, 3, 3, 0, 1};
        const uint32_t* I = flip ? I1 : I0;
        for (int k = 0; k < 6; k++) md.indices.push_back(base + I[k]);
    }
};

inline void tileUV(int tile, float u01, float v01, float out[2]) {
    out[0] = (tile % ATLAS_TILES) * TILE_PX + u01 * TILE_PX;
    out[1] = (tile / ATLAS_TILES) * TILE_PX + v01 * TILE_PX;
}

void faceLight(const Sampler& s, int bx, int by, int bz, int face, int skyL[4],
               int blkL[4], int ao[4]) {
    const int* d = DIRS[face];
    int fx = bx + d[0], fy = by + d[1], fz = bz + d[2];
    int axis = face >> 1;
    int t1 = TAN[axis][0], t2 = TAN[axis][1];

    for (int k = 0; k < 4; k++) {
        const int* c = FACE_CORNERS[face][k];
        int e1[3] = {0, 0, 0}, e2[3] = {0, 0, 0};
        e1[t1] = c[t1] ? 1 : -1;
        e2[t2] = c[t2] ? 1 : -1;

        int s1x = fx + e1[0], s1y = fy + e1[1], s1z = fz + e1[2];
        int s2x = fx + e2[0], s2y = fy + e2[1], s2z = fz + e2[2];
        int cx = fx + e1[0] + e2[0], cy = fy + e1[1] + e2[1], cz = fz + e1[2] + e2[2];

        bool o1 = s.opaqueAt(s1x, s1y, s1z);
        bool o2 = s.opaqueAt(s2x, s2y, s2z);
        bool oc = s.opaqueAt(cx, cy, cz);
        ao[k] = (o1 && o2) ? 0 : 3 - (int)o1 - (int)o2 - (int)oc;

        int sumS = s.sky(fx, fy, fz), sumB = s.blk(fx, fy, fz), cnt = 1;
        if (!o1) { sumS += s.sky(s1x, s1y, s1z); sumB += s.blk(s1x, s1y, s1z); cnt++; }
        if (!o2) { sumS += s.sky(s2x, s2y, s2z); sumB += s.blk(s2x, s2y, s2z); cnt++; }
        if (!(o1 && o2) && !oc) {
            sumS += s.sky(cx, cy, cz); sumB += s.blk(cx, cy, cz); cnt++;
        }
        skyL[k] = (sumS + cnt / 2) / cnt;
        blkL[k] = (sumB + cnt / 2) / cnt;
    }
}

void blockTint(const Chunk* c, int lx, int lz, uint8_t id, int face, uint8_t out[3]) {
    out[0] = out[1] = out[2] = 255;
    TintType t = blockDef(id).tint;
    if (t == TINT_NONE) return;
    if (id == B_GRASS && face != 2) return;  // only the grass top is tinted
    uint8_t biome = c->biomes[lz * CHUNK_X + lx];
    switch (t) {
        case TINT_GRASS: biomeGrassColor(biome, out); break;
        case TINT_FOLIAGE: biomeFoliageColor(biome, out); break;
        case TINT_BIRCH: out[0] = 128; out[1] = 167; out[2] = 85; break;
        case TINT_SPRUCE: out[0] = 97; out[1] = 153; out[2] = 119; break;
        default: break;
    }
}

}  // namespace

void meshChunk(const World& w, Chunk* c, MeshData& solid, MeshData& water) {
    Sampler s;
    for (int dz = -1; dz <= 1; dz++)
        for (int dx = -1; dx <= 1; dx++)
            s.nb[dz + 1][dx + 1] = w.chunk(c->cx + dx, c->cz + dz);

    Builder bs{s, solid};
    Builder bw{s, water};

    const int flatAO[4] = {3, 3, 3, 3};

    for (int y = 0; y < CHUNK_Y; y++)
        for (int z = 0; z < CHUNK_Z; z++)
            for (int x = 0; x < CHUNK_X; x++) {
                uint8_t id = c->block(x, y, z);
                if (id == B_AIR) continue;
                const BlockDef& def = blockDef(id);
                float fx = (float)x, fy = (float)y, fz = (float)z;

                if (def.geom == GEOM_CROSS) {
                    int sl = s.sky(x, y, z), bl = s.blk(x, y, z);
                    int skyL[4] = {sl, sl, sl, sl}, blkL[4] = {bl, bl, bl, bl};
                    uint8_t tint[3];
                    blockTint(c, x, z, id, 2, tint);
                    const float Q[2][4][3] = {
                        {{0, 0, 0}, {1, 0, 1}, {1, 1, 1}, {0, 1, 0}},
                        {{1, 0, 0}, {0, 0, 1}, {0, 1, 1}, {1, 1, 0}},
                    };
                    for (int q = 0; q < 2; q++) {
                        float pos[4][3], uv[4][2], posR[4][3], uvR[4][2];
                        for (int k = 0; k < 4; k++) {
                            pos[k][0] = fx + Q[q][k][0];
                            pos[k][1] = fy + Q[q][k][1];
                            pos[k][2] = fz + Q[q][k][2];
                            tileUV(def.tiles[0], (float)FACE_UV[k][0], (float)FACE_UV[k][1], uv[k]);
                        }
                        for (int k = 0; k < 4; k++) {  // reversed winding copy
                            for (int j = 0; j < 3; j++) posR[k][j] = pos[3 - k][j];
                            uvR[k][0] = uv[3 - k][0];
                            uvR[k][1] = uv[3 - k][1];
                        }
                        bs.quad(pos, uv, skyL, blkL, flatAO, tint, 1.0f, false);
                        bs.quad(posR, uvR, skyL, blkL, flatAO, tint, 1.0f, false);
                    }
                    continue;
                }

                if (def.geom == GEOM_TORCH) {
                    int sl = s.sky(x, y, z), bl = s.blk(x, y, z);
                    int skyL[4] = {sl, sl, sl, sl}, blkL[4] = {bl, bl, bl, bl};
                    const uint8_t white[3] = {255, 255, 255};
                    int tu = (T_TORCH % ATLAS_TILES) * TILE_PX;
                    int tv = (T_TORCH / ATLAS_TILES) * TILE_PX;
                    const float S0 = 7 / 16.0f, S1 = 9 / 16.0f, H = 10 / 16.0f;
                    auto sideQuad = [&](float p0[3], float p1[3]) {
                        float pos[4][3] = {
                            {fx + p0[0], fy, fz + p0[2]},
                            {fx + p1[0], fy, fz + p1[2]},
                            {fx + p1[0], fy + H, fz + p1[2]},
                            {fx + p0[0], fy + H, fz + p0[2]},
                        };
                        float uv[4][2] = {{(float)tu + 7, (float)tv + 16},
                                          {(float)tu + 9, (float)tv + 16},
                                          {(float)tu + 9, (float)tv + 6},
                                          {(float)tu + 7, (float)tv + 6}};
                        bs.quad(pos, uv, skyL, blkL, flatAO, white, 1.0f, false);
                    };
                    float a[3] = {S1, 0, S1}, b2[3] = {S1, 0, S0};
                    sideQuad(a, b2);
                    float c1[3] = {S0, 0, S0}, c2[3] = {S0, 0, S1};
                    sideQuad(c1, c2);
                    float d1[3] = {S0, 0, S1}, d2[3] = {S1, 0, S1};
                    sideQuad(d1, d2);
                    float e1[3] = {S1, 0, S0}, e2[3] = {S0, 0, S0};
                    sideQuad(e1, e2);
                    float top[4][3] = {{fx + S0, fy + H, fz + S1},
                                       {fx + S1, fy + H, fz + S1},
                                       {fx + S1, fy + H, fz + S0},
                                       {fx + S0, fy + H, fz + S0}};
                    float uvT[4][2] = {{(float)tu + 7, (float)tv + 8},
                                       {(float)tu + 9, (float)tv + 8},
                                       {(float)tu + 9, (float)tv + 6},
                                       {(float)tu + 7, (float)tv + 6}};
                    bs.quad(top, uvT, skyL, blkL, flatAO, white, 1.0f, false);
                    continue;
                }

                if (def.geom == GEOM_LIQUID) {
                    bool isWater = (id == B_WATER);
                    Builder& bb = isWater ? bw : bs;
                    uint8_t above = s.block(x, y + 1, z);
                    bool topExposed = above != id;
                    float topH = topExposed ? 14.0f / 16.0f : 1.0f;
                    const uint8_t white[3] = {255, 255, 255};

                    for (int face = 0; face < 6; face++) {
                        const int* d = DIRS[face];
                        uint8_t nb = s.block(x + d[0], y + d[1], z + d[2]);
                        if (nb == id) continue;
                        if (face != 2 && blockOpaque(nb)) continue;
                        if (face == 2 && !topExposed) continue;

                        int fsky = s.sky(x + d[0], y + d[1], z + d[2]);
                        int fblk = s.blk(x + d[0], y + d[1], z + d[2]);
                        if (blockOpaque(nb)) { fsky = s.sky(x, y, z); fblk = s.blk(x, y, z); }
                        int skyL[4] = {fsky, fsky, fsky, fsky};
                        int blkL[4] = {fblk, fblk, fblk, fblk};

                        float pos[4][3], uv[4][2];
                        for (int k = 0; k < 4; k++) {
                            const int* cc = FACE_CORNERS[face][k];
                            pos[k][0] = fx + cc[0];
                            pos[k][1] = fy + (cc[1] ? topH : 0.0f);
                            pos[k][2] = fz + cc[2];
                            float v01 = (float)FACE_UV[k][1];
                            // shrink side textures to the actual liquid height
                            if (face != 2 && face != 3 && cc[1])
                                v01 = 1.0f - topH;
                            tileUV(def.tiles[face], (float)FACE_UV[k][0], v01, uv[k]);
                        }
                        bb.quad(pos, uv, skyL, blkL, flatAO, white,
                                FACE_SHADE[face], false);
                    }
                    continue;
                }

                // GEOM_CUBE / GEOM_CACTUS
                for (int face = 0; face < 6; face++) {
                    const int* d = DIRS[face];
                    uint8_t nb = s.block(x + d[0], y + d[1], z + d[2]);
                    if (blockOpaque(nb)) continue;
                    if (id == B_GLASS && nb == B_GLASS) continue;
                    if (blockIsLeaves(id)) {
                        // leaves render faces against other leaves ("fancy")
                    } else if (nb == id && def.geom == GEOM_CUBE && !def.opaque) {
                        continue;  // e.g. adjacent glass-like blocks
                    }

                    int skyL[4], blkL[4], ao[4];
                    faceLight(s, x, y, z, face, skyL, blkL, ao);
                    uint8_t tint[3];
                    blockTint(c, x, z, id, face, tint);

                    float pos[4][3], uv[4][2];
                    for (int k = 0; k < 4; k++) {
                        const int* cc = FACE_CORNERS[face][k];
                        pos[k][0] = fx + cc[0];
                        pos[k][1] = fy + cc[1];
                        pos[k][2] = fz + cc[2];
                        tileUV(def.tiles[face], (float)FACE_UV[k][0], (float)FACE_UV[k][1], uv[k]);
                    }
                    if (def.geom == GEOM_CACTUS && face != 2 && face != 3) {
                        const float inset = 1.0f / 16.0f;
                        for (int k = 0; k < 4; k++) {
                            if (face == 0) pos[k][0] -= inset;
                            else if (face == 1) pos[k][0] += inset;
                            else if (face == 4) pos[k][2] -= inset;
                            else if (face == 5) pos[k][2] += inset;
                        }
                    }
                    bool flip = (ao[0] + ao[2]) < (ao[1] + ao[3]);
                    bs.quad(pos, uv, skyL, blkL, ao, tint, FACE_SHADE[face], flip);
                }
            }
}
