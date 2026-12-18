#include "net.hpp"

#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cerrno>
#include <chrono>
#include <cstring>

namespace onlooker::link {

namespace {

#ifdef MSG_NOSIGNAL
constexpr int kSendFlags = MSG_NOSIGNAL;
#else
constexpr int kSendFlags = 0;   // Apple: SO_NOSIGPIPE on the socket instead
#endif

void non_blocking(int fd) {
    int flags = fcntl(fd, F_GETFL, 0);
    if (flags >= 0) fcntl(fd, F_SETFL, flags | O_NONBLOCK);
    fcntl(fd, F_SETFD, FD_CLOEXEC);
}

void no_sigpipe(int fd) {
#ifdef SO_NOSIGPIPE
    int on = 1;
    setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof on);
#else
    (void)fd;
#endif
}

Fd make_socket(int type, std::string& error) {
    Fd fd(socket(AF_INET, type, 0));
    if (!fd) {
        error = std::string("no socket: ") + std::strerror(errno);
        return fd;
    }
    non_blocking(fd.get());
    no_sigpipe(fd.get());
    return fd;
}

// `stream`: the socket is a listener. A listener's port stays taken for a
// while after it closes unless the next one asks to use it again. A
// datagram socket's does not; and on Linux, asking would let two datagram
// sockets have the same port at once, each getting some of the packets.
bool bind_any(int fd, int port, bool stream, std::string& error) {
#ifdef __linux__
    const bool again = stream;
#else
    const bool again = true;
    (void)stream;
#endif
    int on = 1;
    if (again) setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &on, sizeof on);
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_ANY);
    a.sin_port = htons(static_cast<uint16_t>(port));
    if (bind(fd, reinterpret_cast<sockaddr*>(&a), sizeof a) != 0) {
        error = "port " + std::to_string(port) + ": " + std::strerror(errno);
        return false;
    }
    return true;
}

}  // namespace

void Fd::reset(int fd) {
    if (fd_ >= 0) close(fd_);
    fd_ = fd;
}

bool Fd::replace(Fd other) {
    return fd_ >= 0 && other.fd_ >= 0 && dup2(other.fd_, fd_) >= 0;
}

bool ipv4_address(const std::string& host, int port, sockaddr_in& out) {
    if (port <= 0 || port > 65535) return false;
    out = sockaddr_in{};
    out.sin_family = AF_INET;
    out.sin_port = htons(static_cast<uint16_t>(port));
    return inet_pton(AF_INET, host.c_str(), &out.sin_addr) == 1;
}

std::string address_text(const sockaddr_in& address) {
    char text[INET_ADDRSTRLEN] = {};
    inet_ntop(AF_INET, &address.sin_addr, text, sizeof text);
    return text;
}

Fd udp_bound(int port, std::string& error) {
    Fd fd = make_socket(SOCK_DGRAM, error);
    if (fd && !bind_any(fd.get(), port, false, error)) fd.reset();
    return fd;
}

Fd unbound(bool datagram, std::string& error) { return make_socket(datagram ? SOCK_DGRAM : SOCK_STREAM, error); }

Fd udp_connected(const sockaddr_in& to, std::string& error) {
    Fd fd = make_socket(SOCK_DGRAM, error);
    if (fd && connect(fd.get(), reinterpret_cast<const sockaddr*>(&to), sizeof to) != 0) {
        error = std::string("cannot address ") + address_text(to) + ": " + std::strerror(errno);
        fd.reset();
    }
    return fd;
}

Fd tcp_listener(int port, std::string& error) {
    Fd fd = make_socket(SOCK_STREAM, error);
    if (!fd) return fd;
    if (!bind_any(fd.get(), port, true, error)) {
        fd.reset();
        return fd;
    }
    if (listen(fd.get(), 2) != 0) {
        error = std::string("cannot listen: ") + std::strerror(errno);
        fd.reset();
    }
    return fd;
}

Fd tcp_connect_start(const sockaddr_in& to) {
    std::string ignored;
    Fd fd = make_socket(SOCK_STREAM, ignored);
    if (!fd) return fd;
    prepare_stream(fd.get());
    if (connect(fd.get(), reinterpret_cast<const sockaddr*>(&to), sizeof to) != 0 && errno != EINPROGRESS) fd.reset();
    return fd;
}

bool connect_result(int fd) {
    int error = 0;
    socklen_t size = sizeof error;
    return getsockopt(fd, SOL_SOCKET, SO_ERROR, &error, &size) == 0 && error == 0;
}

void prepare_stream(int fd) {
    non_blocking(fd);
    no_sigpipe(fd);
    // Each packet goes out as soon as it is written.
    int on = 1;
    setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &on, sizeof on);
}

long send_bytes(int fd, const void* data, size_t size) { return static_cast<long>(send(fd, data, size, kSendFlags)); }

Waker::Waker() {
    int fds[2];
    if (pipe(fds) != 0) return;
    read_.reset(fds[0]);
    write_.reset(fds[1]);
    non_blocking(fds[0]);
    non_blocking(fds[1]);
}

void Waker::wake() {
    char c = 1;
    // A full pipe already means "wake up".
    ssize_t ignored = write(write_.get(), &c, 1);
    (void)ignored;
}

void Waker::drain() {
    char buffer[64];
    while (read(read_.get(), buffer, sizeof buffer) > 0) {
    }
}

double steady_seconds() {
    using namespace std::chrono;
    return duration<double>(steady_clock::now().time_since_epoch()).count();
}

}  // namespace onlooker::link
