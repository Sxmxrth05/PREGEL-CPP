#include "tcp_socket.hpp"

#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cstring>
#include <stdexcept>
#include <utility>

namespace pregel::net {

TcpSocket::TcpSocket(int fd) : fd_(fd) {}

TcpSocket::~TcpSocket() {
    if (fd_ >= 0) close(fd_);
}

TcpSocket::TcpSocket(TcpSocket&& other) noexcept : fd_(other.fd_) { other.fd_ = -1; }

TcpSocket& TcpSocket::operator=(TcpSocket&& other) noexcept {
    if (this != &other) {
        if (fd_ >= 0) close(fd_);
        fd_ = other.fd_;
        other.fd_ = -1;
    }
    return *this;
}

void TcpSocket::set_nonblocking() {
    const int flags = fcntl(fd_, F_GETFL, 0);
    fcntl(fd_, F_SETFL, flags | O_NONBLOCK);
}

TcpSocket TcpSocket::listen(std::uint16_t port, int backlog) {
    const int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) throw std::runtime_error("TcpSocket::listen: socket() failed");

    const int reuse = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    addr.sin_addr.s_addr = inet_addr("127.0.0.1");

    if (bind(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
        close(fd);
        throw std::runtime_error("TcpSocket::listen: bind() failed");
    }
    if (::listen(fd, backlog) != 0) {
        close(fd);
        throw std::runtime_error("TcpSocket::listen: listen() failed");
    }

    TcpSocket sock(fd);
    sock.set_nonblocking();
    return sock;
}

TcpSocket TcpSocket::connect(std::uint16_t port) {
    const int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) throw std::runtime_error("TcpSocket::connect: socket() failed");

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    addr.sin_addr.s_addr = inet_addr("127.0.0.1");

    if (::connect(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
        close(fd);
        throw std::runtime_error("TcpSocket::connect: connect() failed");
    }

    return TcpSocket(fd);
}

TcpSocket TcpSocket::accept() {
    const int client_fd = ::accept(fd_, nullptr, nullptr);
    if (client_fd < 0) return TcpSocket(); // EAGAIN/EWOULDBLOCK: nothing pending

    TcpSocket sock(client_fd);
    sock.set_nonblocking(); // accepted fds don't inherit the listener's O_NONBLOCK on Linux
    return sock;
}

ssize_t TcpSocket::send_raw(const void* data, std::size_t len) { return ::send(fd_, data, len, 0); }

ssize_t TcpSocket::recv_raw(void* data, std::size_t len) { return ::recv(fd_, data, len, 0); }

std::uint16_t TcpSocket::local_port() const {
    sockaddr_in addr{};
    socklen_t addr_len = sizeof(addr);
    getsockname(fd_, reinterpret_cast<sockaddr*>(&addr), &addr_len);
    return ntohs(addr.sin_port);
}

} // namespace pregel::net
