#include "udp_socket.hpp"

#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cerrno>
#include <stdexcept>

namespace pregel::net {

UdpSocket::UdpSocket(int fd) : fd_(fd) {}

UdpSocket::~UdpSocket() {
    if (fd_ >= 0) close(fd_);
}

UdpSocket::UdpSocket(UdpSocket&& other) noexcept : fd_(other.fd_) { other.fd_ = -1; }

UdpSocket& UdpSocket::operator=(UdpSocket&& other) noexcept {
    if (this != &other) {
        if (fd_ >= 0) close(fd_);
        fd_ = other.fd_;
        other.fd_ = -1;
    }
    return *this;
}

UdpSocket UdpSocket::bind(std::uint16_t port) {
    const int fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0) throw std::runtime_error("UdpSocket::bind: socket() failed");

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    addr.sin_addr.s_addr = inet_addr("127.0.0.1");

    if (::bind(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
        close(fd);
        throw std::runtime_error("UdpSocket::bind: bind() failed");
    }

    const int flags = fcntl(fd, F_GETFL, 0);
    fcntl(fd, F_SETFL, flags | O_NONBLOCK);

    return UdpSocket(fd);
}

ssize_t UdpSocket::send_to(const void* data, std::size_t len, std::uint16_t dest_port) {
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(dest_port);
    addr.sin_addr.s_addr = inet_addr("127.0.0.1");
    return ::sendto(fd_, data, len, 0, reinterpret_cast<sockaddr*>(&addr), sizeof(addr));
}

std::optional<std::size_t> UdpSocket::recv_from(void* data, std::size_t max_len,
                                                 std::uint16_t& sender_port_out) {
    sockaddr_in addr{};
    socklen_t addr_len = sizeof(addr);
    const ssize_t n =
        ::recvfrom(fd_, data, max_len, 0, reinterpret_cast<sockaddr*>(&addr), &addr_len);
    if (n < 0) {
        if (errno == EAGAIN || errno == EWOULDBLOCK) return std::nullopt;
        return std::nullopt; // treat other transient errors the same for this best-effort channel
    }
    sender_port_out = ntohs(addr.sin_port);
    return static_cast<std::size_t>(n);
}

std::uint16_t UdpSocket::local_port() const {
    sockaddr_in addr{};
    socklen_t addr_len = sizeof(addr);
    getsockname(fd_, reinterpret_cast<sockaddr*>(&addr), &addr_len);
    return ntohs(addr.sin_port);
}

} // namespace pregel::net
