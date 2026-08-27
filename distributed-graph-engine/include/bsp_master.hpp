#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "agent_protocol.hpp"
#include "bsp_protocol.hpp"
#include "chaos_network.hpp"
#include "graph.hpp"
#include "partitioner.hpp"

namespace pregel::master {

struct BspConfig {
    std::size_t num_workers = 4;
    PartitionScheme scheme = PartitionScheme::HASH;
    AlgorithmMode algorithm = AlgorithmMode::SSSP_EARLY_HALT;
    std::size_t source = 0;

    std::optional<std::size_t> target;             // required for POINT_TO_POINT_ASTAR
    const std::vector<double>* x_coords = nullptr;  // required for POINT_TO_POINT_ASTAR
    const std::vector<double>* y_coords = nullptr;  // (Euclidean heuristic to target)

    std::size_t checkpoint_interval = 0; // supersteps between checkpoints; 0 disables checkpointing
    std::size_t max_supersteps = 200000; // safety cap
    pregel::net::ChaosProfile heartbeat_chaos; // applied to every worker's UDP heartbeats

    // Test/demo hook exercising Step 4.4's crash-recovery path: SIGKILL the
    // worker holding this shard right after it reports the barrier for
    // `kill_at_superstep`.
    std::optional<std::size_t> kill_worker_slot;
    std::size_t kill_at_superstep = 0;

    // --- Phase 5: deterministic AI control-plane agent -----------------
    // Decision matrix per doc_file/technicalrequirment.md Section 6.2.
    bool enable_ai_agent = true;
    double ewma_alpha = 0.3;                     // TRD Section 6.1: L_bar_t = alpha*L_t + (1-alpha)*L_bar_{t-1}
    double straggler_sigma_multiplier = 2.0;      // trigger when ewma > cluster_mean + k*cluster_stddev
    std::size_t straggler_consecutive_supersteps = 3;
    std::size_t max_queue_depth = 5000;           // "MAX_QUEUE" in the congestion trigger
    double congestion_queue_ratio = 0.85;
    double loss_spike_threshold = 0.15;

    // Chaos-testing hook exercising the straggler->migration path: this
    // worker sleeps inject_latency_ms per superstep from
    // inject_latency_from_superstep onward.
    std::optional<std::size_t> inject_latency_worker_slot;
    std::uint32_t inject_latency_ms = 0;
    std::size_t inject_latency_from_superstep = 0;
};

struct BspRunReport {
    bool converged = false;
    bool has_negative_cycle = false;
    std::size_t total_supersteps = 0;
    std::vector<double> distance; // full-graph result, gathered at the master throughout the run
    bool recovery_occurred = false;
    std::size_t recovery_rollback_superstep = 0;

    // Phase 5: every decision the agent made (including NO_ACTION-adjacent
    // no-ops are simply omitted -- only real actions are recorded), plus the
    // matching structured JSON audit lines per technicalrequirment.md 6.3.
    std::vector<AgentAction> actions_taken;
    std::vector<std::string> audit_log;
};

// Forks config.num_workers real worker processes (bsp_worker_main, no
// exec) and runs the Pregel-style superstep barrier as a star topology:
// every worker only ever talks to the master, never to each other. The
// master centralizes BULK_MESSAGE_EMIT routing and the HALT_CHECK decision
// (COMPUTE_LOCAL happens inside each worker) -- see bsp_master.cpp's top
// comment for the reasoning. Handles checkpointing to disk every
// checkpoint_interval supersteps, and recovers a run whose worker goes
// silent by rolling the whole cluster back to the last checkpoint and
// resuming with a freshly spawned replacement for that shard.
BspRunReport run_distributed_bsp(const pregel::graph::AdjacencyListGraph& graph, const BspConfig& config);

} // namespace pregel::master
