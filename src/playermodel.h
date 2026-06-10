// Remote player rendering: classic blocky humanoid (head, torso, arms, legs)
// with a procedurally painted skin, walk/swing animation, smoothed network
// interpolation and screen-space name tag anchors.
#pragma once
#include "glcore.h"
#include "netplayer.h"
#include "vmath.h"
#include <string>
#include <unordered_map>
#include <vector>

struct Renderer;
struct World;
struct SkyColors;

struct PlayerModels {
    static constexpr int SKIN_VARIANTS = 4;
    GLuint skins[SKIN_VARIANTS] = {};

    struct Smooth {
        Vec3 pos;
        float yaw = 0, pitch = 0;
        float walkPhase = 0, walkAmp = 0;
        float swingT = 1.0f;
        double lastSeen = 0;
        bool init = false;
    };
    std::unordered_map<uint8_t, Smooth> smooth;

    struct Tag {
        std::string name;
        float sx = 0, sy = 0;  // screen pixels
        float dist = 0;
        bool visible = false;
    };

    void init(Renderer& r);
    // interpolates toward the latest network states, draws all models, and
    // returns name-tag anchor points projected to the screen
    void drawAll(Renderer& r, World& w, const SkyColors& sc,
                 const std::vector<NetPlayerView>& views, float dt,
                 std::vector<Tag>& tags);
};
