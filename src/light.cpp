#include "light.h"
#include "world.h"
#include <algorithm>
#include <vector>

namespace {

constexpr int CH_SKY = 0;
constexpr int CH_BLK = 1;

struct Node {
    int x;
    int16_t y;
    int z;
};
struct RNode {
    int x;
    int16_t y;
    int z;
    uint8_t level;
};

// World access with a one-chunk memo; light writes mark meshes dirty.
struct Ctx {
    World& w;
    Chunk* memo = nullptr;
    uint64_t memoKey = ~0ull;

    explicit Ctx(World& w_) : w(w_) {}

    Chunk* chunkAt(int x, int z) {
        uint64_t k = chunkKey(floorDiv(x, CHUNK_X), floorDiv(z, CHUNK_Z));
        if (k == memoKey) return memo;
        auto it = w.chunks.find(k);
        memo = it == w.chunks.end() ? nullptr : it->second;
        memoKey = k;
        return memo;
    }
    // returns 0xFF when the cell is not available for propagation
    uint8_t blockAt(int x, int y, int z) {
        if (y < 0 || y >= CHUNK_Y) return 0xFF;
        Chunk* c = chunkAt(x, z);
        return c ? c->block(x & 15, y, z & 15) : 0xFF;
    }
    int get(int ch, int x, int y, int z) {
        if (y >= CHUNK_Y) return ch == CH_SKY ? 15 : 0;
        if (y < 0) return 0;
        Chunk* c = chunkAt(x, z);
        if (!c) return 0;
        return ch == CH_SKY ? c->sky(x & 15, y, z & 15) : c->blk(x & 15, y, z & 15);
    }
    void set(int ch, int x, int y, int z, int v) {
        Chunk* c = chunkAt(x, z);
        if (!c || y < 0 || y >= CHUNK_Y) return;
        if (ch == CH_SKY) c->setSky(x & 15, y, z & 15, v);
        else c->setBlk(x & 15, y, z & 15, v);
        w.markDirtyAround(x, y, z);
    }
};

const int DIRS[6][3] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};

void propagate(Ctx& ctx, int ch, std::vector<Node>& q) {
    size_t head = 0;
    while (head < q.size()) {
        Node n = q[head++];
        int level = ctx.get(ch, n.x, n.y, n.z);
        if (level <= 1) continue;  // level 1 attenuates to 0; nothing to spread
        for (int d = 0; d < 6; d++) {
            int nx = n.x + DIRS[d][0], ny = n.y + DIRS[d][1], nz = n.z + DIRS[d][2];
            uint8_t nb = ctx.blockAt(nx, ny, nz);
            if (nb == 0xFF) continue;
            int opac = blockOpacity(nb);
            if (opac >= 15) continue;
            int cost;
            if (ch == CH_SKY && d == 3 /* down */ && level == 15 && opac == 0)
                cost = 0;  // sunlight falls straight down undiminished
            else
                cost = opac > 1 ? opac : 1;
            int nl = level - cost;
            if (nl > ctx.get(ch, nx, ny, nz)) {
                ctx.set(ch, nx, ny, nz, nl);
                q.push_back({nx, (int16_t)ny, nz});
            }
        }
    }
    q.clear();
}

void removeLight(Ctx& ctx, int ch, std::vector<RNode>& rq, std::vector<Node>& addq) {
    size_t head = 0;
    while (head < rq.size()) {
        RNode n = rq[head++];
        for (int d = 0; d < 6; d++) {
            int nx = n.x + DIRS[d][0], ny = n.y + DIRS[d][1], nz = n.z + DIRS[d][2];
            uint8_t nb = ctx.blockAt(nx, ny, nz);
            if (nb == 0xFF) continue;
            int nl = ctx.get(ch, nx, ny, nz);
            if (nl == 0) continue;
            bool downFull = (ch == CH_SKY && d == 3 && n.level == 15 && nl == 15);
            if (nl < n.level || downFull) {
                ctx.set(ch, nx, ny, nz, 0);
                rq.push_back({nx, (int16_t)ny, nz, (uint8_t)(downFull ? 15 : nl)});
            } else {
                addq.push_back({nx, (int16_t)ny, nz});  // re-source from surviving light
            }
        }
    }
    rq.clear();
}

}  // namespace

void lightInitChunk(World& w, Chunk* c) {
    Ctx ctx(w);
    std::vector<Node> skyQ, blkQ;
    skyQ.reserve(4096);
    int bx = c->cx * CHUNK_X, bz = c->cz * CHUNK_Z;

    // 1. direct sky columns
    for (int z = 0; z < CHUNK_Z; z++)
        for (int x = 0; x < CHUNK_X; x++) {
            int h = c->heightmap[z * CHUNK_X + x];
            for (int y = h; y < CHUNK_Y; y++) c->setSky(x, y, z, 15);
        }

    // 2. seed sideways spread where neighbor columns are taller (light must
    //    flow into the walls of the height difference)
    for (int z = 0; z < CHUNK_Z; z++)
        for (int x = 0; x < CHUNK_X; x++) {
            int h = c->heightmap[z * CHUNK_X + x];
            int hn = h;
            hn = std::max(hn, w.heightAt(bx + x + 1, bz + z, h));
            hn = std::max(hn, w.heightAt(bx + x - 1, bz + z, h));
            hn = std::max(hn, w.heightAt(bx + x, bz + z + 1, h));
            hn = std::max(hn, w.heightAt(bx + x, bz + z - 1, h));
            for (int y = h; y < hn && y < CHUNK_Y; y++)
                skyQ.push_back({bx + x, (int16_t)y, bz + z});
        }

    // 3. emissive blocks placed by worldgen (lava, glowstone)
    for (int y = 0; y < CHUNK_Y; y++)
        for (int z = 0; z < CHUNK_Z; z++)
            for (int x = 0; x < CHUNK_X; x++) {
                uint8_t id = c->block(x, y, z);
                int em = blockEmission(id);
                if (em > 0) {
                    c->setBlk(x, y, z, em);
                    blkQ.push_back({bx + x, (int16_t)y, bz + z});
                }
            }

    // 4. pull light in from already-present side neighbors
    auto pullPlane = [&](Chunk* n, bool xAxis, int theirLocal, int theirWorldFixed) {
        if (!n) return;
        for (int y = 0; y < CHUNK_Y; y++)
            for (int t = 0; t < 16; t++) {
                int lx = xAxis ? theirLocal : t;
                int lz = xAxis ? t : theirLocal;
                uint8_t packed = n->light[Chunk::idx(lx, y, lz)];
                int wx = xAxis ? theirWorldFixed : n->cx * CHUNK_X + t;
                int wz = xAxis ? n->cz * CHUNK_Z + t : theirWorldFixed;
                if ((packed >> 4) > 1) skyQ.push_back({wx, (int16_t)y, wz});
                if ((packed & 15) > 1) blkQ.push_back({wx, (int16_t)y, wz});
            }
    };
    pullPlane(w.chunk(c->cx + 1, c->cz), true, 0, (c->cx + 1) * CHUNK_X);
    pullPlane(w.chunk(c->cx - 1, c->cz), true, 15, (c->cx - 1) * CHUNK_X + 15);
    pullPlane(w.chunk(c->cx, c->cz + 1), false, 0, (c->cz + 1) * CHUNK_Z);
    pullPlane(w.chunk(c->cx, c->cz - 1), false, 15, (c->cz - 1) * CHUNK_Z + 15);

    propagate(ctx, CH_SKY, skyQ);
    propagate(ctx, CH_BLK, blkQ);

    c->state = CS_LIT;
    c->dirty = true;
}

void lightOnBlockChanged(World& w, int x, int y, int z, uint8_t oldId, uint8_t newId) {
    Ctx ctx(w);
    std::vector<Node> addQ;
    std::vector<RNode> remQ;
    int oldOp = blockOpacity(oldId), newOp = blockOpacity(newId);

    // ----- sky channel -----
    if (newOp > oldOp) {
        int old = ctx.get(CH_SKY, x, y, z);
        if (old > 0) {
            ctx.set(CH_SKY, x, y, z, 0);
            remQ.push_back({x, (int16_t)y, z, (uint8_t)old});
            removeLight(ctx, CH_SKY, remQ, addQ);
        }
        if (newOp < 15) {
            // translucent: let surviving light flow back through it
            for (auto& d : DIRS) addQ.push_back({x + d[0], (int16_t)(y + d[1]), z + d[2]});
        }
        propagate(ctx, CH_SKY, addQ);
    } else if (newOp < oldOp) {
        if (ctx.get(CH_SKY, x, y + 1, z) == 15 && newOp == 0) {
            // opened to the sky: sunlight falls down the column
            int yy = y;
            while (yy >= 0 && blockOpacity(ctx.blockAt(x, yy, z)) == 0) {
                ctx.set(CH_SKY, x, yy, z, 15);
                addQ.push_back({x, (int16_t)yy, z});
                yy--;
            }
        }
        for (auto& d : DIRS) addQ.push_back({x + d[0], (int16_t)(y + d[1]), z + d[2]});
        propagate(ctx, CH_SKY, addQ);
    }

    // ----- block channel -----
    int oldEm = blockEmission(oldId), newEm = blockEmission(newId);
    if (oldEm > 0 || newOp > oldOp) {
        int old = ctx.get(CH_BLK, x, y, z);
        if (old > 0) {
            ctx.set(CH_BLK, x, y, z, 0);
            remQ.push_back({x, (int16_t)y, z, (uint8_t)old});
            removeLight(ctx, CH_BLK, remQ, addQ);
        }
    }
    if (newEm > 0) {
        if (newEm > ctx.get(CH_BLK, x, y, z)) {
            ctx.set(CH_BLK, x, y, z, newEm);
            addQ.push_back({x, (int16_t)y, z});
        }
    }
    if (newOp < oldOp || newOp < 15) {
        for (auto& d : DIRS) addQ.push_back({x + d[0], (int16_t)(y + d[1]), z + d[2]});
    }
    propagate(ctx, CH_BLK, addQ);
}
