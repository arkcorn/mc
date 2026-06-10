// Network-visible player state, shared between server and client code.
#pragma once
#include "vmath.h"
#include <cstdint>
#include <string>

struct NetPlayerView {
    uint8_t id = 0;
    std::string name;
    Vec3 pos;  // feet position
    float yaw = 0, pitch = 0;
    uint8_t flags = 0;  // PF_* bits
};
