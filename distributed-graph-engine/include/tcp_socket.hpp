#pragma once

#include <sys/types.h>

#include <cstddef>
#include <cstdint>
#include <string>

namespace pregel::net {

// Thin RAII wrapper around a POSIX TCP socket fd, non-blocking by default
// (O_NONBLOCK) -- the master coordinator drives every connection through a
// single epoll loop rather than a blocking read/write per connection.
class TcpSocket {
public:
    TcpSocket() = default;
    explicit TcpSocket(int fd);
    ~TcpSocket();

    TcpSocket(TcpSocket&& other) noexcept;
    TcpSocket& operator=(TcpSocket&& other) noexcept;
    TcpSocket(const TcpSocket&) = delete;
    TcpSocket& operator=(const TcpSocket&) = delete;

    // Binds to 127.0.0.1:port (port 0 == let the OS pick an ephemeral one;
    // read it back with local_port()) and starts listening.
    static TcpSocket listen(std::uint16_t port, int backlog = 16);

    // Blocking connect (used by short-lived worker/client code, not the
    // master's event loop) to 127.0.0.1:port.
    static TcpSocket connect(std::uint16_t port);

    // Non-blocking accept: returns an invalid socket (valid() == false)
    // rather than blocking if no connection is currently pending.
    TcpSocket accept();

    // Non-blocking raw I/O. Returns bytes transferred, 0 on graceful peer
    // close, or -1 (check errno for EAGAIN/EWOULDBLOCK == "try again once
    // epoll says this fd is ready").
    ssize_t send_raw(const void* data, std::size_t len);
    ssize_t recv_raw(void* data, std::size_t len);

    std::uint16_t local_port() const;

    int fd() const { return fd_; }
    bool valid() const { return fd_ >= 0; }

private:
    int fd_ = -1;

    void set_nonblocking();
};

} // namespace pregel::net
