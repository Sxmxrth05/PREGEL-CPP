#pragma once

#include <csignal>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace pregel::worker {

enum class MsgType : std::uint32_t {
    kInitShard = 1,
    kTaskBatch = 2,
    kTaskResults = 3,
    kShutdown = 4,
    kShutdownAck = 5,
};

#pragma pack(push, 1)
struct FrameHeader {
    std::uint32_t magic = 0x50475732; // "PGW2" -- Phase 2 local IPC framing
    std::uint32_t type = 0;
    std::uint32_t payload_len = 0;
};

struct InitShardPayload {
    char shm_name[64];
    std::uint64_t shm_size;
};

struct TaskBatchHeader {
    std::uint32_t task_count;
    std::uint32_t reserved = 0; // pads header to 8 bytes so source_vertex_ids[] below starts aligned
    // followed by task_count x uint64_t source_vertex_ids
};

struct TaskResult {
    std::uint64_t source_vertex_id;
    double distance_checksum; // sum of every finite distance found
    std::uint64_t reachable_count;
    double elapsed_ms;
};

struct TaskResultsHeader {
    std::uint32_t result_count;
    std::uint32_t reserved = 0; // pads header to 8 bytes so TaskResult[] below starts aligned
    // followed by result_count x TaskResult
};
#pragma pack(pop)

// Set by a SIGINT/SIGTERM/SIGCHLD handler (see cluster.cpp's SignalGuard) to
// abort an in-flight blocking read/write instead of hanging on a peer that
// just died. Async-signal-safe: a plain sig_atomic_t write/read.
extern volatile std::sig_atomic_t g_ipc_interrupted;

// Host-byte-order framing -- this channel never leaves the local machine
// (Phase 3 introduces the network-byte-order wire protocol for real TCP/UDP
// transport). Both loop internally over partial reads/writes and short
// socket buffers; return false on EOF, a hard error, or g_ipc_interrupted.
bool send_frame(int fd, MsgType type, const void* payload, std::size_t payload_len);
bool recv_frame(int fd, MsgType& type, std::vector<std::byte>& payload);

} // namespace pregel::worker
