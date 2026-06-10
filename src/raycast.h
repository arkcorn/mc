// Amanatides & Woo voxel traversal for block picking.
#pragma once
#include "vmath.h"
#include "world.h"
#include <cmath>

struct RayHit {
    bool hit = false;
    int x = 0, y = 0, z = 0;
    int face = 2;  // direction index (+X,-X,+Y,-Y,+Z,-Z) of the struck face's outward normal
    float dist = 0;
};

inline RayHit raycastBlocks(const World& w, Vec3 o, Vec3 dir, float maxDist,
                            bool includeLiquids = false) {
    RayHit r;
    auto targetable = [&](uint8_t id) {
        if (id == B_AIR) return false;
        if (blockIsLiquid(id)) return includeLiquids;
        return true;
    };

    int x = (int)std::floor(o.x), y = (int)std::floor(o.y), z = (int)std::floor(o.z);
    if (targetable(w.block(x, y, z))) {
        r.hit = true; r.x = x; r.y = y; r.z = z; r.face = 2; r.dist = 0;
        return r;
    }

    const float INF = 1e30f;
    int sx = dir.x > 0 ? 1 : -1, sy = dir.y > 0 ? 1 : -1, sz = dir.z > 0 ? 1 : -1;
    float tdx = dir.x != 0 ? std::fabs(1.0f / dir.x) : INF;
    float tdy = dir.y != 0 ? std::fabs(1.0f / dir.y) : INF;
    float tdz = dir.z != 0 ? std::fabs(1.0f / dir.z) : INF;
    auto frac = [](float v) { return v - std::floor(v); };
    float tmx = dir.x != 0 ? (dir.x > 0 ? (1 - frac(o.x)) : frac(o.x)) * tdx : INF;
    float tmy = dir.y != 0 ? (dir.y > 0 ? (1 - frac(o.y)) : frac(o.y)) * tdy : INF;
    float tmz = dir.z != 0 ? (dir.z > 0 ? (1 - frac(o.z)) : frac(o.z)) * tdz : INF;

    float t = 0;
    while (t <= maxDist) {
        int face;
        if (tmx <= tmy && tmx <= tmz) {
            x += sx; t = tmx; tmx += tdx;
            face = sx > 0 ? 1 : 0;
        } else if (tmy <= tmz) {
            y += sy; t = tmy; tmy += tdy;
            face = sy > 0 ? 3 : 2;
        } else {
            z += sz; t = tmz; tmz += tdz;
            face = sz > 0 ? 5 : 4;
        }
        if (t > maxDist) break;
        if (targetable(w.block(x, y, z))) {
            r.hit = true; r.x = x; r.y = y; r.z = z; r.face = face; r.dist = t;
            return r;
        }
    }
    return r;
}
