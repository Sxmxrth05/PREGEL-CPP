#pragma once

#include <sys/types.h>

#include <cstddef>
#include <cstdint>
#include <optional>

namespace pregel::net {

// RAII UDP socket, non-blocking. This is the telemetry plane: best-effort,
// loss-tolerant, no framing or retransmission -- the point of using UDP
// here at all is that a dropped heartbeat is fine and cheap, unlike a
// dropped control-plane TCP message.
class UdpSocket {
public:
    UdpSocket() = default;
    ~UdpSocket();
    UdpSocket(UdpSocket&& other) noexcept;
    UdpSocket& operator=(UdpSocket&& other) noexcept;
    UdpSocket(const UdpSocket&) = delete;
    UdpSocket& operator=(const UdpSocket&) = delete;

    // Binds to 127.0.0.1:port (port 0 == ephemeral; read back with local_port()).
    static UdpSocket bind(std::uint16_t port);

    ssize_t send_to(const void* data, std::size_t len, std::uint16_t dest_port);

    // Returns nullopt if nothing is currently pending (EAGAIN); otherwise
    // the byte count received and the sender's port via sender_port_out.
    std::optional<std::size_t> recv_from(void* data, std::size_t max_len,
                                          std::uint16_t& sender_port_out);

    std::uint16_t local_port() const;
    int fd() const { return fd_; }
    bool valid() const { return fd_ >= 0; }

private:
    explicit UdpSocket(int fd);
    int fd_ = -1;
};

} // namespace pregel::net
