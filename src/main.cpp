// Entry point: window & input, chunk generation worker pool, the chunk
// streaming pipeline (generate -> light -> mesh), gameplay (breaking,
// placing, picking), day/night cycle and the render loop.
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include "glcore.h"
#include "light.h"
#include "mesher.h"
#include "net.h"
#include "netclient.h"
#include "particles.h"
#include "player.h"
#include "playermodel.h"
#include "raycast.h"
#include "renderer.h"
#include "server.h"
#include "ui.h"
#include "world.h"
#include "worldgen.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <mutex>
#include <thread>
#include <unordered_set>
#include <vector>

// ------------------------------------------------------------ game state

namespace {

constexpr int MAX_VIEW = 16;

struct Game {
    GLFWwindow* win = nullptr;
    Renderer renderer;
    World world;
    WorldGen* gen = nullptr;
    Player player;
    Particles particles;
    GameUI ui;

    int viewDist = 10;
    bool creative = true;
    bool paused = false;
    bool bobbing = true;
    bool showHud = true;

    // networking
    Server* server = nullptr;   // when hosting
    NetClient net;              // when joined as a client
    PlayerModels models;
    bool networked = false;
    bool isAuthority = true;    // single player or hosting
    std::string playerName = "PLAYER";
    std::vector<std::array<long, 5>> testEdits;  // --edit F,X,Y,Z,ID (testing)

    float timeOfDay = 0.03f;  // 0 = sunrise, .25 noon, .5 sunset, .75 midnight
    float dayLength = 1200.0f;

    // input
    bool mouseCaptured = false;
    double lastMX = 0, lastMY = 0;
    bool haveLastMouse = false;
    bool lmb = false, rmb = false;
    double nextBreak = 0, nextPlace = 0;
    double lastSpacePress = -10;
    float breakProgress = 0;
    int breakX = 0, breakY = 0, breakZ = 0;
    bool breakingValid = false;
    float swing = 1.0f;  // >=1 idle
    float fovCur = 70.0f;
    float bobAmp = 0;

    // worker pool
    std::vector<std::thread> workers;
    std::deque<std::pair<int, int>> jobs;
    std::mutex jobsM;
    std::condition_variable jobsCV;
    std::vector<Chunk*> results;
    std::mutex resultsM;
    std::atomic<bool> quitWorkers{false};
    std::unordered_set<uint64_t> requested;

    std::vector<std::pair<int, int>> spiral;  // offsets sorted by distance

    // headless/screenshot mode
    long frames = -1;
    std::string shotPath;

    // window restore for fullscreen toggle
    int winX = 60, winY = 60, winW = 1280, winH = 720;
    bool fullscreen = false;

    int fpsFrames = 0;
    float fpsValue = 0;
};

Game G;

// ------------------------------------------------------------ workers

void workerMain() {
    for (;;) {
        std::pair<int, int> job;
        {
            std::unique_lock<std::mutex> lk(G.jobsM);
            G.jobsCV.wait(lk, [] { return G.quitWorkers || !G.jobs.empty(); });
            if (G.quitWorkers) return;
            job = G.jobs.front();
            G.jobs.pop_front();
        }
        Chunk* c = new Chunk();
        c->cx = job.first;
        c->cz = job.second;
        G.gen->generate(c);
        std::lock_guard<std::mutex> lk(G.resultsM);
        G.results.push_back(c);
    }
}

void startWorkers() {
    int n = std::max(1u, std::thread::hardware_concurrency() / 2);
    n = std::min(n, 8);
    for (int i = 0; i < n; i++) G.workers.emplace_back(workerMain);
}

void stopWorkers() {
    G.quitWorkers = true;
    G.jobsCV.notify_all();
    for (auto& t : G.workers) t.join();
    std::lock_guard<std::mutex> lk(G.resultsM);
    for (Chunk* c : G.results) delete c;
    G.results.clear();
}

// ------------------------------------------------------------ streaming

bool neighborsPresent(int cx, int cz) {
    for (int dz = -1; dz <= 1; dz++)
        for (int dx = -1; dx <= 1; dx++)
            if (!G.world.chunk(cx + dx, cz + dz)) return false;
    return true;
}

bool neighborsLit(int cx, int cz) {
    for (int dz = -1; dz <= 1; dz++)
        for (int dx = -1; dx <= 1; dx++) {
            Chunk* n = G.world.chunk(cx + dx, cz + dz);
            if (!n || n->state < CS_LIT) return false;
        }
    return true;
}

void streamChunks(int pcx, int pcz) {
    int genR = G.viewDist + 2;
    // chunk demand: the local player plus (when hosting) each remote player
    struct Demand { int cx, cz, r; };
    std::vector<Demand> demands = {{pcx, pcz, genR}};
    if (G.server)
        for (auto& c : G.server->remoteChunkCenters())
            demands.push_back({c.first, c.second, REMOTE_SIM_RADIUS + 1});

    // request generation, nearest first
    {
        std::lock_guard<std::mutex> lk(G.jobsM);
        size_t cap = G.workers.size() * 6;
        for (auto& d : demands)
            for (auto& off : G.spiral) {
                if (G.jobs.size() >= cap) break;
                if (std::max(std::abs(off.first), std::abs(off.second)) > d.r) break;
                int cx = d.cx + off.first, cz = d.cz + off.second;
                uint64_t key = chunkKey(cx, cz);
                if (G.requested.count(key)) continue;
                G.requested.insert(key);
                G.jobs.push_back({cx, cz});
            }
    }
    G.jobsCV.notify_all();

    // integrate finished generation (+ any block edits that arrived early)
    {
        std::lock_guard<std::mutex> lk(G.resultsM);
        for (Chunk* c : G.results) {
            uint64_t key = chunkKey(c->cx, c->cz);
            if (G.world.chunks.count(key)) {
                delete c;  // duplicate (shouldn't happen, but be safe)
                continue;
            }
            G.world.chunks[key] = c;
            G.world.applyPendingTo(c);
        }
        G.results.clear();
    }

    // lighting pass (time-boxed)
    double t0 = glfwGetTime();
    for (auto& d : demands)
        for (auto& off : G.spiral) {
            if (std::max(std::abs(off.first), std::abs(off.second)) > d.r - 1) break;
            if (glfwGetTime() - t0 > 0.005) break;
            int cx = d.cx + off.first, cz = d.cz + off.second;
            Chunk* c = G.world.chunk(cx, cz);
            if (!c || c->state != CS_GENERATED) continue;
            if (!neighborsPresent(cx, cz)) continue;
            lightInitChunk(G.world, c);
        }

    // meshing pass (time-boxed)
    t0 = glfwGetTime();
    MeshData solid, water;
    for (auto& off : G.spiral) {
        if (std::max(std::abs(off.first), std::abs(off.second)) > G.viewDist) break;
        if (glfwGetTime() - t0 > 0.006) break;
        int cx = pcx + off.first, cz = pcz + off.second;
        Chunk* c = G.world.chunk(cx, cz);
        if (!c || c->state != CS_LIT || !c->dirty) continue;
        if (!neighborsLit(cx, cz)) continue;
        solid.verts.clear(); solid.indices.clear();
        solid.minY = CHUNK_Y; solid.maxY = 0;
        water.verts.clear(); water.indices.clear();
        water.minY = CHUNK_Y; water.maxY = 0;
        meshChunk(G.world, c, solid, water);
        G.renderer.uploadChunkMesh(c, solid, water);
    }

    // unload chunks no demand center needs, now and then
    static double lastUnload = 0;
    if (glfwGetTime() - lastUnload > 2.0) {
        lastUnload = glfwGetTime();
        std::vector<uint64_t> dead;
        for (auto& kv : G.world.chunks) {
            Chunk* c = kv.second;
            bool keep = false;
            for (auto& d : demands)
                if (std::max(std::abs(c->cx - d.cx), std::abs(c->cz - d.cz)) <= d.r + 2)
                    keep = true;
            if (!keep) dead.push_back(kv.first);
        }
        for (uint64_t key : dead) {
            Chunk* c = G.world.chunks[key];
            G.renderer.freeChunkMesh(c);
            G.world.chunks.erase(key);
            G.requested.erase(key);
            delete c;
        }
    }
}

// ------------------------------------------------------------ gameplay

void doBreak(const RayHit& hit) {
    uint8_t id = G.world.block(hit.x, hit.y, hit.z);
    if (id == B_AIR) return;
    if (blockDef(id).breakTime < 0 && !G.creative) return;
    G.particles.spawnBlockBreak(G.world, hit.x, hit.y, hit.z, id);
    // predicted locally; when joined, the server re-broadcasts authoritatively
    if (G.world.setBlock(hit.x, hit.y, hit.z, B_AIR) && !G.isAuthority)
        G.net.sendSetBlock(hit.x, hit.y, hit.z, B_AIR);
    G.swing = 0;
}

void doPlace(const RayHit& hit) {
    uint8_t cur = G.world.block(hit.x, hit.y, hit.z);
    int px = hit.x, py = hit.y, pz = hit.z;
    if (!blockDef(cur).replaceable) {
        static const int D[6][3] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0},
                                    {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
        px += D[hit.face][0];
        py += D[hit.face][1];
        pz += D[hit.face][2];
    }
    if (py < 0 || py >= CHUNK_Y) return;
    uint8_t target = G.world.block(px, py, pz);
    if (!blockDef(target).replaceable) return;

    uint8_t id = G.ui.hotbar[G.ui.sel];
    if (id == B_AIR) return;
    const BlockDef& def = blockDef(id);

    // no plants/torches inside liquid
    if (blockIsLiquid(target) && (def.geom == GEOM_CROSS || def.geom == GEOM_TORCH))
        return;
    // support requirements
    uint8_t below = G.world.block(px, py - 1, pz);
    switch (def.support) {
        case SUP_SOIL:
            if (below != B_GRASS && below != B_DIRT && below != B_SNOWY_GRASS) return;
            break;
        case SUP_SAND:
            if (below != B_SAND) return;
            break;
        case SUP_SAND_CACTUS:
            if (below != B_SAND && below != B_CACTUS) return;
            break;
        case SUP_SOLID_TOP:
            if (!blockSolid(below) || !blockOpaque(below)) return;
            break;
        default: break;
    }
    if (def.solid && playerIntersectsBlock(G.player, px, py, pz)) return;

    if (G.world.setBlock(px, py, pz, id) && !G.isAuthority)
        G.net.sendSetBlock(px, py, pz, id);
    G.swing = 0;
}

void updateInteraction(double now, float dt) {
    Vec3 eye = G.player.eyePos();
    RayHit hit = raycastBlocks(G.world, eye, G.player.lookDir(), Player::REACH, false);

    if (!hit.hit) {
        G.breakProgress = 0;
        G.breakingValid = false;
    }

    if (G.lmb && hit.hit) {
        if (G.creative) {
            G.breakProgress = 0;
            if (now >= G.nextBreak) {
                doBreak(hit);
                G.nextBreak = now + 0.25;
            }
        } else {
            if (!G.breakingValid || hit.x != G.breakX || hit.y != G.breakY ||
                hit.z != G.breakZ) {
                G.breakProgress = 0;
                G.breakX = hit.x; G.breakY = hit.y; G.breakZ = hit.z;
                G.breakingValid = true;
            }
            float bt = blockDef(G.world.block(hit.x, hit.y, hit.z)).breakTime;
            if (bt < 0) {
                G.breakProgress = 0;  // unbreakable
            } else {
                G.breakProgress += dt / std::max(0.05f, bt);
                if (G.swing >= 1.0f) G.swing = 0.6f;  // keep arm moving
                if (G.breakProgress >= 1.0f) {
                    doBreak(hit);
                    G.breakProgress = 0;
                    G.breakingValid = false;
                }
            }
        }
    } else if (!G.lmb) {
        G.breakProgress = 0;
        G.breakingValid = false;
    }

    if (G.rmb && hit.hit && now >= G.nextPlace) {
        doPlace(hit);
        G.nextPlace = now + 0.25;
    }
}

// ------------------------------------------------------------ input

void applyCursorMode() {
    bool capture = !G.paused && !G.ui.pickerOpen;
    if (capture == G.mouseCaptured) return;
    G.mouseCaptured = capture;
    glfwSetInputMode(G.win, GLFW_CURSOR,
                     capture ? GLFW_CURSOR_DISABLED : GLFW_CURSOR_NORMAL);
    G.haveLastMouse = false;
}

void keyCallback(GLFWwindow* w, int key, int scancode, int action, int mods) {
    if (action != GLFW_PRESS) return;
    switch (key) {
        case GLFW_KEY_ESCAPE:
            if (G.ui.pickerOpen) G.ui.pickerOpen = false;
            else G.paused = !G.paused;
            applyCursorMode();
            break;
        case GLFW_KEY_E:
            if (!G.paused) {
                G.ui.pickerOpen = !G.ui.pickerOpen;
                applyCursorMode();
            }
            break;
        case GLFW_KEY_F3: G.ui.debugOpen = !G.ui.debugOpen; break;
        case GLFW_KEY_F1: G.showHud = !G.showHud; break;
        case GLFW_KEY_G:
            G.creative = !G.creative;
            if (!G.creative) G.player.flying = false;
            break;
        case GLFW_KEY_V: G.bobbing = !G.bobbing; break;
        case GLFW_KEY_F11: {
            GLFWmonitor* mon = glfwGetPrimaryMonitor();
            if (!G.fullscreen) {
                glfwGetWindowPos(w, &G.winX, &G.winY);
                glfwGetWindowSize(w, &G.winW, &G.winH);
                const GLFWvidmode* vm = glfwGetVideoMode(mon);
                glfwSetWindowMonitor(w, mon, 0, 0, vm->width, vm->height, vm->refreshRate);
            } else {
                glfwSetWindowMonitor(w, nullptr, G.winX, G.winY, G.winW, G.winH, 0);
            }
            G.fullscreen = !G.fullscreen;
            break;
        }
        case GLFW_KEY_MINUS: G.viewDist = std::max(4, G.viewDist - 1); break;
        case GLFW_KEY_EQUAL: G.viewDist = std::min(MAX_VIEW, G.viewDist + 1); break;
        case GLFW_KEY_P: {
            char name[64];
            std::snprintf(name, sizeof(name), "mc_%.0f.png", glfwGetTime() * 1000);
            G.renderer.screenshotPNG(name);
            std::printf("screenshot: %s\n", name);
            break;
        }
        case GLFW_KEY_SPACE: {
            if (G.paused || G.ui.pickerOpen) break;
            double now = glfwGetTime();
            if (G.creative && now - G.lastSpacePress < 0.30) {
                G.player.flying = !G.player.flying;
                G.player.vel.y = 0;
            }
            G.lastSpacePress = now;
            break;
        }
        default:
            if (key >= GLFW_KEY_1 && key <= GLFW_KEY_9) G.ui.sel = key - GLFW_KEY_1;
            break;
    }
}

void mouseButtonCallback(GLFWwindow* w, int button, int action, int mods) {
    if (G.ui.pickerOpen) {
        if (button == GLFW_MOUSE_BUTTON_LEFT && action == GLFW_PRESS) {
            double mx, my;
            glfwGetCursorPos(w, &mx, &my);
            G.ui.pickerClick(G.renderer, mx, my);
        }
        return;
    }
    if (G.paused) {
        if (action == GLFW_PRESS) {
            G.paused = false;
            applyCursorMode();
        }
        return;
    }
    if (button == GLFW_MOUSE_BUTTON_LEFT) {
        G.lmb = action == GLFW_PRESS;
        if (G.lmb) { G.nextBreak = 0; G.swing = 0; }
    } else if (button == GLFW_MOUSE_BUTTON_RIGHT) {
        G.rmb = action == GLFW_PRESS;
        if (G.rmb) G.nextPlace = 0;
    } else if (button == GLFW_MOUSE_BUTTON_MIDDLE && action == GLFW_PRESS) {
        RayHit hit = raycastBlocks(G.world, G.player.eyePos(), G.player.lookDir(),
                                   Player::REACH, false);
        if (hit.hit) {
            uint8_t id = G.world.block(hit.x, hit.y, hit.z);
            if (id != B_AIR) G.ui.hotbar[G.ui.sel] = id;
        }
    }
}

void cursorPosCallback(GLFWwindow* w, double x, double y) {
    if (!G.mouseCaptured) return;
    if (!G.haveLastMouse) {
        G.lastMX = x; G.lastMY = y;
        G.haveLastMouse = true;
        return;
    }
    const float sens = 0.0022f;
    G.player.yaw += (float)(x - G.lastMX) * sens;
    G.player.pitch -= (float)(y - G.lastMY) * sens;
    G.player.pitch = clampf(G.player.pitch, -1.553f, 1.553f);
    const float TAU = 6.2831853f;
    if (G.player.yaw > TAU) G.player.yaw -= TAU;
    if (G.player.yaw < 0) G.player.yaw += TAU;
    G.lastMX = x; G.lastMY = y;
}

void scrollCallback(GLFWwindow* w, double dx, double dy) {
    int d = dy > 0 ? -1 : (dy < 0 ? 1 : 0);
    G.ui.sel = (G.ui.sel + d + 9) % 9;
}

void fbSizeCallback(GLFWwindow* w, int width, int height) {
    G.renderer.resize(width, height);
}

// ------------------------------------------------------------ debug text

const char* facingName(float yaw) {
    int idx = (int)std::lround(yaw / 1.5707963f) & 3;
    static const char* names[4] = {"NORTH (-Z)", "EAST (+X)", "SOUTH (+Z)", "WEST (-X)"};
    return names[idx];
}

std::vector<std::string> buildDebugLines(const RenderStats& rs, const RayHit& hit) {
    char buf[160];
    std::vector<std::string> L;
    L.push_back("MINECRAFT-ISH 1.0 (PURE C++ / OPENGL 3.3)");
    std::snprintf(buf, sizeof(buf), "FPS: %.0f", G.fpsValue);
    L.push_back(buf);
    Vec3 p = G.player.pos;
    std::snprintf(buf, sizeof(buf), "XYZ: %.3f / %.3f / %.3f", p.x, p.y, p.z);
    L.push_back(buf);
    int bx = (int)std::floor(p.x), by = (int)std::floor(p.y), bz = (int)std::floor(p.z);
    std::snprintf(buf, sizeof(buf), "BLOCK: %d %d %d  CHUNK: %d %d", bx, by, bz,
                  floorDiv(bx, 16), floorDiv(bz, 16));
    L.push_back(buf);
    std::snprintf(buf, sizeof(buf), "FACING: %s  (YAW %.1f PITCH %.1f)",
                  facingName(G.player.yaw), G.player.yaw * 57.2958f,
                  G.player.pitch * 57.2958f);
    L.push_back(buf);
    std::snprintf(buf, sizeof(buf), "BIOME: %s", biomeName(G.world.biomeAt(bx, bz)));
    L.push_back(buf);
    Vec3 e = G.player.eyePos();
    int ex = (int)std::floor(e.x), ey = (int)std::floor(e.y), ez = (int)std::floor(e.z);
    std::snprintf(buf, sizeof(buf), "LIGHT: SKY %d  BLOCK %d",
                  G.world.skyLight(ex, ey, ez), G.world.blockLight(ex, ey, ez));
    L.push_back(buf);
    float hours = std::fmod(G.timeOfDay * 24.0f + 6.0f, 24.0f);
    std::snprintf(buf, sizeof(buf), "TIME: %02d:%02d", (int)hours,
                  (int)(std::fmod(hours, 1.0f) * 60));
    L.push_back(buf);
    std::snprintf(buf, sizeof(buf), "CHUNKS: %d LOADED  %d DRAWN  %lldK TRIS",
                  (int)G.world.chunks.size(), rs.chunksDrawn, rs.verts / 3000);
    L.push_back(buf);
    std::snprintf(buf, sizeof(buf), "SEED: %u  VIEW: %d  PARTICLES: %d", G.world.seed,
                  G.viewDist, (int)G.particles.list.size());
    L.push_back(buf);
    std::snprintf(buf, sizeof(buf), "MODE: %s%s%s", G.creative ? "CREATIVE" : "SURVIVAL",
                  G.player.flying ? " / FLYING" : "",
                  G.player.inWater ? " / SWIMMING" : "");
    L.push_back(buf);
    if (G.networked) {
        if (G.server)
            std::snprintf(buf, sizeof(buf), "NET: HOSTING, %d CONNECTED",
                          G.server->playerCount());
        else
            std::snprintf(buf, sizeof(buf), "NET: ONLINE AS %s (ID %d), %d OTHERS",
                          G.playerName.c_str(), G.net.myId,
                          (int)G.net.remoteViews().size());
        L.push_back(buf);
    }
    if (hit.hit) {
        std::snprintf(buf, sizeof(buf), "TARGET: %s (%d %d %d)",
                      blockDef(G.world.block(hit.x, hit.y, hit.z)).name, hit.x, hit.y,
                      hit.z);
        L.push_back(buf);
    }
    return L;
}

}  // namespace

// ------------------------------------------------------------ main

int main(int argc, char** argv) {
    uint32_t seed = 1337;
    int winW = 1280, winH = 720;
    bool startFullscreen = false;
    bool spawnOverride = false;
    bool hostMode = false, serveMode = false;
    uint16_t netPort = NET_DEFAULT_PORT;
    std::string connectAddr;
    if (const char* user = std::getenv("USER")) G.playerName = user;

    for (int i = 1; i < argc; i++) {
        auto arg = [&](const char* s) { return std::strcmp(argv[i], s) == 0; };
        if (arg("--seed") && i + 1 < argc) seed = (uint32_t)std::strtoul(argv[++i], nullptr, 10);
        else if (arg("--view") && i + 1 < argc) G.viewDist = std::clamp(std::atoi(argv[++i]), 4, MAX_VIEW);
        else if (arg("--w") && i + 1 < argc) winW = std::atoi(argv[++i]);
        else if (arg("--h") && i + 1 < argc) winH = std::atoi(argv[++i]);
        else if (arg("--frames") && i + 1 < argc) G.frames = std::atol(argv[++i]);
        else if (arg("--shot") && i + 1 < argc) G.shotPath = argv[++i];
        else if (arg("--time") && i + 1 < argc) G.timeOfDay = (float)std::atof(argv[++i]);
        else if (arg("--daylen") && i + 1 < argc) G.dayLength = (float)std::atof(argv[++i]);
        else if (arg("--pos") && i + 3 < argc) {
            G.player.pos.x = (float)std::atof(argv[++i]);
            G.player.pos.y = (float)std::atof(argv[++i]);
            G.player.pos.z = (float)std::atof(argv[++i]);
            spawnOverride = true;
        } else if (arg("--look") && i + 2 < argc) {
            G.player.yaw = (float)std::atof(argv[++i]) * 0.0174533f;
            G.player.pitch = (float)std::atof(argv[++i]) * 0.0174533f;
        }
        else if (arg("--fly")) G.player.flying = true;
        else if (arg("--survival")) G.creative = false;
        else if (arg("--fullscreen")) startFullscreen = true;
        else if (arg("--host")) {
            hostMode = true;
            if (i + 1 < argc && std::atoi(argv[i + 1]) > 0)
                netPort = (uint16_t)std::atoi(argv[++i]);
        } else if (arg("--serve")) {
            serveMode = true;
            if (i + 1 < argc && std::atoi(argv[i + 1]) > 0)
                netPort = (uint16_t)std::atoi(argv[++i]);
        } else if (arg("--connect") && i + 1 < argc) {
            connectAddr = argv[++i];
        } else if (arg("--name") && i + 1 < argc) {
            G.playerName = argv[++i];
        } else if (arg("--edit") && i + 1 < argc) {
            // hidden test hook: --edit FRAME,X,Y,Z,BLOCKID
            long f, x, y, z, id;
            if (std::sscanf(argv[++i], "%ld,%ld,%ld,%ld,%ld", &f, &x, &y, &z, &id) == 5)
                G.testEdits.push_back({f, x, y, z, id});
        }
        else if (arg("--help")) {
            std::printf(
                "mc -- a Minecraft clone in pure C++/OpenGL\n"
                "  --seed N       world seed (default 1337)\n"
                "  --view N       view distance in chunks, 4..16 (default 10)\n"
                "  --w/--h N      window size\n"
                "  --time T       time of day 0..1 (0 sunrise, .25 noon, .5 sunset)\n"
                "  --daylen S     full day length in seconds (default 1200, like MC)\n"
                "  --fly          start flying\n"
                "  --survival     timed block breaking, no flight\n"
                "  --fullscreen   start fullscreen\n"
                "  --frames N     run N frames then exit (hidden window)\n"
                "  --shot F.png   save a screenshot on the last frame\n"
                "multiplayer (TCP, default port 25565):\n"
                "  --host [PORT]      play and host this world\n"
                "  --connect ADDR     join a world (host, host:port, [v6]:port)\n"
                "  --serve [PORT]     dedicated headless server (no window)\n"
                "  --name NAME        player name (default: $USER)\n");
            return 0;
        }
    }
    bool headless = G.frames > 0;

    if (serveMode)
        return dedicatedServerMain(netPort, seed, G.timeOfDay, G.dayLength);

    if (!connectAddr.empty()) {
        std::printf("connecting to %s...\n", connectAddr.c_str());
        std::string err;
        if (!G.net.connectTo(connectAddr, G.playerName, err)) {
            std::fprintf(stderr, "%s\n", err.c_str());
            return 1;
        }
        // the server's world replaces any local settings
        seed = G.net.seed;
        G.timeOfDay = G.net.timeOfDay;
        G.dayLength = G.net.dayLength;
        G.networked = true;
        G.isAuthority = false;
    }

    if (!glfwInit()) {
        std::fprintf(stderr, "glfwInit failed\n");
        return 1;
    }
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GL_TRUE);
    if (headless) glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);

    GLFWmonitor* mon = startFullscreen ? glfwGetPrimaryMonitor() : nullptr;
    if (mon) {
        const GLFWvidmode* vm = glfwGetVideoMode(mon);
        winW = vm->width;
        winH = vm->height;
        G.fullscreen = true;
    }
    const char* title = hostMode ? "Minecraft-ish (C++/OpenGL) - hosting"
                        : G.networked ? "Minecraft-ish (C++/OpenGL) - online"
                                      : "Minecraft-ish (C++/OpenGL)";
    G.win = glfwCreateWindow(winW, winH, title, mon, nullptr);
    if (!G.win) {
        std::fprintf(stderr, "window creation failed (is a display available?)\n");
        glfwTerminate();
        return 1;
    }
    glfwMakeContextCurrent(G.win);
    glfwSwapInterval(headless ? 0 : 1);
    if (!loadGL(glfwGetProcAddress)) {
        std::fprintf(stderr, "failed to load OpenGL functions\n");
        return 1;
    }
    std::printf("GL: %s | %s\n", (const char*)glGetString(GL_RENDERER),
                (const char*)glGetString(GL_VERSION));

    glfwSetKeyCallback(G.win, keyCallback);
    glfwSetMouseButtonCallback(G.win, mouseButtonCallback);
    glfwSetCursorPosCallback(G.win, cursorPosCallback);
    glfwSetScrollCallback(G.win, scrollCallback);
    glfwSetFramebufferSizeCallback(G.win, fbSizeCallback);
    if (glfwRawMouseMotionSupported())
        glfwSetInputMode(G.win, GLFW_RAW_MOUSE_MOTION, GLFW_TRUE);

    int fbw, fbh;
    glfwGetFramebufferSize(G.win, &fbw, &fbh);
    if (!G.renderer.init(seed)) {
        std::fprintf(stderr, "renderer init failed\n");
        return 1;
    }
    G.renderer.resize(fbw, fbh);

    G.world.seed = seed;
    static WorldGen gen(seed);
    G.gen = &gen;
    G.models.init(G.renderer);

    // spawn above the terrain at the origin
    if (!spawnOverride) {
        int sh = std::max(gen.surfaceHeight(8, 8), SEA_LEVEL);
        G.player.pos = {8.5f, (float)(sh + 2), 8.5f};
    }

    if (G.networked && !G.isAuthority) {
        // joined client: the server simulates sand/grass/support cascades
        G.world.simulateCascades = false;
        if (!spawnOverride) G.player.pos = G.net.spawn;
    }
    if (hostMode) {
        G.server = new Server();
        std::string err;
        if (!G.server->start(netPort, &G.world, &gen, seed, &G.timeOfDay,
                             G.dayLength, G.player.pos, G.playerName, err)) {
            std::fprintf(stderr, "%s\n", err.c_str());
            return 1;
        }
        G.networked = true;  // authority stays with us
    }

    // spiral chunk offsets sorted by distance
    for (int dz = -(MAX_VIEW + 4); dz <= MAX_VIEW + 4; dz++)
        for (int dx = -(MAX_VIEW + 4); dx <= MAX_VIEW + 4; dx++)
            G.spiral.push_back({dx, dz});
    std::sort(G.spiral.begin(), G.spiral.end(), [](auto& a, auto& b) {
        return a.first * a.first + a.second * a.second <
               b.first * b.first + b.second * b.second;
    });

    startWorkers();
    G.mouseCaptured = false;
    applyCursorMode();  // captures the cursor (not paused, no picker)

    double lastTime = glfwGetTime();
    double tickAccum = 0;
    long frameCount = 0;

    while (!glfwWindowShouldClose(G.win)) {
        glfwPollEvents();
        double now = glfwGetTime();
        float dt = headless ? 1.0f / 60.0f : (float)std::min(0.05, now - lastTime);
        lastTime = now;

        bool menuOpen = (G.paused || G.ui.pickerOpen) && !headless;
        // in multiplayer the shared world keeps running while menus are open
        bool simPaused = menuOpen && !G.networked;

        if (!simPaused) {
            G.world.now += dt;
            G.timeOfDay += dt / G.dayLength;
            if (G.isAuthority && !menuOpen &&
                glfwGetKey(G.win, GLFW_KEY_T) == GLFW_PRESS)
                G.timeOfDay += dt * 40.0f / G.dayLength;
            if (G.timeOfDay >= 1.0f) G.timeOfDay -= 1.0f;

            InputState in;
            if (!menuOpen) {
                in.fwd = glfwGetKey(G.win, GLFW_KEY_W) == GLFW_PRESS;
                in.back = glfwGetKey(G.win, GLFW_KEY_S) == GLFW_PRESS;
                in.left = glfwGetKey(G.win, GLFW_KEY_A) == GLFW_PRESS;
                in.right = glfwGetKey(G.win, GLFW_KEY_D) == GLFW_PRESS;
                in.jump = glfwGetKey(G.win, GLFW_KEY_SPACE) == GLFW_PRESS;
                in.sneak = glfwGetKey(G.win, GLFW_KEY_LEFT_SHIFT) == GLFW_PRESS;
                in.sprint = glfwGetKey(G.win, GLFW_KEY_LEFT_CONTROL) == GLFW_PRESS;
            }
            playerUpdate(G.player, G.world, in, dt);

            if (!menuOpen) updateInteraction(now, dt);
            G.particles.update(G.world, dt);

            if (G.isAuthority) {
                tickAccum += dt;
                while (tickAccum >= 0.05) {
                    tickAccum -= 0.05;
                    G.world.runScheduledTicks();
                    G.world.runRandomTicks(floorDiv((int)G.player.pos.x, 16),
                                           floorDiv((int)G.player.pos.z, 16), 4);
                    if (G.server)
                        for (auto& rc : G.server->remoteChunkCenters())
                            G.world.runRandomTicks(rc.first, rc.second, 2);
                }
            }
            G.swing = std::min(1.0f, G.swing + dt / 0.26f);

            // view bobbing
            float hSpeed = std::sqrt(G.player.vel.x * G.player.vel.x +
                                     G.player.vel.z * G.player.vel.z);
            float targetAmp = (G.player.onGround && hSpeed > 0.5f && G.bobbing) ?
                                  std::min(1.0f, hSpeed / 4.3f) : 0.0f;
            G.bobAmp += (targetAmp - G.bobAmp) * std::min(1.0f, 8.0f * dt);
        }

        // ---- networking ----
        uint8_t myFlags = (uint8_t)((G.swing < 0.95f ? PF_SWINGING : 0) |
                                    (G.player.sneaking ? PF_SNEAKING : 0));
        if (G.server) {
            NetPlayerView hostView;
            hostView.id = 0;
            hostView.name = G.playerName;
            hostView.pos = G.player.pos;
            hostView.yaw = G.player.yaw;
            hostView.pitch = G.player.pitch;
            hostView.flags = myFlags;
            G.server->tick(&hostView);
        } else if (G.net.connected) {
            G.net.tick(G.world);
            G.net.sendMove(G.player.pos, G.player.yaw, G.player.pitch, myFlags);
            if (G.net.pendingTime >= 0) {
                if (std::fabs(G.net.pendingTime - G.timeOfDay) > 0.01f)
                    G.timeOfDay = G.net.pendingTime;
                G.net.pendingTime = -1;
            }
        }
        if (G.networked && !G.server && !G.net.connected) {
            // connection lost: keep the world, continue offline
            G.networked = false;
            G.isAuthority = true;
            G.world.simulateCascades = true;
            std::printf("[net] continuing in single-player mode\n");
        }

        // scripted edits for automated testing (--edit)
        for (auto& e : G.testEdits)
            if (e[0] == frameCount &&
                G.world.setBlock((int)e[1], (int)e[2], (int)e[3], (uint8_t)e[4]) &&
                !G.isAuthority)
                G.net.sendSetBlock((int)e[1], (int)e[2], (int)e[3], (uint8_t)e[4]);

        int pcx = floorDiv((int)std::floor(G.player.pos.x), 16);
        int pcz = floorDiv((int)std::floor(G.player.pos.z), 16);
        streamChunks(pcx, pcz);

        // ---- camera ----
        float fovTarget = 70.0f;
        if (G.player.sprinting) fovTarget += 10.0f;
        if (glfwGetKey(G.win, GLFW_KEY_C) == GLFW_PRESS && !menuOpen) fovTarget = 22.0f;
        G.fovCur += (fovTarget - G.fovCur) * std::min(1.0f, 12.0f * dt);

        float bobPhase = G.player.distWalked * 2.0f;
        Vec3 eye = G.player.eyePos();
        if (G.bobAmp > 0.001f) {
            float rx = std::cos(G.player.yaw), rz = std::sin(G.player.yaw);
            eye.x += rx * std::sin(bobPhase) * 0.04f * G.bobAmp;
            eye.z += rz * std::sin(bobPhase) * 0.04f * G.bobAmp;
            eye.y += std::fabs(std::cos(bobPhase)) * 0.06f * G.bobAmp;
        }
        G.renderer.setCamera(eye, G.player.yaw, G.player.pitch, G.fovCur);
        G.renderer.animateLiquids(G.world.now);

        // ---- sky & fog ----
        SkyColors sc = computeSky(G.timeOfDay);
        float fogEnd = G.viewDist * 16.0f * 0.95f;
        float fogStart = fogEnd * 0.6f;
        Vec3 fogColor = sc.fog;
        if (G.player.headInWater) {
            fogColor = Vec3{0.05f, 0.15f, 0.42f} * sc.daylight;
            fogStart = 4.0f;
            fogEnd = 28.0f;
        } else if (G.player.headInLava) {
            fogColor = {0.65f, 0.18f, 0.02f};
            fogStart = 0.3f;
            fogEnd = 2.5f;
        }

        // ---- render ----
        RenderStats rs;
        G.renderer.clear(sc);
        if (!G.player.headInWater && !G.player.headInLava) {
            G.renderer.drawSky(sc, now);
            G.renderer.drawCelestials(sc);
        }
        G.renderer.beginChunkPass(sc, fogStart, fogEnd, fogColor);
        G.renderer.drawChunksOpaque(G.world, pcx, pcz, G.viewDist, rs);

        // remote players
        std::vector<PlayerModels::Tag> nameTags;
        if (G.networked) {
            auto views = G.server ? G.server->remoteViews() : G.net.remoteViews();
            G.models.drawAll(G.renderer, G.world, sc, views, dt, nameTags);
        }

        RayHit hit = raycastBlocks(G.world, G.player.eyePos(), G.player.lookDir(),
                                   Player::REACH, false);
        if (hit.hit && !menuOpen) {
            G.renderer.drawSelectionBox(hit.x, hit.y, hit.z);
            if (G.breakProgress > 0 && G.breakingValid)
                G.renderer.drawBreakOverlay(G.breakX, G.breakY, G.breakZ,
                                            (int)(G.breakProgress * 10));
        }

        G.renderer.drawParticles(G.particles, sc);
        G.renderer.beginChunkPass(sc, fogStart, fogEnd, fogColor);
        G.renderer.drawChunksWater(G.world);
        if (!G.player.headInWater && !G.player.headInLava)
            G.renderer.drawClouds(G.world.now, sc);

        if (G.showHud && !G.ui.pickerOpen) {
            Vec3 e = G.player.eyePos();
            int sky = G.world.skyLight((int)std::floor(e.x), (int)std::floor(e.y),
                                       (int)std::floor(e.z));
            int blk = G.world.blockLight((int)std::floor(e.x), (int)std::floor(e.y),
                                         (int)std::floor(e.z));
            G.renderer.drawHeldItem(G.ui.hotbar[G.ui.sel], sky, blk, sc, G.swing,
                                    bobPhase, G.bobAmp);
        }

        // ---- UI ----
        G.renderer.uiBegin();
        if (G.player.headInWater)
            G.renderer.uiRect(0, 0, (float)G.renderer.fbw, (float)G.renderer.fbh,
                              0x2040C040u);
        if (G.player.headInLava)
            G.renderer.uiRect(0, 0, (float)G.renderer.fbw, (float)G.renderer.fbh,
                              0xC0300060u);
        for (auto& t : nameTags)
            if (t.visible) {
                float tsc = std::max(1.0f, G.ui.uiScale(G.renderer.fbh) - 1.0f);
                float tw = G.renderer.uiTextWidth(tsc, t.name);
                G.renderer.uiRect(t.sx - tw * 0.5f - 2 * tsc, t.sy - 2 * tsc,
                                  tw + 4 * tsc, 11 * tsc, 0x00000078u);
                G.renderer.uiText(t.sx - tw * 0.5f, t.sy, tsc, t.name, 0xFFFFFFFFu);
            }
        if (G.showHud) {
            if (!G.paused && !G.ui.pickerOpen) G.renderer.uiCrosshair();
            G.ui.drawHotbar(G.renderer);
            if (G.ui.debugOpen) G.ui.drawDebug(G.renderer, buildDebugLines(rs, hit));
        }
        if (G.ui.pickerOpen) {
            double mx, my;
            glfwGetCursorPos(G.win, &mx, &my);
            G.ui.drawPicker(G.renderer, mx, my);
        }
        if (G.paused) G.ui.drawPaused(G.renderer);
        G.renderer.uiFlush();
        glEnable(GL_DEPTH_TEST);
        glDisable(GL_BLEND);

        // fps
        G.fpsFrames++;
        static double fpsT0 = now;
        if (now - fpsT0 > 0.5) {
            G.fpsValue = (float)(G.fpsFrames / (now - fpsT0));
            fpsT0 = now;
            G.fpsFrames = 0;
        }

        frameCount++;
        if (headless && frameCount >= G.frames) {
            if (!G.shotPath.empty()) {
                G.renderer.screenshotPNG(G.shotPath);
                std::printf("saved %s\n", G.shotPath.c_str());
            }
            break;
        }
        glfwSwapBuffers(G.win);
    }

    if (G.server) {
        G.server->stop();
        delete G.server;
        G.server = nullptr;
    }
    G.net.disconnect();
    stopWorkers();
    glfwDestroyWindow(G.win);
    glfwTerminate();
    return 0;
}
