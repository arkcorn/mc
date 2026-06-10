// All OpenGL plumbing: shader programs, the procedural texture set, chunk
// mesh upload/draw with frustum culling, sky/sun/moon/stars/clouds, block
// selection & breaking overlays, particles, the held item, and a small
// batched 2D UI layer (rects, textured quads, bitmap text).
#pragma once
#include "glcore.h"
#include "mesher.h"
#include "textures.h"
#include "vmath.h"
#include <cstdint>
#include <string>
#include <vector>

struct World;
struct Particles;

struct RenderStats {
    int chunksDrawn = 0, chunksConsidered = 0;
    long long verts = 0;
};

// Time-of-day derived colors and factors.
struct SkyColors {
    Vec3 zenith, horizon, fog;
    Vec3 sunGlow;
    Vec3 sunDir;
    float daylight = 1;  // multiplier for the sky light channel (>= moonlight floor)
    float night = 0;     // star visibility 0..1
};
SkyColors computeSky(float timeOfDay);

struct Renderer {
    int fbw = 1280, fbh = 720;
    float aspect = 16.0f / 9.0f;
    float fovY = 70.0f * 3.14159265f / 180.0f;

    Mat4 proj, view, vp;
    Frustum frustum;
    Vec3 camPos, camFwd, camRight, camUp;

    bool init(uint32_t seed);
    void resize(int w, int h);
    void setCamera(const Vec3& eye, float yaw, float pitch, float fovDeg);
    void animateLiquids(double gameTime);

    void clear(const SkyColors& sc);
    void drawSky(const SkyColors& sc, double time);
    void drawCelestials(const SkyColors& sc);
    void beginChunkPass(const SkyColors& sc, float fogStart, float fogEnd,
                        const Vec3& fogColor);
    void drawChunksOpaque(World& w, int pcx, int pcz, int viewDist, RenderStats& rs);
    void drawChunksWater(World& w);
    void drawSelectionBox(int x, int y, int z);
    void drawBreakOverlay(int x, int y, int z, int stage);
    void drawParticles(const Particles& ps, const SkyColors& sc);
    void drawClouds(double time, const SkyColors& sc);
    void drawHeldItem(uint8_t blockId, int skyL, int blkL, const SkyColors& sc,
                      float swing, float bobPhase, float bobAmp);

    void uploadChunkMesh(Chunk* c, const MeshData& solid, const MeshData& water);
    void freeChunkMesh(Chunk* c);

    // ---- UI: pixel coordinates, origin at top-left ----
    void uiBegin();
    void uiRect(float x, float y, float w, float h, uint32_t rgba);
    // uv in texels of the given texture (texW/texH for normalization)
    void uiRectUV(GLuint tex, int texW, int texH, float x, float y, float w, float h,
                  float u0, float v0, float u1, float v1, uint32_t rgba);
    void uiQuad4(GLuint tex, int texW, int texH, const float xy[4][2],
                 const float uv[4][2], uint32_t rgba);
    void uiText(float x, float y, float scale, const std::string& s, uint32_t rgba,
                bool shadow = true);
    float uiTextWidth(float scale, const std::string& s) const;
    void uiCrosshair();
    void uiFlush();

    bool screenshotPNG(const std::string& path);

    // ---- world-space textured quads (used for remote player models) ----
    struct QuadVert {
        float x, y, z, u, v;
        uint8_t rgba[4];
    };
    void pushWorldQuad(const QuadVert v[4]);   // corners in CCW order
    void flushWorldQuads(GLuint tex);          // draws with the current camera
    GLuint createTexture(const uint8_t* rgba, int w, int h);

    GLuint texAtlas = 0, texSun = 0, texMoon = 0, texFont = 0, texWhite = 0;

  private:
    GLuint progChunk = 0, progSky = 0, progQuads = 0, progClouds = 0, progLines = 0,
           progUI = 0;
    // chunk uniforms
    GLint uC_vp, uC_origin, uC_cam, uC_tex, uC_daylight, uC_fogColor, uC_fogRange,
        uC_alphaCut;
    // sky uniforms
    GLint uS_fwd, uS_right, uS_up, uS_tanA, uS_zenith, uS_horizon, uS_voidc, uS_sun,
        uS_glow, uS_night, uS_time;
    // quads (world-space textured+colored) uniforms
    GLint uQ_vp, uQ_tex;
    // clouds
    GLint uK_vp, uK_center, uK_extent, uK_y, uK_offset, uK_color, uK_alpha, uK_cam;
    // lines
    GLint uL_vp, uL_color;
    // ui
    GLint uU_screen, uU_tex, uU_useTex;

    GLuint skyVao = 0, skyVbo = 0;
    GLuint quadVao = 0, quadVbo = 0;     // dynamic world-space quads
    GLuint lineVao = 0, lineVbo = 0;
    GLuint cloudVao = 0, cloudVbo = 0;
    GLuint uiVao = 0, uiVbo = 0;
    GLuint heldVao = 0, heldVbo = 0, heldEbo = 0;

    uint8_t waterFrames[LIQUID_FRAMES][TILE_PX * TILE_PX * 4];
    uint8_t lavaFrames[LIQUID_FRAMES][TILE_PX * TILE_PX * 4];
    int liquidFrame = -1;

    struct UIVert {
        float x, y, u, v;
        uint8_t rgba[4];
    };
    std::vector<UIVert> uiBatch;
    GLuint uiBatchTex = 0;
    bool uiBatchUseTex = false;

    std::vector<QuadVert> quadBatch;

    struct VisChunk {
        Chunk* c;
        float dist;
    };
    std::vector<VisChunk> visible;

    void flushQuads(GLuint tex);
    void pushUI(GLuint tex, bool useTex, const float xy[4][2], const float uv[4][2],
                uint32_t rgba);
};
