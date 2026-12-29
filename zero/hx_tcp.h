// Hoptics Zero: a TCP connection to a radio, started without waiting for it: an address nobody answers at never holds
// up the screens. Numeric addresses only (no DNS in a static build). MIT licence, see LICENSE.
#pragma once
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <string>
#include <sys/socket.h>
#include <unistd.h>

namespace hz
{
constexpr uint32_t kTcpWaitMs = 5000; // a connection that takes longer is given up

// a socket on its way to host:port, -1: not an address, or refused at once
inline int tcpStart(const std::string &host, const std::string &port)
{
    addrinfo hints{}, *res = nullptr;
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_flags = AI_NUMERICHOST | AI_NUMERICSERV;
    if (getaddrinfo(host.c_str(), port.c_str(), &hints, &res) != 0 || !res)
        return -1;
    int f = socket(res->ai_family, res->ai_socktype | SOCK_CLOEXEC | SOCK_NONBLOCK, res->ai_protocol);
    if (f >= 0 && connect(f, res->ai_addr, res->ai_addrlen) != 0 && errno != EINPROGRESS) {
        ::close(f);
        f = -1;
    }
    freeaddrinfo(res);
    return f;
}
// 1: connected, 0: still on its way, -1: it failed (the caller closes it)
inline int tcpReady(int f)
{
    pollfd p = {f, POLLOUT, 0};
    const int n = ::poll(&p, 1, 0);
    if (n == 0 || (n < 0 && errno == EINTR))
        return 0;
    int err = 0;
    socklen_t len = sizeof(err);
    if (n < 0 || getsockopt(f, SOL_SOCKET, SO_ERROR, &err, &len) != 0 || err)
        return -1;
    int one = 1;
    setsockopt(f, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
    return 1;
}
} // namespace hz
