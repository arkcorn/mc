// Client side of the multiplayer protocol: blocking handshake at startup,
// then per-frame non-blocking pump. Applies remote block edits to the local
// world (deferring those in not-yet-generated chunks), tracks other players
// for rendering, and sends this player's movement and edits.
#pragma once
#include "net.h"
#include "netplayer.h"
#include <string>
#include <vector>

struct World;

struct NetClient {
    TcpStream conn;
    bool active = false;     // tried/meant to be online this session
    bool connected = false;  // handshake completed and socket alive
    std::string lastError;

    // handshake results
    uint8_t myId = 255;
    uint32_t seed = 0;
    float timeOfDay = 0, dayLength = 1200;
    Vec3 spawn;

    std::vector<NetPlayerView> players;  // latest known states (raw, 20 Hz)
    float pendingTime = -1;              // last S_TIME, to be adopted by main
    double lastSendMove = 0, lastRecvAny = 0;

    // Blocking connect + handshake (returns after S_WELCOME or timeout).
    bool connectTo(const std::string& addr, const std::string& name, std::string& err);
    // Pump socket, dispatch packets into the world. Sets connected=false on
    // connection loss.
    void tick(World& w);
    void sendMove(const Vec3& pos, float yaw, float pitch, uint8_t flags);
    void sendSetBlock(int x, int y, int z, uint8_t id);
    // remote players except ourselves
    std::vector<NetPlayerView> remoteViews() const;
    void disconnect();
};
