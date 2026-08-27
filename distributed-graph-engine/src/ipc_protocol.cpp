#include "ipc_protocol.hpp"

#include <unistd.h>

#include <cerrno>

namespace pregel::worker {

volatile std::sig_atomic_t g_ipc_interrupted = 0;

namespace {

bool write_all(int fd, const void* data, std::size_t len) {
    const auto* bytes = static_cast<const std::byte*>(data);
    std::size_t sent = 0;
    while (sent < len) {
        const ssize_t n = ::write(fd, bytes + sent, len - sent);
        if (n < 0) {
            if (errno == EINTR) {
                if (g_ipc_interrupted) return false;
                continue;
            }
            return false;
        }
        if (n == 0) return false;
        sent += static_cast<std::size_t>(n);
    }
    return true;
}

bool read_all(int fd, void* data, std::size_t len) {
    auto* bytes = static_cast<std::byte*>(data);
    std::size_t got = 0;
    while (got < len) {
        const ssize_t n = ::read(fd, bytes + got, len - got);
        if (n < 0) {
            if (errno == EINTR) {
                if (g_ipc_interrupted) return false;
                continue;
            }
            return false;
        }
        if (n == 0) return false; // peer closed
        got += static_cast<std::size_t>(n);
    }
    return true;
}

} // namespace

bool send_frame(int fd, MsgType type, const void* payload, std::size_t payload_len) {
    FrameHeader header;
    header.type = static_cast<std::uint32_t>(type);
    header.payload_len = static_cast<std::uint32_t>(payload_len);
    if (!write_all(fd, &header, sizeof(header))) return false;
    if (payload_len > 0 && !write_all(fd, payload, payload_len)) return false;
    return true;
}

bool recv_frame(int fd, MsgType& type, std::vector<std::byte>& payload) {
    FrameHeader header;
    if (!read_all(fd, &header, sizeof(header))) return false;
    if (header.magic != FrameHeader{}.magic) return false;

    type = static_cast<MsgType>(header.type);
    payload.resize(header.payload_len);
    if (header.payload_len > 0 && !read_all(fd, payload.data(), header.payload_len)) return false;
    return true;
}

} // namespace pregel::worker
