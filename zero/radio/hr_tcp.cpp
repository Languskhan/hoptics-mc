// Hoptics Radio: the companion protocol over loopback TCP (see hr_tcp.h). MIT licence, see LICENSE.
#include "hr_tcp.h"
#include <arpa/inet.h>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#include <unistd.h>

namespace hr
{

bool TcpInterface::begin(uint16_t port, std::string &err)
{
    stop();
    lfd = socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (lfd < 0) {
        err = strerror(errno);
        return false;
    }
    int one = 1;
    setsockopt(lfd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    struct sockaddr_in a;
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_port = htons(port);
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (bind(lfd, (struct sockaddr *)&a, sizeof a) != 0 || listen(lfd, 2) != 0) {
        err = "127.0.0.1:" + std::to_string(port) + ": " + strerror(errno) +
              (errno == EADDRINUSE ? " (another MeshCore companion is running: stop it first)" : "");
        ::close(lfd);
        lfd = -1;
        return false;
    }
    return true;
}

void TcpInterface::stop()
{
    dropClient();
    if (lfd >= 0)
        ::close(lfd);
    lfd = -1;
}

void TcpInterface::dropClient()
{
    if (cfd >= 0)
        ::close(cfd);
    cfd = -1;
    in.clear();
    inFrames.clear();
    queue.clear();
    out.clear();
    skip = 0;
}

size_t TcpInterface::writeFrame(const uint8_t src[], size_t len)
{
    if (cfd < 0 || !src || len == 0 || len > MAX_FRAME_SIZE || queue.size() >= kMaxQueued)
        return 0;
    std::vector<uint8_t> f(3 + len);
    f[0] = '>';
    f[1] = (uint8_t)(len & 0xFF);
    f[2] = (uint8_t)(len >> 8);
    memcpy(f.data() + 3, src, len);
    queue.push_back(std::move(f));
    return len;
}

bool TcpInterface::feed(const uint8_t *p, size_t n)
{
    size_t i = 0;
    while (i < n) {
        if (skip) { // the rest of a refused frame
            size_t k = (n - i) < skip ? (n - i) : skip;
            skip -= k;
            i += k;
            continue;
        }
        in.push_back(p[i++]);
        if (in.size() < 3)
            continue;
        size_t len = (size_t)in[1] | ((size_t)in[2] << 8);
        if (in[0] != '<' || len == 0 || len > MAX_FRAME_SIZE) {
            // MeshCore's Wi-Fi companion skips the declared length; a stream that starts wrong is beyond saving
            if (in[0] != '<')
                return false;
            skip = len;
            in.clear();
            continue;
        }
        if (in.size() < 3 + len)
            continue;
        if (inFrames.size() >= kMaxInFrames * 4)
            return false; // hundreds of tiny frames in one read: a misbehaving client
        inFrames.emplace_back(in.begin() + 3, in.end());
        in.clear();
    }
    return true;
}

void TcpInterface::service()
{
    if (lfd >= 0) {
        int c = accept4(lfd, nullptr, nullptr, SOCK_NONBLOCK | SOCK_CLOEXEC);
        if (c >= 0) {
            struct sockaddr_in peer;
            socklen_t pl = sizeof peer;
            if (getpeername(c, (struct sockaddr *)&peer, &pl) != 0 || peer.sin_family != AF_INET ||
                (ntohl(peer.sin_addr.s_addr) >> 24) != 127) {
                ::close(c); // only this computer may talk to the radio
            } else {
                dropClient(); // the newest connection wins, as on MeshCore's own Wi-Fi companion
                cfd = c;
                int one = 1;
                setsockopt(cfd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
            }
        }
    }
    if (cfd < 0)
        return;
    uint8_t buf[1024];
    // back-pressure: while MeshCore has frames waiting, read nothing more (TCP slows the client down)
    for (int guard = 0; guard < 8 && inFrames.size() < kMaxInFrames; guard++) {
        ssize_t n = recv(cfd, buf, sizeof buf, 0);
        if (n > 0) {
            if (!feed(buf, (size_t)n)) {
                dropClient();
                return;
            }
            continue;
        }
        if (n == 0 || (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)) {
            dropClient(); // closed or broken
            return;
        }
        break;
    }
    while (!queue.empty() && out.size() + queue.front().size() <= kMaxOutBytes) {
        out.insert(out.end(), queue.front().begin(), queue.front().end());
        queue.pop_front();
    }
    while (!out.empty()) {
        ssize_t n = send(cfd, out.data(), out.size(), MSG_NOSIGNAL);
        if (n > 0) {
            out.erase(out.begin(), out.begin() + n);
            continue;
        }
        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR))
            break;
        dropClient();
        return;
    }
    if (queue.size() >= kMaxQueued && out.size() >= kMaxOutBytes)
        dropClient(); // stopped reading: let it reconnect rather than hold the radio's messages forever
}

size_t TcpInterface::checkRecvFrame(uint8_t dest[])
{
    service();
    if (!enabled || inFrames.empty() || !dest)
        return 0;
    std::vector<uint8_t> f = std::move(inFrames.front());
    inFrames.pop_front();
    if (f.size() > MAX_FRAME_SIZE)
        return 0;
    memcpy(dest, f.data(), f.size());
    return f.size();
}

} // namespace hr
