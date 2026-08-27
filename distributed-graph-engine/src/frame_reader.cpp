#include "frame_reader.hpp"

#include <cstring>

namespace pregel::net {

namespace {
// Guards against a corrupt/desynced stream (a bogus length paired with a
// magic-number false-positive), not a real ceiling on legitimate traffic --
// a single Phase 4 worker's CMD_INIT_GRAPH can legitimately carry an entire
// large graph's CSR blob (a lone worker owning ~1M edges is already ~18MB;
// see benchmarks/run_benchmark_suite.py's 1M-edge tier), so this needs to
// stay well above realistic payload sizes, not just "comfortably large".
constexpr std::size_t kMaxPayloadLen = 1024ull * 1024 * 1024; // 1 GiB
}

bool FrameReader::feed_bytes(const std::byte* data, std::size_t len, const FrameHandler& on_frame) {
    buffer_.insert(buffer_.end(), data, data + len);

    for (;;) {
        const int result = try_extract_frame(on_frame);
        if (result == 0) return true; // not enough buffered yet -- wait for more bytes
        if (result < 0) return false; // malformed frame: bad magic or implausible length
        // result == 1: one frame consumed, buffer_ may hold more already -- loop again
    }
}

int FrameReader::try_extract_frame(const FrameHandler& on_frame) {
    if (buffer_.size() < sizeof(WireHeader)) return 0;

    WireHeader header;
    std::memcpy(&header, buffer_.data(), sizeof(header));
    header.decode();

    if (header.magic != PROTOCOL_MAGIC) return -1;
    if (header.payload_len > kMaxPayloadLen) return -1;

    const std::size_t frame_size = sizeof(WireHeader) + header.payload_len;
    if (buffer_.size() < frame_size) return 0;

    const std::byte* payload = buffer_.data() + sizeof(WireHeader);
    on_frame(static_cast<MsgType>(header.msg_type), header.seq_num, payload, header.payload_len);

    buffer_.erase(buffer_.begin(), buffer_.begin() + static_cast<std::ptrdiff_t>(frame_size));
    return 1;
}

} // namespace pregel::net
