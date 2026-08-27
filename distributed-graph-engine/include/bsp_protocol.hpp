#pragma once

#include <cstdint>
#include <limits>

// Application-level payloads carried inside the Phase 3 WireHeader-framed
// messages, specifically for the Pregel-style BSP superstep protocol.
// Every payload here is read/written via memcpy at the call site, never a
// reinterpret_cast-and-dereference of a raw buffer offset -- Phase 2 hit a
// real misaligned-read bug that exact way (see doc_file's own build notes),
// and a payload immediately following a 12-byte WireHeader is not
// naturally 8-byte aligned, so this discipline matters here more than ever.
namespace pregel::master {

enum class AlgorithmMode : std::uint32_t {
    SSSP_EARLY_HALT = 0,      // "distributed Dijkstra": halts once nothing improves; needs non-negative weights
    SSSP_BELLMAN_FORD = 1,    // runs one extra superstep past convergence to detect a negative cycle
    POINT_TO_POINT_ASTAR = 2, // single target; master prunes on f(v) = candidate + heuristic(v)
};

constexpr std::uint64_t kNoTarget = std::numeric_limits<std::uint64_t>::max();

#pragma pack(push, 1)

// CMD_INIT_GRAPH payload prefix. Followed by: owned_vertices_count (uint64)
// + that many uint64 global ids, then a shm_graph_view.hpp-format CSR blob
// (ShmGraphHeader + offsets + edges) for this worker's subgraph -- the
// exact same flat serialization Phase 2 built for shared memory, reused
// here for a TCP payload instead. It's just bytes; the format doesn't care
// which transport carried it.
struct InitGraphHeader {
    std::uint32_t worker_id;
    std::uint32_t checkpoint_interval; // 0 = disabled
    std::uint64_t run_id;              // ties this worker's checkpoint files to one run_distributed_bsp() call

    // Chaos-testing hook for the Phase 5 AI agent's straggler detection: if
    // nonzero, this worker sleeps inject_latency_ms before replying to every
    // CMD_START_SUPERSTEP from inject_latency_from_superstep onward. Carried
    // here (learned from the master, which only knows a connection's final
    // slot after accept()) rather than as a spawn-time parameter, since slot
    // assignment happens at connection order, not fork order.
    std::uint32_t inject_latency_ms;
    std::uint32_t inject_latency_from_superstep;
};

// CMD_START_SUPERSTEP payload prefix. Followed by: update_count (uint32)
// + that many RelaxMessage -- the pending distance updates for vertices
// this worker owns.
struct StartSuperstepHeader {
    std::uint32_t superstep_id;
    std::uint32_t update_count;
};

// A single relaxation: "target_vertex has candidate distance `distance`,
// arrived via sender_vertex" (sender kept for path reconstruction/logging).
struct RelaxMessage {
    std::uint64_t target_vertex;
    std::uint64_t sender_vertex;
    double distance;
};

// MSG_VERTEX_DATA_BULK payload prefix (worker -> master): the relaxations
// this worker produced this superstep. Followed by message_count x RelaxMessage.
struct RelaxBatchHeader {
    std::uint32_t message_count;
};

// NOTIFY_BARRIER_REACH payload (worker -> master).
struct BarrierReachPayload {
    std::uint32_t superstep_id;
    std::uint32_t relaxations_emitted;
};

// CMD_CHECKPOINT_SAVE / NOTIFY_CHECKPOINT_ACK payload.
struct CheckpointPayload {
    std::uint32_t superstep_id;
};

#pragma pack(pop)

} // namespace pregel::master
