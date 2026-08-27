#pragma once

#include <cstddef>
#include <functional>
#include <vector>

#include "protocol.hpp"

namespace pregel::net {

// Accumulates bytes handed to it via feed_bytes() -- typically the raw
// output of successive non-blocking recv() calls on one TCP connection --
// into complete WireHeader+payload frames, and dispatches each one to
// on_frame as soon as it's fully buffered. Handles a frame split across
// any number of feed_bytes() calls at any byte boundary, header or
// payload, which is the actual point of a length-prefixed reader: TCP is a
// byte stream, not a message stream, so "one recv() == one frame" is not
// something the protocol can assume.
//
// Deliberately takes raw bytes rather than an fd so it's unit-testable
// without a real socket; the epoll loop's TCP read callback is the thing
// that owns a socket and forwards its recv() output here.
class FrameReader {
public:
    using FrameHandler = std::function<void(MsgType type, std::uint32_t seq_num,
                                             const std::byte* payload, std::size_t payload_len)>;

    // Returns false if a frame with a bad magic number or an implausibly
    // large payload_len was encountered (stream desync or corruption) --
    // the caller should treat that as a fatal connection error.
    bool feed_bytes(const std::byte* data, std::size_t len, const FrameHandler& on_frame);

private:
    std::vector<std::byte> buffer_;

    // Consumes at most one frame's worth of bytes from the front of
    // buffer_. Returns 1 if a frame was extracted and dispatched, 0 if not
    // enough bytes are buffered yet, -1 on a malformed frame.
    int try_extract_frame(const FrameHandler& on_frame);
};

} // namespace pregel::net
