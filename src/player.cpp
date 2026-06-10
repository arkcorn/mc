#include "player.h"
#include "world.h"
#include <algorithm>
#include <cmath>

namespace {

constexpr float GRAVITY = 32.0f;
constexpr float JUMP_VEL = 9.0f;       // ~1.27 block jump
constexpr float WALK_SPEED = 4.317f;
constexpr float FLY_SPEED = 10.92f;
constexpr float TERMINAL = -78.0f;

bool boxIntersectsSolid(const World& w, const Vec3& mn, const Vec3& mx) {
    int x0 = (int)std::floor(mn.x), x1 = (int)std::floor(mx.x);
    int y0 = (int)std::floor(mn.y), y1 = (int)std::floor(mx.y);
    int z0 = (int)std::floor(mn.z), z1 = (int)std::floor(mx.z);
    for (int y = y0; y <= y1; y++)
        for (int z = z0; z <= z1; z++)
            for (int x = x0; x <= x1; x++)
                if (blockSolid(w.block(x, y, z))) return true;
    return false;
}

// Move along one axis and clamp against solid blocks.
void moveAxis(Player& p, const World& w, int axis, float amt) {
    if (amt == 0) return;
    float* comp = axis == 0 ? &p.pos.x : axis == 1 ? &p.pos.y : &p.pos.z;
    *comp += amt;

    Vec3 mn = {p.pos.x - Player::HALF_W, p.pos.y, p.pos.z - Player::HALF_W};
    Vec3 mx = {p.pos.x + Player::HALF_W, p.pos.y + Player::HEIGHT,
               p.pos.z + Player::HALF_W};
    int x0 = (int)std::floor(mn.x), x1 = (int)std::floor(mx.x);
    int y0 = (int)std::floor(mn.y), y1 = (int)std::floor(mx.y);
    int z0 = (int)std::floor(mn.z), z1 = (int)std::floor(mx.z);

    const float EPS = 1e-4f;
    float limit = amt > 0 ? 1e30f : -1e30f;
    bool hit = false;
    for (int y = y0; y <= y1; y++)
        for (int z = z0; z <= z1; z++)
            for (int x = x0; x <= x1; x++) {
                if (!blockSolid(w.block(x, y, z))) continue;
                hit = true;
                float cellMin = (float)(axis == 0 ? x : axis == 1 ? y : z);
                if (amt > 0) {
                    float lim = axis == 1 ? cellMin - Player::HEIGHT
                                          : cellMin - Player::HALF_W;
                    limit = std::min(limit, lim);
                } else {
                    float lim = axis == 1 ? cellMin + 1.0f
                                          : cellMin + 1.0f + Player::HALF_W;
                    limit = std::max(limit, lim);
                }
            }
    if (!hit) return;
    if (amt > 0 && *comp > limit - EPS) {
        *comp = limit - EPS;
        if (axis == 0) p.vel.x = 0;
        if (axis == 1) p.vel.y = 0;
        if (axis == 2) p.vel.z = 0;
        if (axis != 1) p.collidedHoriz = true;
    } else if (amt < 0 && *comp < limit + EPS) {
        *comp = limit + EPS;
        if (axis == 0) p.vel.x = 0;
        if (axis == 2) p.vel.z = 0;
        if (axis == 1) {
            p.vel.y = 0;
            p.onGround = true;
        }
        if (axis != 1) p.collidedHoriz = true;
    }
}

bool hasGroundUnder(const World& w, const Player& p, float dx, float dz) {
    Vec3 mn = {p.pos.x + dx - Player::HALF_W, p.pos.y - 0.08f, p.pos.z + dz - Player::HALF_W};
    Vec3 mx = {p.pos.x + dx + Player::HALF_W, p.pos.y - 0.01f, p.pos.z + dz + Player::HALF_W};
    return boxIntersectsSolid(w, mn, mx);
}

}  // namespace

bool playerIntersectsBlock(const Player& p, int bx, int by, int bz) {
    return p.pos.x + Player::HALF_W > bx && p.pos.x - Player::HALF_W < bx + 1 &&
           p.pos.y + Player::HEIGHT > by && p.pos.y < by + 1 &&
           p.pos.z + Player::HALF_W > bz && p.pos.z - Player::HALF_W < bz + 1;
}

void playerUpdate(Player& p, World& w, const InputState& in, float dt) {
    // freeze until the ground beneath is loaded & lit
    Chunk* under = w.chunkAtWorld((int)std::floor(p.pos.x), (int)std::floor(p.pos.z));
    if (!under || under->state < CS_LIT) return;

    // fluid sampling
    p.inWater = p.inLava = false;
    {
        int x0 = (int)std::floor(p.pos.x - Player::HALF_W);
        int x1 = (int)std::floor(p.pos.x + Player::HALF_W);
        int z0 = (int)std::floor(p.pos.z - Player::HALF_W);
        int z1 = (int)std::floor(p.pos.z + Player::HALF_W);
        int y0 = (int)std::floor(p.pos.y);
        int y1 = (int)std::floor(p.pos.y + Player::HEIGHT - 0.1f);
        for (int y = y0; y <= y1; y++)
            for (int z = z0; z <= z1; z++)
                for (int x = x0; x <= x1; x++) {
                    uint8_t b = w.block(x, y, z);
                    if (b == B_WATER) p.inWater = true;
                    if (b == B_LAVA) p.inLava = true;
                }
        Vec3 eye = p.eyePos();
        uint8_t eb = w.block((int)std::floor(eye.x), (int)std::floor(eye.y),
                             (int)std::floor(eye.z));
        p.headInWater = eb == B_WATER;
        p.headInLava = eb == B_LAVA;
    }
    bool fluid = (p.inWater || p.inLava) && !p.flying;

    p.sneaking = in.sneak && !p.flying;
    p.sprinting = in.sprint && in.fwd && !p.sneaking;

    // wish direction
    float fwdX = std::sin(p.yaw), fwdZ = -std::cos(p.yaw);
    float rightX = std::cos(p.yaw), rightZ = std::sin(p.yaw);
    float ix = 0, iz = 0;
    if (in.fwd) { ix += fwdX; iz += fwdZ; }
    if (in.back) { ix -= fwdX; iz -= fwdZ; }
    if (in.right) { ix += rightX; iz += rightZ; }
    if (in.left) { ix -= rightX; iz -= rightZ; }
    float ilen = std::sqrt(ix * ix + iz * iz);
    if (ilen > 0) { ix /= ilen; iz /= ilen; }

    float speed = p.flying ? FLY_SPEED : WALK_SPEED;
    if (p.sprinting) speed *= p.flying ? 2.0f : 1.30f;
    if (p.sneaking) speed *= 0.30f;
    if (fluid) speed *= p.inLava ? 0.35f : 0.5f;

    float k = p.flying ? 6.0f : (p.onGround ? 16.0f : (fluid ? 8.0f : 3.0f));
    float blend = 1.0f - std::exp(-k * dt);
    p.vel.x += (ix * speed - p.vel.x) * blend;
    p.vel.z += (iz * speed - p.vel.z) * blend;

    // vertical
    if (p.flying) {
        float target = (in.jump ? speed : 0.0f) + (in.sneak ? -speed : 0.0f);
        p.vel.y += (target - p.vel.y) * (1.0f - std::exp(-10.0f * dt));
    } else if (fluid) {
        float grav = p.inLava ? 10.0f : 14.0f;
        p.vel.y -= grav * dt;
        p.vel.y *= std::exp(-(p.inLava ? 4.0f : 2.2f) * dt);
        if (in.jump) p.vel.y += (p.inLava ? 26.0f : 38.0f) * dt;
        float cap = p.inLava ? 2.2f : 4.4f;
        p.vel.y = clampf(p.vel.y, -cap, cap);
        // climb out onto a ledge
        if (in.jump && p.collidedHoriz) p.vel.y = std::max(p.vel.y, 5.2f);
    } else {
        p.vel.y -= GRAVITY * dt;
        if (p.vel.y < TERMINAL) p.vel.y = TERMINAL;
        if (in.jump && p.onGround) p.vel.y = JUMP_VEL;
    }

    // integrate with substeps to avoid tunneling
    Vec3 disp = p.vel * dt;
    float maxD = std::max({std::fabs(disp.x), std::fabs(disp.y), std::fabs(disp.z)});
    int steps = std::max(1, std::min(8, (int)std::ceil(maxD / 0.4f)));
    bool wasOnGround = p.onGround;
    p.onGround = false;
    p.collidedHoriz = false;
    for (int s = 0; s < steps; s++) {
        float sx = disp.x / steps, sy = disp.y / steps, sz = disp.z / steps;
        if (p.sneaking && wasOnGround && !p.flying) {
            // sneak edge protection: don't step off ledges
            if (sx != 0 && hasGroundUnder(w, p, 0, 0) && !hasGroundUnder(w, p, sx, 0))
                sx = 0;
            if (sz != 0 && hasGroundUnder(w, p, 0, 0) && !hasGroundUnder(w, p, 0, sz))
                sz = 0;
        }
        moveAxis(p, w, 1, sy);
        moveAxis(p, w, 0, sx);
        moveAxis(p, w, 2, sz);
        wasOnGround = wasOnGround || p.onGround;
    }
    if (p.flying && (p.inWater == false) && p.onGround && in.sneak) {
        // landing while descending in fly mode keeps flying (MC creative)
    }

    if (p.onGround) {
        float hv = std::sqrt(p.vel.x * p.vel.x + p.vel.z * p.vel.z);
        p.distWalked += hv * dt;
    }
}
