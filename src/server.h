// Authoritative game server. Two ways to run it:
//  - embedded in the hosting player's process (--host): shares the host's
//    World; the host's main loop generates/lights chunks for remote players
//    and runs the world ticks, while the Server records and broadcasts every
//    block edit through World::onEdit.
//  - dedicated, headless (--serve): owns its World, generates and lights
//    chunks itself, runs ticks, never touches OpenGL or GLFW.
#pragma once
#include "net.h"
#include "netplayer.h"
#include "world.h"
#include <memory>
#include <unordered_map>
#include <vector>

struct WorldGen;

struct ServerClient {
    TcpStream conn;
    bool helloDone = false;
    uint8_t id = 0;
    std::string name;
    NetPlayerView state;
    bool hasState = false;
    double lastRecv = 0;
};

struct Server {
    World* world = nullptr;
    WorldGen* gen = nullptr;
    int listenFd = -1;
    std::vector<std::unique_ptr<ServerClient>> clients;
    // every block ever changed: chunkKey -> (cell idx -> block id); doubles
    // as the join backlog for late joiners
    std::unordered_map<uint64_t, std::unordered_map<uint16_t, uint8_t>> editMap;
    float* timeOfDay = nullptr;  // shared with the host's game state
    float dayLength = 1200;
    uint32_t seed = 0;
    Vec3 spawn;
    std::string hostName;  // empty on a dedicated server
    uint8_t nextId = 1;
    double lastTimeBcast = 0, lastStateBcast = 0;

    bool start(uint16_t port, World* w, WorldGen* g, uint32_t seed, float* timePtr,
               float dayLen, Vec3 spawnPos, const std::string& hostName,
               std::string& err);
    void stop();

    // World::onEdit target: record + broadcast (the world change already
    // happened locally).
    void onWorldEdit(int x, int y, int z, uint8_t id);

    // Network upkeep: accept, receive, dispatch, timeouts, periodic state /
    // time broadcasts. hostState is the hosting player (null when dedicated).
    void tick(const NetPlayerView* hostState);

    std::vector<NetPlayerView> remoteViews() const;
    // chunk demand centers for remote players (host main loop generates these)
    std::vector<std::pair<int, int>> remoteChunkCenters() const;
    int playerCount() const;

  private:
    void handlePacket(ServerClient& c, ByteReader& r);
    void welcome(ServerClient& c);
    void broadcast(const ByteWriter& w);
    void dropClient(size_t i, const char* why);
};

// radius of chunks kept generated+lit around each remote player
constexpr int REMOTE_SIM_RADIUS = 4;

// --serve entry point; returns process exit code. Never initializes GL.
int dedicatedServerMain(uint16_t port, uint32_t seed, float time0, float dayLen);
