// The few socket calls the link needs, over POSIX sockets: Android, iOS,
// macOS and Linux. IPv4 only (PROTOCOL.md, "What version 0 leaves out").
#pragma once

#include <netinet/in.h>

#include <string>

namespace onlooker::link {

// A socket or pipe end, closed when it goes.
class Fd {
public:
    Fd() = default;
    explicit Fd(int fd) : fd_(fd) {}
    Fd(Fd&& other) noexcept : fd_(other.release()) {}
    Fd& operator=(Fd&& other) noexcept {
        if (this != &other) reset(other.release());
        return *this;
    }
    Fd(const Fd&) = delete;
    Fd& operator=(const Fd&) = delete;
    ~Fd() { reset(); }

    int get() const { return fd_; }
    explicit operator bool() const { return fd_ >= 0; }
    int release() {
        int fd = fd_;
        fd_ = -1;
        return fd;
    }
    void reset(int fd = -1);
    // Puts `other`'s socket under this one's number and closes what was
    // there, in one step: a thread that still uses the number meets the old
    // socket or the new one, never one that is closed or somebody else's.
    // False, and nothing changed, if either is invalid or it fails.
    bool replace(Fd other);

private:
    int fd_ = -1;
};

// "a.b.c.d" and a port, or false.
bool ipv4_address(const std::string& host, int port, sockaddr_in& out);
std::string address_text(const sockaddr_in& address);

// Each gives an invalid Fd and says why in `error` on failure. Every socket
// made here is non-blocking and never raises SIGPIPE.
Fd udp_bound(int port, std::string& error);
// A socket of the kind udp_bound (datagram true) or tcp_listener gives,
// bound to nothing: it holds a place while the real one is made again.
Fd unbound(bool datagram, std::string& error);
Fd udp_connected(const sockaddr_in& to, std::string& error);
Fd tcp_listener(int port, std::string& error);
// Starts connecting; the socket becomes writable when it is done, and
// connect_result then says whether it worked.
Fd tcp_connect_start(const sockaddr_in& to);
bool connect_result(int fd);
// For an accepted connection.
void prepare_stream(int fd);

// Send without SIGPIPE, on every platform.
long send_bytes(int fd, const void* data, size_t size);

// Wakes the link's thread from poll when there is something to do.
class Waker {
public:
    Waker();
    bool valid() const { return static_cast<bool>(read_); }
    int fd() const { return read_.get(); }
    void wake();
    void drain();

private:
    Fd read_, write_;
};

// Seconds on a clock that never goes back. Only differences mean anything.
double steady_seconds();

}  // namespace onlooker::link
