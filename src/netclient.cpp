#include "netclient.h"
#include "world.h"
#include <cstdio>
#include <thread>

bool NetClient::connectTo(const std::string& addr, const std::string& name,
                          std::string& err) {
    active = true;
    int fd = tcpConnect(addr, NET_DEFAULT_PORT, 6000, err);
    if (fd < 0) return false;
    conn.adopt(fd);

    ByteWriter hello;
    hello.u8(C_HELLO);
    hello.u32(NET_PROTOCOL_VERSION);
    hello.str(name);
    conn.sendPacket(hello);

    // wait for S_WELCOME (subsequent packets are handled by normal ticks)
    double deadline = netNow() + 8.0;
    std::vector<uint8_t> pkt;
    while (netNow() < deadline) {
        conn.pump();
        if (!conn.valid()) {
            err = "server closed the connection during handshake";
            return false;
        }
        if (conn.nextPacket(pkt)) {
            ByteReader r(pkt.data(), pkt.size());
            if (r.u8() != S_WELCOME) {
                err = "unexpected packet during handshake";
                return false;
            }
            seed = r.u32();
            myId = r.u8();
            timeOfDay = r.f32();
            dayLength = r.f32();
            spawn.x = r.f32();
            spawn.y = r.f32();
            spawn.z = r.f32();
            if (!r.ok()) {
                err = "malformed welcome";
                return false;
            }
            connected = true;
            lastRecvAny = netNow();
            std::printf("[net] joined as id %d (seed %u)\n", myId, seed);
            return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    err = "handshake timed out";
    return false;
}

void NetClient::tick(World& w) {
    if (!connected) return;
    conn.pump();
    std::vector<uint8_t> pkt;
    while (conn.valid() && conn.nextPacket(pkt)) {
        lastRecvAny = netNow();
        ByteReader r(pkt.data(), pkt.size());
        switch (r.u8()) {
            case S_SET_BLOCK: {
                int x = r.i32(), y = r.i16(), z = r.i32();
                uint8_t id = r.u8();
                if (r.ok()) w.setBlockOrDefer(x, y, z, id);
                break;
            }
            case S_EDIT_BATCH: {
                int n = r.u16();
                for (int i = 0; i < n && r.ok(); i++) {
                    int x = r.i32(), y = r.i16(), z = r.i32();
                    uint8_t id = r.u8();
                    if (r.ok()) w.setBlockOrDefer(x, y, z, id);
                }
                break;
            }
            case S_PLAYER_STATE: {
                NetPlayerView v;
                v.id = r.u8();
                v.pos.x = r.f32();
                v.pos.y = r.f32();
                v.pos.z = r.f32();
                v.yaw = r.f32();
                v.pitch = r.f32();
                v.flags = r.u8();
                if (!r.ok()) break;
                bool found = false;
                for (auto& p : players)
                    if (p.id == v.id) {
                        v.name = p.name;
                        p = v;
                        found = true;
                        break;
                    }
                if (!found) players.push_back(v);
                break;
            }
            case S_PLAYER_JOIN: {
                uint8_t id = r.u8();
                std::string name = r.str();
                bool found = false;
                for (auto& p : players)
                    if (p.id == id) { p.name = name; found = true; }
                if (!found) {
                    NetPlayerView v;
                    v.id = id;
                    v.name = name;
                    players.push_back(v);
                }
                std::printf("[net] %s joined\n", name.c_str());
                break;
            }
            case S_PLAYER_LEAVE: {
                uint8_t id = r.u8();
                for (size_t i = 0; i < players.size(); i++)
                    if (players[i].id == id) {
                        std::printf("[net] %s left\n", players[i].name.c_str());
                        players.erase(players.begin() + i);
                        break;
                    }
                break;
            }
            case S_TIME: pendingTime = r.f32(); break;
            default: break;
        }
    }
    if (!conn.valid() || netNow() - lastRecvAny > 15.0) {
        connected = false;
        lastError = "connection to server lost";
        std::printf("[net] %s\n", lastError.c_str());
        conn.closeFd();
        players.clear();
    }
}

void NetClient::sendMove(const Vec3& pos, float yaw, float pitch, uint8_t flags) {
    if (!connected) return;
    double now = netNow();
    if (now - lastSendMove < 0.05) return;  // 20 Hz
    lastSendMove = now;
    ByteWriter w;
    w.u8(C_MOVE);
    w.f32(pos.x);
    w.f32(pos.y);
    w.f32(pos.z);
    w.f32(yaw);
    w.f32(pitch);
    w.u8(flags);
    conn.sendPacket(w);
    conn.pump();
}

void NetClient::sendSetBlock(int x, int y, int z, uint8_t id) {
    if (!connected) return;
    ByteWriter w;
    w.u8(C_SET_BLOCK);
    w.i32(x);
    w.i16((int16_t)y);
    w.i32(z);
    w.u8(id);
    conn.sendPacket(w);
    conn.pump();
}

std::vector<NetPlayerView> NetClient::remoteViews() const {
    std::vector<NetPlayerView> v;
    for (auto& p : players)
        if (p.id != myId) v.push_back(p);
    return v;
}

void NetClient::disconnect() {
    conn.closeFd();
    connected = false;
    players.clear();
}
