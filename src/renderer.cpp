#include "renderer.h"
#include "blocks.h"
#include "font.h"
#include "image.h"
#include "particles.h"
#include "world.h"
#include "worldgen.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

// ---------------------------------------------------------------- shaders

static const char* VS_CHUNK = R"GLSL(
#version 330 core
layout(location=0) in vec3 aPos;     // 1/16 block units, chunk-relative
layout(location=1) in vec2 aUV;      // atlas pixels
layout(location=2) in vec4 aLight;   // sky, blk, ao, flags
layout(location=3) in vec4 aTint;
uniform mat4 uVP;
uniform vec3 uOrigin;
uniform vec3 uCam;
out vec2 vUV;
out vec3 vTint;
out vec2 vLight;
out float vAO;
out float vDist;
void main(){
    vec3 wp = uOrigin + aPos*(1.0/16.0);
    gl_Position = uVP*vec4(wp,1.0);
    vUV = aUV*(1.0/256.0);
    vLight = aLight.xy*(1.0/15.0);
    vAO = 0.4 + 0.2*aLight.z;
    vTint = aTint.rgb;
    vDist = distance(wp,uCam);
}
)GLSL";

static const char* FS_CHUNK = R"GLSL(
#version 330 core
in vec2 vUV;
in vec3 vTint;
in vec2 vLight;
in float vAO;
in float vDist;
uniform sampler2D uTex;
uniform float uDaylight;
uniform vec3 uFogColor;
uniform vec2 uFogRange;
uniform float uAlphaCut;
out vec4 frag;
float curve(float x){ return x/(4.0-3.0*x); }
void main(){
    vec4 tex = texture(uTex, vUV);
    if(tex.a < uAlphaCut) discard;
    float s = curve(vLight.x)*uDaylight;
    float b = curve(vLight.y);
    vec3 skyCol = s*mix(vec3(0.45,0.55,0.95),vec3(1.0),clamp(uDaylight,0.0,1.0));
    vec3 blkCol = b*vec3(1.15,0.95,0.70);
    vec3 light = max(skyCol, blkCol)+vec3(0.035);
    vec3 col = tex.rgb*vTint*light*vAO;
    float f = clamp((vDist-uFogRange.x)/(uFogRange.y-uFogRange.x),0.0,1.0);
    col = mix(col, uFogColor, f*f);
    frag = vec4(col, tex.a);
}
)GLSL";

static const char* VS_SKY = R"GLSL(
#version 330 core
layout(location=0) in vec2 aPos;
out vec2 vNDC;
void main(){ vNDC = aPos; gl_Position = vec4(aPos,0.9999,1.0); }
)GLSL";

static const char* FS_SKY = R"GLSL(
#version 330 core
in vec2 vNDC;
uniform vec3 uFwd, uRight, uUp;
uniform vec2 uTanA;          // tanHalfFov*aspect, tanHalfFov
uniform vec3 uZenith, uHorizon, uVoid;
uniform vec3 uSunDir;
uniform vec3 uGlow;
uniform float uNight;
uniform float uTime;
out vec4 frag;
float hash3(vec3 p){ return fract(sin(dot(p,vec3(12.9898,78.233,37.719)))*43758.5453); }
void main(){
    vec3 dir = normalize(uFwd + uRight*vNDC.x*uTanA.x + uUp*vNDC.y*uTanA.y);
    float t = dir.y;
    vec3 col;
    if(t > 0.0) col = mix(uHorizon, uZenith, pow(t, 0.7));
    else        col = mix(uHorizon, uVoid, clamp(-t*4.0, 0.0, 1.0));
    float sd = max(dot(dir, uSunDir), 0.0);
    col += uGlow*pow(sd, 10.0);
    if(uNight > 0.001 && t > -0.2){
        vec3 g = floor(dir*70.0);
        float h = hash3(g);
        if(h > 0.9975){
            float tw = 0.6 + 0.4*sin(uTime*2.5 + h*87.0);
            col += vec3(0.9)*uNight*tw;
        }
    }
    frag = vec4(col,1.0);
}
)GLSL";

static const char* VS_QUADS = R"GLSL(
#version 330 core
layout(location=0) in vec3 aPos;
layout(location=1) in vec2 aUV;
layout(location=2) in vec4 aColor;
uniform mat4 uVP;
out vec2 vUV;
out vec4 vColor;
void main(){ gl_Position = uVP*vec4(aPos,1.0); vUV=aUV; vColor=aColor; }
)GLSL";

static const char* FS_QUADS = R"GLSL(
#version 330 core
in vec2 vUV;
in vec4 vColor;
uniform sampler2D uTex;
out vec4 frag;
void main(){
    frag = texture(uTex, vUV)*vColor;
    if(frag.a < 0.01) discard;
}
)GLSL";

static const char* VS_CLOUDS = R"GLSL(
#version 330 core
layout(location=0) in vec2 aXZ;
uniform mat4 uVP;
uniform vec2 uCenter;
uniform float uExtent;
uniform float uY;
out vec2 vXZ;
void main(){
    vec3 wp = vec3(uCenter.x + aXZ.x*uExtent, uY, uCenter.y + aXZ.y*uExtent);
    vXZ = wp.xz;
    gl_Position = uVP*vec4(wp,1.0);
}
)GLSL";

static const char* FS_CLOUDS = R"GLSL(
#version 330 core
in vec2 vXZ;
uniform float uOffset;
uniform vec3 uColor;
uniform float uAlpha;
uniform vec2 uCam;
uniform float uExtent;
out vec4 frag;
float hash2(vec2 p){ return fract(sin(dot(p,vec2(127.1,311.7)))*43758.5453); }
void main(){
    vec2 p = vXZ + vec2(uOffset, 0.0);
    vec2 cell = floor(p/12.0);
    float n = 0.6*hash2(cell) + 0.4*hash2(floor(cell/4.0));
    if(n < 0.60) discard;
    float d = length(vXZ-uCam);
    float a = uAlpha*(1.0 - smoothstep(0.55, 0.95, d/uExtent));
    frag = vec4(uColor, a);
}
)GLSL";

static const char* VS_LINES = R"GLSL(
#version 330 core
layout(location=0) in vec3 aPos;
uniform mat4 uVP;
void main(){ gl_Position = uVP*vec4(aPos,1.0); }
)GLSL";

static const char* FS_LINES = R"GLSL(
#version 330 core
uniform vec4 uColor;
out vec4 frag;
void main(){ frag = uColor; }
)GLSL";

static const char* VS_UI = R"GLSL(
#version 330 core
layout(location=0) in vec2 aPos;   // pixels, origin top-left
layout(location=1) in vec2 aUV;    // normalized
layout(location=2) in vec4 aColor;
uniform vec2 uScreen;
out vec2 vUV;
out vec4 vColor;
void main(){
    vec2 ndc = vec2(aPos.x/uScreen.x*2.0-1.0, 1.0-aPos.y/uScreen.y*2.0);
    gl_Position = vec4(ndc,0.0,1.0);
    vUV = aUV;
    vColor = aColor;
}
)GLSL";

static const char* FS_UI = R"GLSL(
#version 330 core
in vec2 vUV;
in vec4 vColor;
uniform sampler2D uTex;
uniform int uUseTex;
out vec4 frag;
void main(){
    vec4 t = (uUseTex==1) ? texture(uTex, vUV) : vec4(1.0);
    frag = t*vColor;
    if(frag.a < 0.004) discard;
}
)GLSL";

// ---------------------------------------------------------------- helpers

static GLuint compileShader(GLenum type, const char* src, const char* name) {
    GLuint sh = glCreateShader(type);
    glShaderSource(sh, 1, &src, nullptr);
    glCompileShader(sh);
    GLint ok = 0;
    glGetShaderiv(sh, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[2048];
        glGetShaderInfoLog(sh, sizeof(log), nullptr, log);
        std::fprintf(stderr, "shader %s: %s\n", name, log);
    }
    return sh;
}

static GLuint linkProgram(const char* vs, const char* fs, const char* name) {
    GLuint v = compileShader(GL_VERTEX_SHADER, vs, name);
    GLuint f = compileShader(GL_FRAGMENT_SHADER, fs, name);
    GLuint p = glCreateProgram();
    glAttachShader(p, v);
    glAttachShader(p, f);
    glLinkProgram(p);
    GLint ok = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[2048];
        glGetProgramInfoLog(p, sizeof(log), nullptr, log);
        std::fprintf(stderr, "link %s: %s\n", name, log);
    }
    glDeleteShader(v);
    glDeleteShader(f);
    return p;
}

static GLuint makeTexture(const uint8_t* rgba, int w, int h) {
    GLuint t = 0;
    glGenTextures(1, &t);
    glBindTexture(GL_TEXTURE_2D, t);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    return t;
}

static void setupChunkAttribs() {
    const GLsizei S = sizeof(ChunkVert);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_SHORT, GL_FALSE, S, (void*)0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_UNSIGNED_SHORT, GL_FALSE, S, (void*)6);
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 4, GL_UNSIGNED_BYTE, GL_FALSE, S, (void*)10);
    glEnableVertexAttribArray(3);
    glVertexAttribPointer(3, 4, GL_UNSIGNED_BYTE, GL_TRUE, S, (void*)14);
}

// ---------------------------------------------------------------- sky

SkyColors computeSky(float t) {
    SkyColors sc;
    float theta = t * 6.2831853f;
    sc.sunDir = normalize(Vec3{std::cos(theta), std::sin(theta), 0.18f});
    float sunH = sc.sunDir.y;

    float dl = smoothstepf(-0.10f, 0.22f, sunH);
    sc.daylight = std::max(0.22f, dl);  // moonlight floor
    sc.night = 1.0f - smoothstepf(-0.18f, 0.02f, sunH);

    Vec3 dayZen = {0.42f, 0.65f, 1.0f}, dayHor = {0.72f, 0.83f, 0.99f};
    Vec3 nightZen = {0.012f, 0.014f, 0.04f}, nightHor = {0.035f, 0.05f, 0.10f};
    sc.zenith = lerp(nightZen, dayZen, dl);
    sc.horizon = lerp(nightHor, dayHor, dl);

    // sunrise/sunset glow
    float sunset = (1.0f - std::fabs(sunH) * 4.0f);
    sunset = clampf(sunset, 0.0f, 1.0f);
    sc.sunGlow = Vec3{1.0f, 0.45f, 0.12f} * (sunset * 0.55f) +
                 Vec3{0.25f, 0.22f, 0.15f} * (dl * 0.5f);
    sc.horizon += Vec3{0.30f, 0.10f, 0.0f} * (sunset * 0.55f * std::max(0.0f, sunH + 0.3f));
    sc.fog = sc.horizon;
    return sc;
}

// ---------------------------------------------------------------- init

bool Renderer::init(uint32_t seed) {
    progChunk = linkProgram(VS_CHUNK, FS_CHUNK, "chunk");
    progSky = linkProgram(VS_SKY, FS_SKY, "sky");
    progQuads = linkProgram(VS_QUADS, FS_QUADS, "quads");
    progClouds = linkProgram(VS_CLOUDS, FS_CLOUDS, "clouds");
    progLines = linkProgram(VS_LINES, FS_LINES, "lines");
    progUI = linkProgram(VS_UI, FS_UI, "ui");

    uC_vp = glGetUniformLocation(progChunk, "uVP");
    uC_origin = glGetUniformLocation(progChunk, "uOrigin");
    uC_cam = glGetUniformLocation(progChunk, "uCam");
    uC_tex = glGetUniformLocation(progChunk, "uTex");
    uC_daylight = glGetUniformLocation(progChunk, "uDaylight");
    uC_fogColor = glGetUniformLocation(progChunk, "uFogColor");
    uC_fogRange = glGetUniformLocation(progChunk, "uFogRange");
    uC_alphaCut = glGetUniformLocation(progChunk, "uAlphaCut");

    uS_fwd = glGetUniformLocation(progSky, "uFwd");
    uS_right = glGetUniformLocation(progSky, "uRight");
    uS_up = glGetUniformLocation(progSky, "uUp");
    uS_tanA = glGetUniformLocation(progSky, "uTanA");
    uS_zenith = glGetUniformLocation(progSky, "uZenith");
    uS_horizon = glGetUniformLocation(progSky, "uHorizon");
    uS_voidc = glGetUniformLocation(progSky, "uVoid");
    uS_sun = glGetUniformLocation(progSky, "uSunDir");
    uS_glow = glGetUniformLocation(progSky, "uGlow");
    uS_night = glGetUniformLocation(progSky, "uNight");
    uS_time = glGetUniformLocation(progSky, "uTime");

    uQ_vp = glGetUniformLocation(progQuads, "uVP");
    uQ_tex = glGetUniformLocation(progQuads, "uTex");

    uK_vp = glGetUniformLocation(progClouds, "uVP");
    uK_center = glGetUniformLocation(progClouds, "uCenter");
    uK_extent = glGetUniformLocation(progClouds, "uExtent");
    uK_y = glGetUniformLocation(progClouds, "uY");
    uK_offset = glGetUniformLocation(progClouds, "uOffset");
    uK_color = glGetUniformLocation(progClouds, "uColor");
    uK_alpha = glGetUniformLocation(progClouds, "uAlpha");
    uK_cam = glGetUniformLocation(progClouds, "uCam");

    uL_vp = glGetUniformLocation(progLines, "uVP");
    uL_color = glGetUniformLocation(progLines, "uColor");

    uU_screen = glGetUniformLocation(progUI, "uScreen");
    uU_tex = glGetUniformLocation(progUI, "uTex");
    uU_useTex = glGetUniformLocation(progUI, "uUseTex");

    // textures
    {
        std::vector<uint8_t> atlas(ATLAS_PX * ATLAS_PX * 4);
        buildAtlas(atlas.data(), seed);
        texAtlas = makeTexture(atlas.data(), ATLAS_PX, ATLAS_PX);

        uint8_t cel[CELESTIAL_PX * CELESTIAL_PX * 4];
        buildSunTexture(cel);
        texSun = makeTexture(cel, CELESTIAL_PX, CELESTIAL_PX);
        buildMoonTexture(cel);
        texMoon = makeTexture(cel, CELESTIAL_PX, CELESTIAL_PX);

        std::vector<uint8_t> font(FONT_TEX_W * FONT_TEX_H * 4);
        buildFontTexture(font.data());
        texFont = makeTexture(font.data(), FONT_TEX_W, FONT_TEX_H);

        uint8_t white[4] = {255, 255, 255, 255};
        texWhite = makeTexture(white, 1, 1);

        for (int f = 0; f < LIQUID_FRAMES; f++) {
            buildWaterFrame(f, waterFrames[f]);
            buildLavaFrame(f, lavaFrames[f]);
        }
    }

    // sky fullscreen triangle
    {
        float tri[6] = {-1, -1, 3, -1, -1, 3};
        glGenVertexArrays(1, &skyVao);
        glBindVertexArray(skyVao);
        glGenBuffers(1, &skyVbo);
        glBindBuffer(GL_ARRAY_BUFFER, skyVbo);
        glBufferData(GL_ARRAY_BUFFER, sizeof(tri), tri, GL_STATIC_DRAW);
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 8, (void*)0);
    }
    // dynamic world-space quads
    {
        glGenVertexArrays(1, &quadVao);
        glBindVertexArray(quadVao);
        glGenBuffers(1, &quadVbo);
        glBindBuffer(GL_ARRAY_BUFFER, quadVbo);
        glBufferData(GL_ARRAY_BUFFER, 1, nullptr, GL_STREAM_DRAW);
        const GLsizei S = sizeof(QuadVert);
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, S, (void*)0);
        glEnableVertexAttribArray(1);
        glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, S, (void*)12);
        glEnableVertexAttribArray(2);
        glVertexAttribPointer(2, 4, GL_UNSIGNED_BYTE, GL_TRUE, S, (void*)20);
    }
    // selection lines
    {
        glGenVertexArrays(1, &lineVao);
        glBindVertexArray(lineVao);
        glGenBuffers(1, &lineVbo);
        glBindBuffer(GL_ARRAY_BUFFER, lineVbo);
        glBufferData(GL_ARRAY_BUFFER, 24 * 3 * 4, nullptr, GL_STREAM_DRAW);
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 12, (void*)0);
    }
    // clouds quad
    {
        float q[12] = {-1, -1, 1, -1, 1, 1, 1, 1, -1, 1, -1, -1};
        glGenVertexArrays(1, &cloudVao);
        glBindVertexArray(cloudVao);
        glGenBuffers(1, &cloudVbo);
        glBindBuffer(GL_ARRAY_BUFFER, cloudVbo);
        glBufferData(GL_ARRAY_BUFFER, sizeof(q), q, GL_STATIC_DRAW);
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 8, (void*)0);
    }
    // UI
    {
        glGenVertexArrays(1, &uiVao);
        glBindVertexArray(uiVao);
        glGenBuffers(1, &uiVbo);
        glBindBuffer(GL_ARRAY_BUFFER, uiVbo);
        glBufferData(GL_ARRAY_BUFFER, 1, nullptr, GL_STREAM_DRAW);
        const GLsizei S = sizeof(UIVert);
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, S, (void*)0);
        glEnableVertexAttribArray(1);
        glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, S, (void*)8);
        glEnableVertexAttribArray(2);
        glVertexAttribPointer(2, 4, GL_UNSIGNED_BYTE, GL_TRUE, S, (void*)16);
    }
    // held item
    {
        glGenVertexArrays(1, &heldVao);
        glBindVertexArray(heldVao);
        glGenBuffers(1, &heldVbo);
        glBindBuffer(GL_ARRAY_BUFFER, heldVbo);
        glBufferData(GL_ARRAY_BUFFER, 1, nullptr, GL_STREAM_DRAW);
        glGenBuffers(1, &heldEbo);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, heldEbo);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER, 1, nullptr, GL_STREAM_DRAW);
        setupChunkAttribs();
    }
    glBindVertexArray(0);

    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);
    glFrontFace(GL_CCW);
    return glGetError() == 0;
}

void Renderer::resize(int w, int h) {
    fbw = std::max(1, w);
    fbh = std::max(1, h);
    aspect = (float)fbw / (float)fbh;
    glViewport(0, 0, fbw, fbh);
}

void Renderer::setCamera(const Vec3& eye, float yaw, float pitch, float fovDeg) {
    fovY = fovDeg * 3.14159265f / 180.0f;
    camPos = eye;
    float cp = std::cos(pitch);
    camFwd = {std::sin(yaw) * cp, std::sin(pitch), -std::cos(yaw) * cp};
    camRight = normalize(cross(camFwd, {0, 1, 0}));
    camUp = cross(camRight, camFwd);

    proj = Mat4::perspective(fovY, aspect, 0.08f, 1000.0f);
    Mat4 v = Mat4::identity();
    v.m[0] = camRight.x; v.m[4] = camRight.y; v.m[8] = camRight.z;
    v.m[1] = camUp.x;    v.m[5] = camUp.y;    v.m[9] = camUp.z;
    v.m[2] = -camFwd.x;  v.m[6] = -camFwd.y;  v.m[10] = -camFwd.z;
    v.m[12] = -dot(camRight, eye);
    v.m[13] = -dot(camUp, eye);
    v.m[14] = dot(camFwd, eye);
    view = v;
    vp = proj * view;
    frustum.fromMatrix(vp);
}

void Renderer::animateLiquids(double t) {
    int frame = (int)(t * 10.0) % LIQUID_FRAMES;
    if (frame == liquidFrame) return;
    liquidFrame = frame;
    glBindTexture(GL_TEXTURE_2D, texAtlas);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexSubImage2D(GL_TEXTURE_2D, 0, (T_WATER % ATLAS_TILES) * TILE_PX,
                    (T_WATER / ATLAS_TILES) * TILE_PX, TILE_PX, TILE_PX, GL_RGBA,
                    GL_UNSIGNED_BYTE, waterFrames[frame]);
    glTexSubImage2D(GL_TEXTURE_2D, 0, (T_LAVA % ATLAS_TILES) * TILE_PX,
                    (T_LAVA / ATLAS_TILES) * TILE_PX, TILE_PX, TILE_PX, GL_RGBA,
                    GL_UNSIGNED_BYTE, lavaFrames[(frame + 11) % LIQUID_FRAMES]);
}

// ---------------------------------------------------------------- passes

void Renderer::clear(const SkyColors& sc) {
    glClearColor(sc.fog.x, sc.fog.y, sc.fog.z, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
}

void Renderer::drawSky(const SkyColors& sc, double time) {
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glUseProgram(progSky);
    glUniform3f(uS_fwd, camFwd.x, camFwd.y, camFwd.z);
    glUniform3f(uS_right, camRight.x, camRight.y, camRight.z);
    glUniform3f(uS_up, camUp.x, camUp.y, camUp.z);
    float th = std::tan(fovY * 0.5f);
    glUniform2f(uS_tanA, th * aspect, th);
    glUniform3f(uS_zenith, sc.zenith.x, sc.zenith.y, sc.zenith.z);
    glUniform3f(uS_horizon, sc.horizon.x, sc.horizon.y, sc.horizon.z);
    Vec3 voidc = sc.zenith * 0.35f;
    glUniform3f(uS_voidc, voidc.x, voidc.y, voidc.z);
    glUniform3f(uS_sun, sc.sunDir.x, sc.sunDir.y, sc.sunDir.z);
    glUniform3f(uS_glow, sc.sunGlow.x, sc.sunGlow.y, sc.sunGlow.z);
    glUniform1f(uS_night, sc.night);
    glUniform1f(uS_time, (float)time);
    glBindVertexArray(skyVao);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glDepthMask(GL_TRUE);
    glEnable(GL_DEPTH_TEST);
}

void Renderer::flushQuads(GLuint tex) {
    if (quadBatch.empty()) return;
    glUseProgram(progQuads);
    glUniformMatrix4fv(uQ_vp, 1, GL_FALSE, vp.m);
    glUniform1i(uQ_tex, 0);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, tex);
    glBindVertexArray(quadVao);
    glBindBuffer(GL_ARRAY_BUFFER, quadVbo);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(quadBatch.size() * sizeof(QuadVert)),
                 quadBatch.data(), GL_STREAM_DRAW);
    glDrawArrays(GL_TRIANGLES, 0, (GLsizei)quadBatch.size());
    quadBatch.clear();
}

void Renderer::drawCelestials(const SkyColors& sc) {
    glDisable(GL_DEPTH_TEST);
    glDepthMask(GL_FALSE);
    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);

    auto emitQuad = [&](const Vec3& dir, float size, uint32_t abgr) {
        Vec3 center = camPos + dir * 420.0f;
        Vec3 r = normalize(cross(dir, {0, 0, 1}));
        if (length(r) < 0.1f) r = {1, 0, 0};
        Vec3 u = normalize(cross(r, dir));
        Vec3 p[4] = {center - r * size - u * size, center + r * size - u * size,
                     center + r * size + u * size, center - r * size + u * size};
        float uv[4][2] = {{0, 1}, {1, 1}, {1, 0}, {0, 0}};
        int order[6] = {0, 1, 2, 2, 3, 0};
        for (int k = 0; k < 6; k++) {
            QuadVert v;
            v.x = p[order[k]].x; v.y = p[order[k]].y; v.z = p[order[k]].z;
            v.u = uv[order[k]][0]; v.v = uv[order[k]][1];
            v.rgba[0] = (uint8_t)(abgr & 0xFF);
            v.rgba[1] = (uint8_t)((abgr >> 8) & 0xFF);
            v.rgba[2] = (uint8_t)((abgr >> 16) & 0xFF);
            v.rgba[3] = (uint8_t)((abgr >> 24) & 0xFF);
            quadBatch.push_back(v);
        }
    };

    glBlendFunc(GL_SRC_ALPHA, GL_ONE);  // additive sun
    emitQuad(sc.sunDir, 32.0f, 0xFFFFFFFFu);
    flushQuads(texSun);

    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    float moonA = clampf(sc.night * 1.4f, 0.0f, 1.0f);
    emitQuad(-sc.sunDir, 22.0f, ((uint32_t)(moonA * 255) << 24) | 0x00FFFFFFu);
    flushQuads(texMoon);

    glDisable(GL_BLEND);
    glEnable(GL_CULL_FACE);
    glDepthMask(GL_TRUE);
    glEnable(GL_DEPTH_TEST);
}

void Renderer::beginChunkPass(const SkyColors& sc, float fogStart, float fogEnd,
                              const Vec3& fogColor) {
    glUseProgram(progChunk);
    glUniformMatrix4fv(uC_vp, 1, GL_FALSE, vp.m);
    glUniform3f(uC_cam, camPos.x, camPos.y, camPos.z);
    glUniform1i(uC_tex, 0);
    glUniform1f(uC_daylight, sc.daylight);
    glUniform3f(uC_fogColor, fogColor.x, fogColor.y, fogColor.z);
    glUniform2f(uC_fogRange, fogStart, fogEnd);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, texAtlas);
}

void Renderer::drawChunksOpaque(World& w, int pcx, int pcz, int viewDist,
                                RenderStats& rs) {
    visible.clear();
    for (int dz = -viewDist; dz <= viewDist; dz++)
        for (int dx = -viewDist; dx <= viewDist; dx++) {
            Chunk* c = w.chunk(pcx + dx, pcz + dz);
            if (!c || !c->hasMesh) continue;
            rs.chunksConsidered++;
            Vec3 mn = {(float)(c->cx * CHUNK_X), (float)c->meshMinY,
                       (float)(c->cz * CHUNK_Z)};
            Vec3 mx = {mn.x + CHUNK_X, (float)c->meshMaxY, mn.z + CHUNK_Z};
            if (!frustum.aabbVisible(mn, mx)) continue;
            float cx = mn.x + 8 - camPos.x, cz = mn.z + 8 - camPos.z;
            visible.push_back({c, cx * cx + cz * cz});
        }
    std::sort(visible.begin(), visible.end(),
              [](const VisChunk& a, const VisChunk& b) { return a.dist < b.dist; });

    glUseProgram(progChunk);
    glUniform1f(uC_alphaCut, 0.5f);
    glDisable(GL_BLEND);
    for (auto& vc : visible) {
        Chunk* c = vc.c;
        if (!c->meshSolid.indexCount) continue;
        glUniform3f(uC_origin, (float)(c->cx * CHUNK_X), 0.0f, (float)(c->cz * CHUNK_Z));
        glBindVertexArray(c->meshSolid.vao);
        glDrawElements(GL_TRIANGLES, c->meshSolid.indexCount, GL_UNSIGNED_INT, nullptr);
        rs.chunksDrawn++;
        rs.verts += c->meshSolid.indexCount;
    }
}

void Renderer::drawChunksWater(World& w) {
    glUseProgram(progChunk);
    glUniform1f(uC_alphaCut, 0.0f);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDisable(GL_CULL_FACE);
    for (auto it = visible.rbegin(); it != visible.rend(); ++it) {
        Chunk* c = it->c;
        if (!c->meshWater.indexCount) continue;
        glUniform3f(uC_origin, (float)(c->cx * CHUNK_X), 0.0f, (float)(c->cz * CHUNK_Z));
        glBindVertexArray(c->meshWater.vao);
        glDrawElements(GL_TRIANGLES, c->meshWater.indexCount, GL_UNSIGNED_INT, nullptr);
    }
    glEnable(GL_CULL_FACE);
    glDisable(GL_BLEND);
}

void Renderer::drawSelectionBox(int x, int y, int z) {
    const float e = 0.004f;
    float x0 = x - e, y0 = y - e, z0 = z - e;
    float x1 = x + 1 + e, y1 = y + 1 + e, z1 = z + 1 + e;
    float v[24][3] = {
        {x0, y0, z0}, {x1, y0, z0}, {x1, y0, z0}, {x1, y0, z1},
        {x1, y0, z1}, {x0, y0, z1}, {x0, y0, z1}, {x0, y0, z0},
        {x0, y1, z0}, {x1, y1, z0}, {x1, y1, z0}, {x1, y1, z1},
        {x1, y1, z1}, {x0, y1, z1}, {x0, y1, z1}, {x0, y1, z0},
        {x0, y0, z0}, {x0, y1, z0}, {x1, y0, z0}, {x1, y1, z0},
        {x1, y0, z1}, {x1, y1, z1}, {x0, y0, z1}, {x0, y1, z1},
    };
    glUseProgram(progLines);
    glUniformMatrix4fv(uL_vp, 1, GL_FALSE, vp.m);
    glUniform4f(uL_color, 0.0f, 0.0f, 0.0f, 0.45f);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glLineWidth(2.0f);
    glBindVertexArray(lineVao);
    glBindBuffer(GL_ARRAY_BUFFER, lineVbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof(v), v, GL_STREAM_DRAW);
    glDrawArrays(GL_LINES, 0, 24);
    glDisable(GL_BLEND);
}

void Renderer::drawBreakOverlay(int x, int y, int z, int stage) {
    stage = std::min(9, std::max(0, stage));
    int tile = T_CRACK_0 + stage;
    float u0 = (tile % ATLAS_TILES) * TILE_PX / 256.0f;
    float v0 = (tile / ATLAS_TILES) * TILE_PX / 256.0f;
    float u1 = u0 + TILE_PX / 256.0f, v1 = v0 + TILE_PX / 256.0f;

    const float e = 0.002f;
    Vec3 p000 = {x - e, y - e, z - e}, p111 = {x + 1 + e, y + 1 + e, z + 1 + e};
    auto face = [&](Vec3 a, Vec3 b, Vec3 c2, Vec3 d) {
        Vec3 pts[4] = {a, b, c2, d};
        float uv[4][2] = {{u0, v1}, {u1, v1}, {u1, v0}, {u0, v0}};
        int order[6] = {0, 1, 2, 2, 3, 0};
        for (int k = 0; k < 6; k++) {
            QuadVert v;
            v.x = pts[order[k]].x; v.y = pts[order[k]].y; v.z = pts[order[k]].z;
            v.u = uv[order[k]][0]; v.v = uv[order[k]][1];
            v.rgba[0] = v.rgba[1] = v.rgba[2] = 255;
            v.rgba[3] = 230;
            quadBatch.push_back(v);
        }
    };
    float x0 = p000.x, y0 = p000.y, z0 = p000.z, x1 = p111.x, y1 = p111.y, z1 = p111.z;
    face({x1, y0, z1}, {x1, y0, z0}, {x1, y1, z0}, {x1, y1, z1});
    face({x0, y0, z0}, {x0, y0, z1}, {x0, y1, z1}, {x0, y1, z0});
    face({x0, y1, z1}, {x1, y1, z1}, {x1, y1, z0}, {x0, y1, z0});
    face({x0, y0, z0}, {x1, y0, z0}, {x1, y0, z1}, {x0, y0, z1});
    face({x0, y0, z1}, {x1, y0, z1}, {x1, y1, z1}, {x0, y1, z1});
    face({x1, y0, z0}, {x0, y0, z0}, {x0, y1, z0}, {x1, y1, z0});

    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glEnable(GL_POLYGON_OFFSET_FILL);
    glPolygonOffset(-2.0f, -2.0f);
    flushQuads(texAtlas);
    glDisable(GL_POLYGON_OFFSET_FILL);
    glDisable(GL_BLEND);
}

void Renderer::drawParticles(const Particles& ps, const SkyColors& sc) {
    if (ps.list.empty()) return;
    auto curve = [](float x) { return x / (4.0f - 3.0f * x); };
    for (const Particle& p : ps.list) {
        float s = curve(p.sky / 15.0f) * sc.daylight;
        float b = curve(p.blk / 15.0f);
        float lr = std::max(s, b * 1.15f) + 0.035f;
        float lg = std::max(s, b * 0.95f) + 0.035f;
        float lb = std::max(s, b * 0.70f) + 0.035f;
        uint8_t cr = (uint8_t)std::min(255.0f, 255.0f * lr);
        uint8_t cg = (uint8_t)std::min(255.0f, 255.0f * lg);
        uint8_t cb = (uint8_t)std::min(255.0f, 255.0f * lb);

        Vec3 r = camRight * p.size, u = camUp * p.size;
        float u0 = p.u / 256.0f, v0 = p.v / 256.0f;
        float u1 = u0 + 4.0f / 256.0f, v1 = v0 + 4.0f / 256.0f;
        Vec3 pts[4] = {p.pos - r - u, p.pos + r - u, p.pos + r + u, p.pos - r + u};
        float uv[4][2] = {{u0, v1}, {u1, v1}, {u1, v0}, {u0, v0}};
        int order[6] = {0, 1, 2, 2, 3, 0};
        for (int k = 0; k < 6; k++) {
            QuadVert v;
            v.x = pts[order[k]].x; v.y = pts[order[k]].y; v.z = pts[order[k]].z;
            v.u = uv[order[k]][0]; v.v = uv[order[k]][1];
            v.rgba[0] = cr; v.rgba[1] = cg; v.rgba[2] = cb; v.rgba[3] = 255;
            quadBatch.push_back(v);
        }
    }
    glDisable(GL_CULL_FACE);
    flushQuads(texAtlas);
    glEnable(GL_CULL_FACE);
}

void Renderer::drawClouds(double time, const SkyColors& sc) {
    glUseProgram(progClouds);
    glUniformMatrix4fv(uK_vp, 1, GL_FALSE, vp.m);
    glUniform2f(uK_center, camPos.x, camPos.z);
    const float extent = 420.0f;
    glUniform1f(uK_extent, extent);
    glUniform1f(uK_y, 140.0f);
    glUniform1f(uK_offset, (float)std::fmod(time * 0.8, 12.0 * 4096.0));
    float b = 0.25f + 0.75f * sc.daylight;
    glUniform3f(uK_color, b, b, b * 1.02f);
    glUniform1f(uK_alpha, 0.55f);
    glUniform2f(uK_cam, camPos.x, camPos.z);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);
    glDisable(GL_CULL_FACE);
    glBindVertexArray(cloudVao);
    glDrawArrays(GL_TRIANGLES, 0, 6);
    glEnable(GL_CULL_FACE);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
}

void Renderer::pushWorldQuad(const QuadVert v[4]) {
    static const int order[6] = {0, 1, 2, 2, 3, 0};
    for (int k = 0; k < 6; k++) quadBatch.push_back(v[order[k]]);
}

void Renderer::flushWorldQuads(GLuint tex) { flushQuads(tex); }

GLuint Renderer::createTexture(const uint8_t* rgba, int w, int h) {
    return makeTexture(rgba, w, h);
}

// ---------------------------------------------------------------- meshes

static void uploadBucket(ChunkMeshGL& m, const MeshData& md) {
    if (md.empty()) {
        if (m.vao) {
            glDeleteVertexArrays(1, &m.vao);
            glDeleteBuffers(1, &m.vbo);
            glDeleteBuffers(1, &m.ebo);
            m = {};
        }
        return;
    }
    if (!m.vao) {
        glGenVertexArrays(1, &m.vao);
        glBindVertexArray(m.vao);
        glGenBuffers(1, &m.vbo);
        glBindBuffer(GL_ARRAY_BUFFER, m.vbo);
        glGenBuffers(1, &m.ebo);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, m.ebo);
        setupChunkAttribs();
    }
    glBindVertexArray(m.vao);
    glBindBuffer(GL_ARRAY_BUFFER, m.vbo);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(md.verts.size() * sizeof(ChunkVert)),
                 md.verts.data(), GL_STATIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, m.ebo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER,
                 (GLsizeiptr)(md.indices.size() * sizeof(uint32_t)), md.indices.data(),
                 GL_STATIC_DRAW);
    m.indexCount = (int)md.indices.size();
}

void Renderer::uploadChunkMesh(Chunk* c, const MeshData& solid, const MeshData& water) {
    uploadBucket(c->meshSolid, solid);
    uploadBucket(c->meshWater, water);
    glBindVertexArray(0);
    c->meshMinY = std::min(solid.empty() ? CHUNK_Y : solid.minY,
                           water.empty() ? CHUNK_Y : water.minY);
    c->meshMaxY = std::max(solid.empty() ? 0 : solid.maxY,
                           water.empty() ? 0 : water.maxY);
    if (c->meshMinY > c->meshMaxY) { c->meshMinY = 0; c->meshMaxY = 1; }
    c->hasMesh = !solid.empty() || !water.empty();
    c->dirty = false;
}

void Renderer::freeChunkMesh(Chunk* c) {
    for (ChunkMeshGL* m : {&c->meshSolid, &c->meshWater}) {
        if (m->vao) {
            glDeleteVertexArrays(1, &m->vao);
            glDeleteBuffers(1, &m->vbo);
            glDeleteBuffers(1, &m->ebo);
            *m = {};
        }
    }
    c->hasMesh = false;
}

// ---------------------------------------------------------------- held item

void Renderer::drawHeldItem(uint8_t blockId, int skyL, int blkL, const SkyColors& sc,
                            float swing, float bobPhase, float bobAmp) {
    if (blockId == B_AIR) return;
    const BlockDef& def = blockDef(blockId);

    MeshData md;
    // build a tiny mesh in chunk-vertex format at origin
    auto pushQuadHI = [&](const float pos[4][3], int tile, float shade,
                          const uint8_t tint[3]) {
        uint32_t base = (uint32_t)md.verts.size();
        const int UV[4][2] = {{0, 1}, {1, 1}, {1, 0}, {0, 0}};
        for (int k = 0; k < 4; k++) {
            ChunkVert v{};
            v.x = (int16_t)(pos[k][0] * 16);
            v.y = (int16_t)(pos[k][1] * 16);
            v.z = (int16_t)(pos[k][2] * 16);
            v.u = (uint16_t)((tile % ATLAS_TILES) * TILE_PX + UV[k][0] * TILE_PX);
            v.v = (uint16_t)((tile / ATLAS_TILES) * TILE_PX + UV[k][1] * TILE_PX);
            v.sky = (uint8_t)skyL;
            v.blk = (uint8_t)blkL;
            v.ao = 3;
            v.r = (uint8_t)(tint[0] * shade);
            v.g = (uint8_t)(tint[1] * shade);
            v.b = (uint8_t)(tint[2] * shade);
            v.a = 255;
            md.verts.push_back(v);
        }
        const uint32_t I[6] = {0, 1, 2, 2, 3, 0};
        for (int k = 0; k < 6; k++) md.indices.push_back(base + I[k]);
    };

    uint8_t tintTop[3] = {255, 255, 255}, tintAll[3] = {255, 255, 255};
    if (def.tint == TINT_GRASS) biomeGrassColor(BIOME_PLAINS, tintTop);
    if (def.tint == TINT_FOLIAGE) biomeFoliageColor(BIOME_PLAINS, tintAll);
    if (def.tint == TINT_BIRCH) { tintAll[0] = 128; tintAll[1] = 167; tintAll[2] = 85; }
    if (def.tint == TINT_SPRUCE) { tintAll[0] = 97; tintAll[1] = 153; tintAll[2] = 119; }

    if (def.geom == GEOM_CROSS || def.geom == GEOM_TORCH) {
        const uint8_t* tint = def.tint == TINT_GRASS ? tintTop : tintAll;
        float q1[4][3] = {{0, 0, 0.5f}, {1, 0, 0.5f}, {1, 1, 0.5f}, {0, 1, 0.5f}};
        pushQuadHI(q1, def.tiles[0], 1.0f, tint);
    } else {
        const uint8_t* sideTint = blockIsLeaves(blockId) ? tintAll : tintAll;
        const uint8_t white[3] = {255, 255, 255};
        const uint8_t* topT = def.tint == TINT_GRASS ? tintTop
                              : blockIsLeaves(blockId) ? tintAll : white;
        const uint8_t* sdT = blockIsLeaves(blockId) ? sideTint : white;
        float fpx[4][3] = {{1, 0, 1}, {1, 0, 0}, {1, 1, 0}, {1, 1, 1}};
        pushQuadHI(fpx, def.tiles[0], 0.6f, sdT);
        float fnz[4][3] = {{1, 0, 0}, {0, 0, 0}, {0, 1, 0}, {1, 1, 0}};
        pushQuadHI(fnz, def.tiles[5], 0.8f, sdT);
        float fpy[4][3] = {{0, 1, 1}, {1, 1, 1}, {1, 1, 0}, {0, 1, 0}};
        pushQuadHI(fpy, def.tiles[2], 1.0f, topT);
        float fpz[4][3] = {{0, 0, 1}, {1, 0, 1}, {1, 1, 1}, {0, 1, 1}};
        pushQuadHI(fpz, def.tiles[4], 0.8f, sdT);
        float fnx[4][3] = {{0, 0, 0}, {0, 0, 1}, {0, 1, 1}, {0, 1, 0}};
        pushQuadHI(fnx, def.tiles[1], 0.6f, sdT);
    }

    // transform: bottom-right of the screen, swinging on use
    float sw = std::sin(swing * 3.14159f);
    float swR = std::sin(std::pow(swing, 0.8f) * 3.14159f);
    Mat4 model = Mat4::translate({0.62f + std::sin(bobPhase) * 0.010f * bobAmp,
                                  -0.62f - std::fabs(std::cos(bobPhase)) * 0.015f * bobAmp -
                                      sw * 0.28f,
                                  -0.90f}) *
                 Mat4::rotY(0.78f - swR * 0.6f) * Mat4::rotZ(-swR * 0.35f) *
                 Mat4::rotX(-swR * 0.5f) *
                 Mat4::scale({0.42f, 0.42f, 0.42f}) *
                 Mat4::translate({-0.5f, -0.5f, -0.5f});
    Mat4 mvp = Mat4::perspective(70.0f * 3.14159265f / 180.0f, aspect, 0.05f, 10.0f) * model;

    glClear(GL_DEPTH_BUFFER_BIT);
    glUseProgram(progChunk);
    glUniformMatrix4fv(uC_vp, 1, GL_FALSE, mvp.m);
    glUniform3f(uC_origin, 0, 0, 0);
    glUniform3f(uC_cam, 0, 0, 0);
    glUniform1f(uC_daylight, sc.daylight);
    glUniform2f(uC_fogRange, 100.0f, 200.0f);
    glUniform1f(uC_alphaCut, 0.5f);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, texAtlas);
    glDisable(GL_CULL_FACE);
    glBindVertexArray(heldVao);
    glBindBuffer(GL_ARRAY_BUFFER, heldVbo);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(md.verts.size() * sizeof(ChunkVert)),
                 md.verts.data(), GL_STREAM_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, heldEbo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER,
                 (GLsizeiptr)(md.indices.size() * sizeof(uint32_t)), md.indices.data(),
                 GL_STREAM_DRAW);
    glDrawElements(GL_TRIANGLES, (GLsizei)md.indices.size(), GL_UNSIGNED_INT, nullptr);
    glEnable(GL_CULL_FACE);
    glBindVertexArray(0);
    // restore world camera for any later world-space draws
    glUniformMatrix4fv(uC_vp, 1, GL_FALSE, vp.m);
}

// ---------------------------------------------------------------- UI

void Renderer::uiBegin() {
    glDisable(GL_DEPTH_TEST);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    uiBatch.clear();
    uiBatchTex = 0;
    uiBatchUseTex = false;
}

void Renderer::uiFlush() {
    if (uiBatch.empty()) return;
    glUseProgram(progUI);
    glUniform2f(uU_screen, (float)fbw, (float)fbh);
    glUniform1i(uU_tex, 0);
    glUniform1i(uU_useTex, uiBatchUseTex ? 1 : 0);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, uiBatchUseTex ? uiBatchTex : texWhite);
    glBindVertexArray(uiVao);
    glBindBuffer(GL_ARRAY_BUFFER, uiVbo);
    glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(uiBatch.size() * sizeof(UIVert)),
                 uiBatch.data(), GL_STREAM_DRAW);
    glDrawArrays(GL_TRIANGLES, 0, (GLsizei)uiBatch.size());
    uiBatch.clear();
}

void Renderer::pushUI(GLuint tex, bool useTex, const float xy[4][2],
                      const float uv[4][2], uint32_t rgba) {
    if (!uiBatch.empty() && (useTex != uiBatchUseTex || (useTex && tex != uiBatchTex)))
        uiFlush();
    uiBatchTex = tex;
    uiBatchUseTex = useTex;
    uint8_t r = (uint8_t)((rgba >> 24) & 0xFF), g = (uint8_t)((rgba >> 16) & 0xFF);
    uint8_t b = (uint8_t)((rgba >> 8) & 0xFF), a = (uint8_t)(rgba & 0xFF);
    int order[6] = {0, 1, 2, 2, 3, 0};
    for (int k = 0; k < 6; k++) {
        UIVert v;
        v.x = xy[order[k]][0];
        v.y = xy[order[k]][1];
        v.u = uv[order[k]][0];
        v.v = uv[order[k]][1];
        v.rgba[0] = r; v.rgba[1] = g; v.rgba[2] = b; v.rgba[3] = a;
        uiBatch.push_back(v);
    }
}

void Renderer::uiRect(float x, float y, float w, float h, uint32_t rgba) {
    float xy[4][2] = {{x, y + h}, {x + w, y + h}, {x + w, y}, {x, y}};
    float uv[4][2] = {{0, 1}, {1, 1}, {1, 0}, {0, 0}};
    pushUI(0, false, xy, uv, rgba);
}

void Renderer::uiRectUV(GLuint tex, int texW, int texH, float x, float y, float w,
                        float h, float u0, float v0, float u1, float v1,
                        uint32_t rgba) {
    float xy[4][2] = {{x, y + h}, {x + w, y + h}, {x + w, y}, {x, y}};
    float uv[4][2] = {{u0 / texW, v1 / texH},
                      {u1 / texW, v1 / texH},
                      {u1 / texW, v0 / texH},
                      {u0 / texW, v0 / texH}};
    pushUI(tex, true, xy, uv, rgba);
}

void Renderer::uiQuad4(GLuint tex, int texW, int texH, const float xy[4][2],
                       const float uv[4][2], uint32_t rgba) {
    float nuv[4][2];
    for (int k = 0; k < 4; k++) {
        nuv[k][0] = uv[k][0] / texW;
        nuv[k][1] = uv[k][1] / texH;
    }
    pushUI(tex, true, xy, nuv, rgba);
}

void Renderer::uiText(float x, float y, float scale, const std::string& s,
                      uint32_t rgba, bool shadow) {
    if (shadow) {
        uint32_t dark = (rgba & 0xFF) | 0x3F3F3F00u;
        float off = scale;
        float cx = x + off, cy = y + off;
        for (char ch : s) {
            int px, py;
            if (fontGlyphUV(ch, px, py))
                uiRectUV(texFont, FONT_TEX_W, FONT_TEX_H, cx, cy, FONT_GLYPH_W * scale,
                         FONT_GLYPH_H * scale, (float)px, (float)py,
                         (float)(px + FONT_GLYPH_W), (float)(py + FONT_GLYPH_H), dark);
            cx += FONT_ADVANCE * scale;
        }
    }
    float cx = x;
    for (char ch : s) {
        int px, py;
        if (fontGlyphUV(ch, px, py))
            uiRectUV(texFont, FONT_TEX_W, FONT_TEX_H, cx, y, FONT_GLYPH_W * scale,
                     FONT_GLYPH_H * scale, (float)px, (float)py,
                     (float)(px + FONT_GLYPH_W), (float)(py + FONT_GLYPH_H), rgba);
        cx += FONT_ADVANCE * scale;
    }
}

float Renderer::uiTextWidth(float scale, const std::string& s) const {
    return (float)s.size() * FONT_ADVANCE * scale;
}

void Renderer::uiCrosshair() {
    uiFlush();
    glBlendFunc(GL_ONE_MINUS_DST_COLOR, GL_ZERO);  // invert, Minecraft-style
    float cx = fbw * 0.5f, cy = fbh * 0.5f;
    float t = std::max(1.0f, fbh / 360.0f), L = 9.0f * t;
    uiRect(cx - L, cy - t, 2 * L, 2 * t, 0xFFFFFFFFu);
    uiRect(cx - t, cy - L, 2 * t, L - t, 0xFFFFFFFFu);
    uiRect(cx - t, cy + t, 2 * t, L - t, 0xFFFFFFFFu);
    uiFlush();
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
}

bool Renderer::screenshotPNG(const std::string& path) {
    std::vector<uint8_t> pix((size_t)fbw * fbh * 3);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, fbw, fbh, GL_RGB, GL_UNSIGNED_BYTE, pix.data());
    std::vector<uint8_t> flip((size_t)fbw * fbh * 3);
    for (int y = 0; y < fbh; y++)
        std::memcpy(flip.data() + (size_t)y * fbw * 3,
                    pix.data() + (size_t)(fbh - 1 - y) * fbw * 3, (size_t)fbw * 3);
    return writePNG(path, fbw, fbh, flip.data());
}
