#include "playermodel.h"
#include "net.h"
#include "noise.h"
#include "renderer.h"
#include "world.h"
#include <algorithm>
#include <cmath>

namespace {

constexpr int SKIN_W = 64, SKIN_H = 32;
constexpr float PX = 1.8f / 32.0f;  // one skin pixel in meters

struct C3 { uint8_t r, g, b; };

const C3 SHIRTS[PlayerModels::SKIN_VARIANTS] = {
    {0, 158, 158}, {214, 126, 44}, {104, 168, 70}, {146, 94, 184}};

void paintSkin(uint8_t* px, int variant) {
    const C3 skin = {233, 180, 140}, hair = {74, 52, 32}, pants = {62, 68, 110};
    const C3 shoes = {58, 54, 50}, shirt = SHIRTS[variant];
    auto put = [&](int x, int y, C3 c, float f = 1.0f) {
        uint8_t* p = px + (y * SKIN_W + x) * 4;
        p[0] = (uint8_t)std::min(255.0f, c.r * f);
        p[1] = (uint8_t)std::min(255.0f, c.g * f);
        p[2] = (uint8_t)std::min(255.0f, c.b * f);
        p[3] = 255;
    };
    auto noise = [&](int x, int y) {
        return 0.88f + hashToFloat(hashCoords2(x, y, 0x5C1Au + variant)) * 0.22f;
    };
    auto fillRect = [&](int x0, int y0, int w, int h, C3 c) {
        for (int y = y0; y < y0 + h; y++)
            for (int x = x0; x < x0 + w; x++) put(x, y, c, noise(x, y));
    };

    // --- head: front(0,0) right(8,0) back(16,0) left(24,0) top(32,0) bottom(40,0)
    fillRect(0, 0, 8, 8, skin);
    fillRect(0, 0, 8, 2, hair);                  // fringe
    put(1, 4, {240, 240, 240}); put(2, 4, {62, 60, 160});   // eyes
    put(5, 4, {62, 60, 160}); put(6, 4, {240, 240, 240});
    put(3, 6, {170, 110, 80}); put(4, 6, {170, 110, 80});   // mouth
    fillRect(8, 0, 8, 8, skin);   fillRect(8, 0, 8, 2, hair);    // right
    fillRect(16, 0, 8, 8, hair);  fillRect(16, 5, 8, 3, skin);   // back (hairy)
    fillRect(24, 0, 8, 8, skin);  fillRect(24, 0, 8, 2, hair);   // left
    fillRect(32, 0, 8, 8, hair);                                  // top
    fillRect(40, 0, 8, 8, skin);                                  // bottom

    // --- body: front(0,8) back(8,8) side(16,8) 8x12 / 4x12
    fillRect(0, 8, 8, 12, shirt);
    fillRect(8, 8, 8, 12, shirt);
    fillRect(16, 8, 4, 12, shirt);
    for (int x = 0; x < 8; x++) put(x, 19, shirt, 0.7f);  // hem shading

    // --- arm (20,8) 4x12: sleeve on top, skin below
    fillRect(20, 8, 4, 12, skin);
    fillRect(20, 8, 4, 5, shirt);

    // --- leg (24,8) 4x12: pants + shoes
    fillRect(24, 8, 4, 12, pants);
    fillRect(24, 17, 4, 3, shoes);
}

// face order: 0 front(-Z) 1 back(+Z) 2 +X 3 -X 4 top 5 bottom
const float FACE[6][4][3] = {
    {{-1, -1, -1}, {1, -1, -1}, {1, 1, -1}, {-1, 1, -1}},
    {{1, -1, 1}, {-1, -1, 1}, {-1, 1, 1}, {1, 1, 1}},
    {{1, -1, -1}, {1, -1, 1}, {1, 1, 1}, {1, 1, -1}},
    {{-1, -1, 1}, {-1, -1, -1}, {-1, 1, -1}, {-1, 1, 1}},
    {{-1, 1, -1}, {1, 1, -1}, {1, 1, 1}, {-1, 1, 1}},
    {{-1, -1, 1}, {1, -1, 1}, {1, -1, -1}, {-1, -1, -1}},
};
const float FACE_SHADE[6] = {0.85f, 0.85f, 0.62f, 0.62f, 1.0f, 0.45f};

struct UVRect { float u0, v0, u1, v1; };  // skin pixels

void addBox(Renderer& r, const Vec3& worldBase, float yaw, Vec3 center, Vec3 half,
            Vec3 pivot, float rotX, const UVRect uv[6], const float light[3]) {
    float cy = std::cos(yaw), sy = std::sin(yaw);
    float cr = std::cos(rotX), sr = std::sin(rotX);
    auto xf = [&](float lx, float ly, float lz) -> Vec3 {
        // limb rotation about the pivot, around the local X axis
        float py = ly - pivot.y, pz = lz - pivot.z;
        float ry = py * cr - pz * sr, rz = py * sr + pz * cr;
        ly = ry + pivot.y;
        lz = rz + pivot.z;
        // body yaw (local -Z is the facing direction)
        float wx = lx * cy - lz * sy;
        float wz = lx * sy + lz * cy;
        return {worldBase.x + wx, worldBase.y + ly, worldBase.z + wz};
    };
    for (int f = 0; f < 6; f++) {
        Renderer::QuadVert q[4];
        const UVRect& u = uv[f];
        const float cu[4][2] = {{u.u0, u.v1}, {u.u1, u.v1}, {u.u1, u.v0}, {u.u0, u.v0}};
        for (int k = 0; k < 4; k++) {
            Vec3 p = xf(center.x + FACE[f][k][0] * half.x,
                        center.y + FACE[f][k][1] * half.y,
                        center.z + FACE[f][k][2] * half.z);
            q[k].x = p.x; q[k].y = p.y; q[k].z = p.z;
            q[k].u = cu[k][0] / SKIN_W;
            q[k].v = cu[k][1] / SKIN_H;
            float s = FACE_SHADE[f];
            q[k].rgba[0] = (uint8_t)std::min(255.0f, 255.0f * light[0] * s);
            q[k].rgba[1] = (uint8_t)std::min(255.0f, 255.0f * light[1] * s);
            q[k].rgba[2] = (uint8_t)std::min(255.0f, 255.0f * light[2] * s);
            q[k].rgba[3] = 255;
        }
        r.pushWorldQuad(q);
    }
}

const UVRect HEAD_UV[6] = {{0, 0, 8, 8},   {16, 0, 24, 8}, {8, 0, 16, 8},
                           {24, 0, 32, 8}, {32, 0, 40, 8}, {40, 0, 48, 8}};
const UVRect BODY_UV[6] = {{0, 8, 8, 20},  {8, 8, 16, 20}, {16, 8, 20, 20},
                           {16, 8, 20, 20}, {16, 8, 20, 12}, {16, 8, 20, 12}};
const UVRect ARM_UV[6] = {{20, 8, 24, 20}, {20, 8, 24, 20}, {20, 8, 24, 20},
                          {20, 8, 24, 20}, {20, 8, 24, 12}, {20, 14, 24, 20}};
const UVRect LEG_UV[6] = {{24, 8, 28, 20}, {24, 8, 28, 20}, {24, 8, 28, 20},
                          {24, 8, 28, 20}, {24, 8, 28, 12}, {24, 14, 28, 20}};

float angleLerp(float a, float b, float t) {
    float d = b - a;
    while (d > 3.14159265f) d -= 6.2831853f;
    while (d < -3.14159265f) d += 6.2831853f;
    return a + d * t;
}

}  // namespace

void PlayerModels::init(Renderer& r) {
    std::vector<uint8_t> px(SKIN_W * SKIN_H * 4);
    for (int v = 0; v < SKIN_VARIANTS; v++) {
        paintSkin(px.data(), v);
        skins[v] = r.createTexture(px.data(), SKIN_W, SKIN_H);
    }
}

void PlayerModels::drawAll(Renderer& r, World& w, const SkyColors& sc,
                           const std::vector<NetPlayerView>& views, float dt,
                           std::vector<Tag>& tags) {
    double now = netNow();
    // drop smoothing state for players no longer present
    for (auto it = smooth.begin(); it != smooth.end();) {
        bool found = false;
        for (auto& v : views)
            if (v.id == it->first) found = true;
        if (!found) it = smooth.erase(it);
        else ++it;
    }
    if (views.empty()) return;

    glDisable(GL_CULL_FACE);
    for (const auto& v : views) {
        Smooth& s = smooth[v.id];
        if (!s.init) {
            s.pos = v.pos;
            s.yaw = v.yaw;
            s.pitch = v.pitch;
            s.init = true;
        }
        Vec3 before = s.pos;
        float blend = 1.0f - std::exp(-14.0f * dt);
        Vec3 delta = v.pos - s.pos;
        if (length(delta) > 8.0f) s.pos = v.pos;  // teleport snap
        else s.pos += delta * blend;
        s.yaw = angleLerp(s.yaw, v.yaw, blend);
        s.pitch = lerpf(s.pitch, v.pitch, blend);
        s.lastSeen = now;

        // walk animation from observed horizontal speed
        float dx = s.pos.x - before.x, dz = s.pos.z - before.z;
        float speed = dt > 0 ? std::sqrt(dx * dx + dz * dz) / dt : 0;
        s.walkAmp = lerpf(s.walkAmp, clampf(speed / 4.3f, 0.0f, 1.0f),
                          std::min(1.0f, 10.0f * dt));
        s.walkPhase += speed * 2.2f * dt;
        if (v.flags & PF_SWINGING) {
            s.swingT += dt * 3.5f;
            if (s.swingT >= 1.0f) s.swingT -= 1.0f;
        } else if (s.swingT < 1.0f) {
            s.swingT = std::min(1.0f, s.swingT + dt * 3.5f);
        }

        // light at the body center
        int lx = (int)std::floor(s.pos.x), ly = (int)std::floor(s.pos.y + 0.9f),
            lz = (int)std::floor(s.pos.z);
        auto curve = [](float x) { return x / (4.0f - 3.0f * x); };
        float sl = curve(w.skyLight(lx, ly, lz) / 15.0f) * sc.daylight;
        float bl = curve(w.blockLight(lx, ly, lz) / 15.0f);
        float light[3] = {std::max(sl, bl * 1.15f) + 0.04f,
                          std::max(sl, bl * 0.95f) + 0.04f,
                          std::max(sl, bl * 0.70f) + 0.04f};

        float legSwing = std::sin(s.walkPhase) * 0.85f * s.walkAmp;
        float armSwing = -legSwing * 0.85f;
        float useSwing = std::sin(s.swingT * 3.14159f) * 1.5f;

        // head (pitch about the neck)
        addBox(r, s.pos, s.yaw, {0, 1.575f, 0}, {4 * PX, 4 * PX, 4 * PX},
               {0, 1.35f, 0}, -s.pitch * 0.8f, HEAD_UV, light);
        // torso
        addBox(r, s.pos, s.yaw, {0, 1.0125f, 0}, {4 * PX, 6 * PX, 2 * PX},
               {0, 0, 0}, 0, BODY_UV, light);
        // arms (right arm also swings when using)
        addBox(r, s.pos, s.yaw, {-6 * PX, 1.0125f, 0}, {2 * PX, 6 * PX, 2 * PX},
               {0, 1.2375f, 0}, armSwing, ARM_UV, light);
        addBox(r, s.pos, s.yaw, {6 * PX, 1.0125f, 0}, {2 * PX, 6 * PX, 2 * PX},
               {0, 1.2375f, 0}, -armSwing - useSwing, ARM_UV, light);
        // legs
        addBox(r, s.pos, s.yaw, {-2 * PX, 0.3375f, 0}, {2 * PX, 6 * PX, 2 * PX},
               {0, 0.675f, 0}, legSwing, LEG_UV, light);
        addBox(r, s.pos, s.yaw, {2 * PX, 0.3375f, 0}, {2 * PX, 6 * PX, 2 * PX},
               {0, 0.675f, 0}, -legSwing, LEG_UV, light);

        r.flushWorldQuads(skins[v.id % SKIN_VARIANTS]);

        // name tag anchor above the head
        Tag tag;
        tag.name = v.name;
        Vec3 anchor = {s.pos.x, s.pos.y + 2.1f, s.pos.z};
        const float* m = r.vp.m;
        float cw = m[3] * anchor.x + m[7] * anchor.y + m[11] * anchor.z + m[15];
        if (cw > 0.1f) {
            float cx = m[0] * anchor.x + m[4] * anchor.y + m[8] * anchor.z + m[12];
            float cyc = m[1] * anchor.x + m[5] * anchor.y + m[9] * anchor.z + m[13];
            float ndcx = cx / cw, ndcy = cyc / cw;
            if (std::fabs(ndcx) < 1.2f && std::fabs(ndcy) < 1.2f) {
                tag.sx = (ndcx * 0.5f + 0.5f) * r.fbw;
                tag.sy = (1.0f - (ndcy * 0.5f + 0.5f)) * r.fbh;
                tag.dist = cw;
                tag.visible = true;
            }
        }
        tags.push_back(tag);
    }
    glEnable(GL_CULL_FACE);
}
