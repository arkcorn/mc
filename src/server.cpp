#include "server.h"
#include "light.h"
#include "worldgen.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <thread>
#include <unistd.h>

bool Server::start(uint16_t port, World* w, WorldGen* g, uint32_t seed_,
                   float* timePtr, float dayLen, Vec3 spawnPos,
                   const std::string& hostName_, std::string& err) {
    world = w;
    gen = g;
    seed = seed_;
    timeOfDay = timePtr;
    dayLength = dayLen;
    spawn = spawnPos;
    hostName = hostName_;
    listenFd = tcpListen(port, err);
    if (listenFd < 0) return false;
    world->onEdit = [this](int x, int y, int z, uint8_t id) { onWorldEdit(x, y, z, id); };
    std::printf("[server] listening on port %u\n", port);
    return true;
}

void Server::stop() {
    if (world) world->onEdit = nullptr;
    for (auto& c : clients) c->conn.closeFd();
    clients.clear();
    if (listenFd >= 0) {
        close(listenFd);
        listenFd = -1;
    }
}

void Server::onWorldEdit(int x, int y, int z, uint8_t id) {
    uint64_t key = chunkKey(floorDiv(x, CHUNK_X), floorDiv(z, CHUNK_Z));
    editMap[key][(uint16_t)Chunk::idx(x & 15, y, z & 15)] = id;
    ByteWriter w;
    w.u8(S_SET_BLOCK);
    w.i32(x);
    w.i16((int16_t)y);
    w.i32(z);
    w.u8(id);
    broadcast(w);
}

void Server::broadcast(const ByteWriter& w) {
    for (auto& c : clients)
        if (c->helloDone) c->conn.sendPacket(w);
}

void Server::welcome(ServerClient& c) {
    ByteWriter w;
    w.u8(S_WELCOME);
    w.u32(seed);
    w.u8(c.id);
    w.f32(timeOfDay ? *timeOfDay : 0.0f);
    w.f32(dayLength);
    w.f32(spawn.x);
    w.f32(spawn.y);
    w.f32(spawn.z);
    c.conn.sendPacket(w);

    // full edit history, batched
    ByteWriter batch;
    int count = 0;
    auto flush = [&]() {
        if (!count) return;
        ByteWriter pkt;
        pkt.u8(S_EDIT_BATCH);
        pkt.u16((uint16_t)count);
        pkt.buf.insert(pkt.buf.end(), batch.buf.begin(), batch.buf.end());
        c.conn.sendPacket(pkt);
        batch.buf.clear();
        count = 0;
    };
    for (auto& ck : editMap) {
        int cx = (int)(int32_t)(ck.first >> 32);
        int cz = (int)(int32_t)(ck.first & 0xFFFFFFFFu);
        for (auto& cell : ck.second) {
            int idx = cell.first;
            int lx = idx & 15, lzy = idx >> 4;
            int lz = lzy & 15, ly = lzy >> 4;
            batch.i32(cx * CHUNK_X + lx);
            batch.i16((int16_t)ly);
            batch.i32(cz * CHUNK_Z + lz);
            batch.u8(cell.second);
            if (++count >= 1000) flush();
        }
    }
    flush();

    // tell the newcomer about everyone, and everyone about the newcomer
    if (!hostName.empty()) {  // the hosting player (id 0)
        ByteWriter j;
        j.u8(S_PLAYER_JOIN);
        j.u8(0);
        j.str(hostName);
        c.conn.sendPacket(j);
    }
    for (auto& other : clients) {
        if (!other->helloDone || other->id == c.id) continue;
        ByteWriter j;
        j.u8(S_PLAYER_JOIN);
        j.u8(other->id);
        j.str(other->name);
        c.conn.sendPacket(j);
    }
    ByteWriter j;
    j.u8(S_PLAYER_JOIN);
    j.u8(c.id);
    j.str(c.name);
    for (auto& other : clients)
        if (other->helloDone && other->id != c.id) other->conn.sendPacket(j);

    std::printf("[server] %s joined (id %d)\n", c.name.c_str(), c.id);
}

void Server::handlePacket(ServerClient& c, ByteReader& r) {
    uint8_t type = r.u8();
    if (!c.helloDone) {
        if (type != C_HELLO) {
            c.conn.dead = true;
            return;
        }
        uint32_t ver = r.u32();
        std::string name = r.str();
        if (!r.ok() || ver != NET_PROTOCOL_VERSION) {
            std::printf("[server] rejected client (protocol %u, want %u)\n", ver,
                        NET_PROTOCOL_VERSION);
            c.conn.dead = true;
            return;
        }
        c.name = name.empty() ? ("PLAYER" + std::to_string(c.id)) : name;
        c.helloDone = true;
        welcome(c);
        return;
    }
    switch (type) {
        case C_MOVE: {
            c.state.pos.x = r.f32();
            c.state.pos.y = r.f32();
            c.state.pos.z = r.f32();
            c.state.yaw = r.f32();
            c.state.pitch = r.f32();
            c.state.flags = r.u8();
            c.state.id = c.id;
            c.state.name = c.name;
            if (r.ok()) c.hasState = true;
            break;
        }
        case C_SET_BLOCK: {
            int x = r.i32();
            int y = r.i16();
            int z = r.i32();
            uint8_t id = r.u8();
            if (!r.ok() || y < 0 || y >= CHUNK_Y || id >= BLOCK_COUNT) break;
            std::printf("[server] %s set (%d,%d,%d) -> %s\n", c.name.c_str(), x, y,
                        z, blockDef(id).name);
            // applies the edit; World::onEdit records & broadcasts it (and
            // any cascaded changes such as falling sand or popped torches)
            world->setBlockOrDefer(x, y, z, id);
            break;
        }
        default: break;  // ignore unknown types from same protocol version
    }
}

void Server::tick(const NetPlayerView* hostState) {
    double now = netNow();

    // accept
    for (;;) {
        int fd = tcpAccept(listenFd);
        if (fd < 0) break;
        if (clients.size() >= 8) {
            close(fd);
            continue;
        }
        auto c = std::make_unique<ServerClient>();
        c->conn.adopt(fd);
        c->id = nextId++;
        c->lastRecv = now;
        clients.push_back(std::move(c));
        std::printf("[server] connection accepted\n");
    }

    // receive + dispatch
    for (size_t i = 0; i < clients.size();) {
        ServerClient& c = *clients[i];
        c.conn.pump();
        std::vector<uint8_t> pkt;
        while (c.conn.valid() && c.conn.nextPacket(pkt)) {
            c.lastRecv = now;
            ByteReader r(pkt.data(), pkt.size());
            handlePacket(c, r);
        }
        if (!c.conn.valid()) {
            dropClient(i, "connection lost");
            continue;
        }
        if (now - c.lastRecv > 12.0) {
            dropClient(i, "timed out");
            continue;
        }
        i++;
    }

    // player state broadcast at 20 Hz
    if (now - lastStateBcast > 0.05) {
        lastStateBcast = now;
        auto sendState = [&](const NetPlayerView& v) {
            ByteWriter w;
            w.u8(S_PLAYER_STATE);
            w.u8(v.id);
            w.f32(v.pos.x);
            w.f32(v.pos.y);
            w.f32(v.pos.z);
            w.f32(v.yaw);
            w.f32(v.pitch);
            w.u8(v.flags);
            broadcast(w);
        };
        if (hostState) sendState(*hostState);
        for (auto& c : clients)
            if (c->helloDone && c->hasState) sendState(c->state);
    }

    // time sync every 5 s
    if (timeOfDay && now - lastTimeBcast > 5.0) {
        lastTimeBcast = now;
        ByteWriter w;
        w.u8(S_TIME);
        w.f32(*timeOfDay);
        broadcast(w);
    }

    // final flush
    for (auto& c : clients) c->conn.pump();
}

void Server::dropClient(size_t i, const char* why) {
    ServerClient& c = *clients[i];
    std::printf("[server] %s left (%s)\n",
                c.name.empty() ? "client" : c.name.c_str(), why);
    uint8_t id = c.id;
    bool announced = c.helloDone;
    c.conn.closeFd();
    clients.erase(clients.begin() + i);
    if (announced) {
        ByteWriter w;
        w.u8(S_PLAYER_LEAVE);
        w.u8(id);
        broadcast(w);
    }
}

std::vector<NetPlayerView> Server::remoteViews() const {
    std::vector<NetPlayerView> v;
    for (auto& c : clients)
        if (c->helloDone && c->hasState) v.push_back(c->state);
    return v;
}

std::vector<std::pair<int, int>> Server::remoteChunkCenters() const {
    std::vector<std::pair<int, int>> v;
    for (auto& c : clients)
        if (c->helloDone && c->hasState)
            v.push_back({floorDiv((int)std::floor(c->state.pos.x), CHUNK_X),
                         floorDiv((int)std::floor(c->state.pos.z), CHUNK_Z)});
    return v;
}

int Server::playerCount() const {
    int n = 0;
    for (auto& c : clients)
        if (c->helloDone) n++;
    return n;
}

// ------------------------------------------------------------ dedicated

int dedicatedServerMain(uint16_t port, uint32_t seed, float time0, float dayLen) {
    setvbuf(stdout, nullptr, _IOLBF, 0);  // keep logs visible under redirection
    World world;
    world.seed = seed;
    WorldGen gen(seed);
    float timeOfDay = time0;

    int sh = std::max(gen.surfaceHeight(8, 8), SEA_LEVEL);
    Vec3 spawn = {8.5f, (float)(sh + 2), 8.5f};

    Server srv;
    std::string err;
    if (!srv.start(port, &world, &gen, seed, &timeOfDay, dayLen, spawn, "", err)) {
        std::fprintf(stderr, "%s\n", err.c_str());
        return 1;
    }
    std::printf("[server] dedicated mode, seed %u. Ctrl-C to stop.\n", seed);

    double last = netNow();
    double lastUnload = last;
    for (;;) {
        double now = netNow();
        float dt = (float)std::min(0.25, now - last);
        last = now;
        world.now += dt;
        timeOfDay += dt / dayLen;
        if (timeOfDay >= 1.0f) timeOfDay -= 1.0f;

        srv.tick(nullptr);

        // generate + light chunks around remote players (synchronously,
        // a few per tick)
        auto centers = srv.remoteChunkCenters();
        int genBudget = 6, lightBudget = 6;
        for (auto& ctr : centers)
            for (int dz = -REMOTE_SIM_RADIUS - 1; dz <= REMOTE_SIM_RADIUS + 1; dz++)
                for (int dx = -REMOTE_SIM_RADIUS - 1; dx <= REMOTE_SIM_RADIUS + 1; dx++) {
                    if (genBudget <= 0) break;
                    int cx = ctr.first + dx, cz = ctr.second + dz;
                    if (world.chunk(cx, cz)) continue;
                    Chunk* c = new Chunk();
                    c->cx = cx;
                    c->cz = cz;
                    gen.generate(c);
                    world.chunks[chunkKey(cx, cz)] = c;
                    world.applyPendingTo(c);
                    genBudget--;
                }
        for (auto& ctr : centers)
            for (int dz = -REMOTE_SIM_RADIUS; dz <= REMOTE_SIM_RADIUS; dz++)
                for (int dx = -REMOTE_SIM_RADIUS; dx <= REMOTE_SIM_RADIUS; dx++) {
                    if (lightBudget <= 0) break;
                    Chunk* c = world.chunk(ctr.first + dx, ctr.second + dz);
                    if (!c || c->state != CS_GENERATED) continue;
                    bool ready = true;
                    for (int z2 = -1; z2 <= 1 && ready; z2++)
                        for (int x2 = -1; x2 <= 1; x2++)
                            if (!world.chunk(c->cx + x2, c->cz + z2)) { ready = false; break; }
                    if (!ready) continue;
                    lightInitChunk(world, c);
                    lightBudget--;
                }

        // world simulation
        world.runScheduledTicks();
        for (auto& ctr : centers) world.runRandomTicks(ctr.first, ctr.second, 2);

        // unload chunks far from everyone
        if (now - lastUnload > 5.0 && !centers.empty()) {
            lastUnload = now;
            std::vector<uint64_t> dead;
            for (auto& kv : world.chunks) {
                bool keep = false;
                for (auto& ctr : centers)
                    if (std::max(std::abs(kv.second->cx - ctr.first),
                                 std::abs(kv.second->cz - ctr.second)) <=
                        REMOTE_SIM_RADIUS + 3)
                        keep = true;
                if (!keep) dead.push_back(kv.first);
            }
            for (uint64_t k : dead) {
                delete world.chunks[k];  // never meshed; no GL resources
                world.chunks.erase(k);
            }
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(33));
    }
    return 0;
}
