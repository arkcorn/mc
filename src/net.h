// Networking from scratch: POSIX TCP sockets, non-blocking buffered streams,
// length-prefixed packet framing and explicit little-endian serialization.
// No libraries.
//
// Protocol (packet = u16 payload length, then payload starting with MsgType):
//   client->server: C_HELLO {u32 version, str name}
//                   C_MOVE {f32 x,y,z,yaw,pitch, u8 flags}        (20 Hz)
//                   C_SET_BLOCK {i32 x, i16 y, i32 z, u8 id}
//   server->client: S_WELCOME {u32 seed, u8 yourId, f32 time, f32 dayLen,
//                              f32 spawnX,Y,Z}
//                   S_EDIT_BATCH {u16 n, n * {i32 x, i16 y, i32 z, u8 id}}
//                   S_SET_BLOCK {i32 x, i16 y, i32 z, u8 id}
//                   S_PLAYER_JOIN {u8 id, str name}
//                   S_PLAYER_LEAVE {u8 id}
//                   S_PLAYER_STATE {u8 id, f32 x,y,z,yaw,pitch, u8 flags}
//                   S_TIME {f32 timeOfDay}
#pragma once
#include <cstdint>
#include <string>
#include <vector>

constexpr uint16_t NET_DEFAULT_PORT = 25565;
constexpr uint32_t NET_PROTOCOL_VERSION = 1;
constexpr size_t NET_MAX_PACKET = 32768;

enum MsgType : uint8_t {
    C_HELLO = 1,
    C_MOVE,
    C_SET_BLOCK,
    S_WELCOME = 64,
    S_EDIT_BATCH,
    S_SET_BLOCK,
    S_PLAYER_JOIN,
    S_PLAYER_LEAVE,
    S_PLAYER_STATE,
    S_TIME,
};

// player state flags
constexpr uint8_t PF_SWINGING = 1;
constexpr uint8_t PF_SNEAKING = 2;

struct ByteWriter {
    std::vector<uint8_t> buf;
    void u8(uint8_t v) { buf.push_back(v); }
    void u16(uint16_t v) { u8((uint8_t)v); u8((uint8_t)(v >> 8)); }
    void u32(uint32_t v) { u16((uint16_t)v); u16((uint16_t)(v >> 16)); }
    void i16(int16_t v) { u16((uint16_t)v); }
    void i32(int32_t v) { u32((uint32_t)v); }
    void f32(float v);
    void str(const std::string& s);  // u8 length + bytes, truncated to 255
};

struct ByteReader {
    const uint8_t* p;
    size_t n, off = 0;
    bool fail = false;
    ByteReader(const uint8_t* p_, size_t n_) : p(p_), n(n_) {}
    uint8_t u8();
    uint16_t u16() { uint16_t a = u8(); return (uint16_t)(a | (u8() << 8)); }
    uint32_t u32() { uint32_t a = u16(); return a | ((uint32_t)u16() << 16); }
    int16_t i16() { return (int16_t)u16(); }
    int32_t i32() { return (int32_t)u32(); }
    float f32();
    std::string str();
    bool ok() const { return !fail; }
};

// Non-blocking TCP connection with internal send/receive buffering.
struct TcpStream {
    int fd = -1;
    std::vector<uint8_t> inBuf, outBuf;
    bool dead = false;

    bool valid() const { return fd >= 0 && !dead; }
    void adopt(int newFd);  // takes ownership; sets non-blocking + TCP_NODELAY
    void sendPacket(const ByteWriter& w);
    void pump();  // flush outBuf / fill inBuf; marks dead on error or EOF
    bool nextPacket(std::vector<uint8_t>& out);
    void closeFd();
};

// Returns a non-blocking listening socket (dual-stack when possible), or -1.
int tcpListen(uint16_t port, std::string& err);
// Accept one pending connection; -1 if none.
int tcpAccept(int listenFd);
// Blocking connect with timeout. addr forms: "host", "host:port", "[v6]:port".
int tcpConnect(const std::string& addr, uint16_t defaultPort, int timeoutMs,
               std::string& err);
// Monotonic clock in seconds (usable without GLFW, e.g. dedicated server).
double netNow();
