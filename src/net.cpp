#include "net.h"
#include <arpa/inet.h>
#include <cerrno>
#include <chrono>
#include <cstring>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

// macOS has no MSG_NOSIGNAL; SIGPIPE is suppressed per-socket with
// SO_NOSIGPIPE in TcpStream::adopt() instead.
#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif

void ByteWriter::f32(float v) {
    uint32_t bits;
    std::memcpy(&bits, &v, 4);
    u32(bits);
}

void ByteWriter::str(const std::string& s) {
    size_t len = s.size() > 255 ? 255 : s.size();
    u8((uint8_t)len);
    for (size_t i = 0; i < len; i++) u8((uint8_t)s[i]);
}

uint8_t ByteReader::u8() {
    if (off >= n) {
        fail = true;
        return 0;
    }
    return p[off++];
}

float ByteReader::f32() {
    uint32_t bits = u32();
    float v;
    std::memcpy(&v, &bits, 4);
    return v;
}

std::string ByteReader::str() {
    uint8_t len = u8();
    std::string s;
    for (int i = 0; i < len; i++) s.push_back((char)u8());
    return fail ? std::string() : s;
}

double netNow() {
    using namespace std::chrono;
    return duration<double>(steady_clock::now().time_since_epoch()).count();
}

static void setNonBlocking(int fd) {
    int fl = fcntl(fd, F_GETFL, 0);
    fcntl(fd, F_SETFL, fl | O_NONBLOCK);
}

void TcpStream::adopt(int newFd) {
    closeFd();
    fd = newFd;
    dead = false;
    inBuf.clear();
    outBuf.clear();
    setNonBlocking(fd);
    int one = 1;
    setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
#ifdef SO_NOSIGPIPE
    setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof(one));
#endif
}

void TcpStream::closeFd() {
    if (fd >= 0) ::close(fd);
    fd = -1;
}

void TcpStream::sendPacket(const ByteWriter& w) {
    if (!valid()) return;
    if (w.buf.size() > NET_MAX_PACKET) return;
    uint16_t len = (uint16_t)w.buf.size();
    outBuf.push_back((uint8_t)len);
    outBuf.push_back((uint8_t)(len >> 8));
    outBuf.insert(outBuf.end(), w.buf.begin(), w.buf.end());
    if (outBuf.size() > (1u << 22)) dead = true;  // peer stopped reading
}

void TcpStream::pump() {
    if (!valid()) return;
    // flush pending output
    while (!outBuf.empty()) {
        ssize_t s = ::send(fd, outBuf.data(), outBuf.size(), MSG_NOSIGNAL);
        if (s > 0) {
            outBuf.erase(outBuf.begin(), outBuf.begin() + s);
        } else if (s < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
            break;
        } else {
            dead = true;
            return;
        }
    }
    // drain input
    uint8_t tmp[4096];
    for (;;) {
        ssize_t r = ::recv(fd, tmp, sizeof(tmp), 0);
        if (r > 0) {
            inBuf.insert(inBuf.end(), tmp, tmp + r);
            if (inBuf.size() > (1u << 22)) { dead = true; return; }
        } else if (r == 0) {
            dead = true;  // orderly shutdown by peer
            return;
        } else if (errno == EAGAIN || errno == EWOULDBLOCK) {
            return;
        } else if (errno == EINTR) {
            continue;
        } else {
            dead = true;
            return;
        }
    }
}

bool TcpStream::nextPacket(std::vector<uint8_t>& out) {
    if (inBuf.size() < 2) return false;
    uint16_t len = (uint16_t)(inBuf[0] | (inBuf[1] << 8));
    if (len > NET_MAX_PACKET) {
        dead = true;
        return false;
    }
    if (inBuf.size() < (size_t)2 + len) return false;
    out.assign(inBuf.begin() + 2, inBuf.begin() + 2 + len);
    inBuf.erase(inBuf.begin(), inBuf.begin() + 2 + len);
    return true;
}

int tcpListen(uint16_t port, std::string& err) {
    // prefer a dual-stack IPv6 socket; fall back to IPv4
    int fd = ::socket(AF_INET6, SOCK_STREAM, 0);
    bool v6 = fd >= 0;
    if (v6) {
        int zero = 0;
        setsockopt(fd, IPPROTO_IPV6, IPV6_V6ONLY, &zero, sizeof(zero));
    } else {
        fd = ::socket(AF_INET, SOCK_STREAM, 0);
        if (fd < 0) {
            err = "socket() failed";
            return -1;
        }
    }
    int one = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));

    int rc;
    if (v6) {
        sockaddr_in6 a{};
        a.sin6_family = AF_INET6;
        a.sin6_addr = in6addr_any;
        a.sin6_port = htons(port);
        rc = ::bind(fd, (sockaddr*)&a, sizeof(a));
    } else {
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_addr.s_addr = INADDR_ANY;
        a.sin_port = htons(port);
        rc = ::bind(fd, (sockaddr*)&a, sizeof(a));
    }
    if (rc != 0 || ::listen(fd, 8) != 0) {
        err = std::string("bind/listen on port ") + std::to_string(port) +
              " failed: " + std::strerror(errno);
        ::close(fd);
        return -1;
    }
    setNonBlocking(fd);
    return fd;
}

int tcpAccept(int listenFd) {
    if (listenFd < 0) return -1;
    int fd = ::accept(listenFd, nullptr, nullptr);
    return fd;  // -1 with EAGAIN when none pending
}

static void splitHostPort(const std::string& addr, uint16_t defaultPort,
                          std::string& host, uint16_t& port) {
    port = defaultPort;
    if (!addr.empty() && addr[0] == '[') {  // [ipv6]:port
        size_t close = addr.find(']');
        host = addr.substr(1, close == std::string::npos ? addr.size() - 1 : close - 1);
        if (close != std::string::npos && close + 1 < addr.size() && addr[close + 1] == ':')
            port = (uint16_t)std::stoi(addr.substr(close + 2));
        return;
    }
    size_t first = addr.find(':');
    size_t last = addr.rfind(':');
    if (first != std::string::npos && first == last) {  // exactly one ':'
        host = addr.substr(0, first);
        port = (uint16_t)std::stoi(addr.substr(first + 1));
    } else {
        host = addr;  // bare host, or raw ipv6 with many ':'
    }
}

int tcpConnect(const std::string& addr, uint16_t defaultPort, int timeoutMs,
               std::string& err) {
    std::string host;
    uint16_t port;
    splitHostPort(addr, defaultPort, host, port);

    addrinfo hints{};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    addrinfo* res = nullptr;
    int rc = getaddrinfo(host.c_str(), std::to_string(port).c_str(), &hints, &res);
    if (rc != 0) {
        err = std::string("cannot resolve '") + host + "': " + gai_strerror(rc);
        return -1;
    }
    int fd = -1;
    for (addrinfo* ai = res; ai; ai = ai->ai_next) {
        fd = ::socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
        if (fd < 0) continue;
        setNonBlocking(fd);
        int c = ::connect(fd, ai->ai_addr, ai->ai_addrlen);
        if (c == 0) break;  // connected immediately (localhost)
        if (errno == EINPROGRESS) {
            pollfd pf{fd, POLLOUT, 0};
            if (poll(&pf, 1, timeoutMs) > 0 && (pf.revents & POLLOUT)) {
                int soerr = 0;
                socklen_t len = sizeof(soerr);
                getsockopt(fd, SOL_SOCKET, SO_ERROR, &soerr, &len);
                if (soerr == 0) break;  // connected
            }
        }
        ::close(fd);
        fd = -1;
    }
    freeaddrinfo(res);
    if (fd < 0) err = "connection to " + host + ":" + std::to_string(port) +
                      " failed (timeout or refused)";
    return fd;
}
