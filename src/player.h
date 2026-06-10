// Player state and Minecraft-like movement physics: AABB collision resolved
// per axis, walking/sprinting/sneaking (with edge protection), jumping,
// swimming and creative flight.
#pragma once
#include "vmath.h"

struct World;

struct InputState {
    bool fwd = false, back = false, left = false, right = false;
    bool jump = false, sneak = false, sprint = false;
};

struct Player {
    Vec3 pos{8.5f, 90.0f, 8.5f};  // feet center
    Vec3 vel{0, 0, 0};
    float yaw = 0, pitch = 0;     // radians; yaw 0 faces -Z, pitch>0 looks up
    bool onGround = false, flying = false, sprinting = false, sneaking = false;
    bool inWater = false, inLava = false, headInWater = false, headInLava = false;
    bool collidedHoriz = false;
    float distWalked = 0;  // accumulated for view bobbing

    static constexpr float HALF_W = 0.3f;
    static constexpr float HEIGHT = 1.8f;
    static constexpr float REACH = 5.0f;

    float eyeHeight() const { return sneaking && !flying ? 1.27f : 1.62f; }
    Vec3 eyePos() const { return {pos.x, pos.y + eyeHeight(), pos.z}; }
    Vec3 lookDir() const {
        float cp = std::cos(pitch);
        return {std::sin(yaw) * cp, std::sin(pitch), -std::cos(yaw) * cp};
    }
};

void playerUpdate(Player& p, World& w, const InputState& in, float dt);
bool playerIntersectsBlock(const Player& p, int bx, int by, int bz);
