#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include "graph.hpp"

namespace pregel::worker {

struct ClusterRunReport {
    std::size_t num_workers = 0;
    bool all_workers_exited_cleanly = false;
    bool all_results_verified = false;
    std::vector<std::string> worker_log; // one line per worker: task count + per-task ok/mismatch
};

// Forks `num_workers` child processes (each running worker_main() in the
// same address space post-fork, no exec), hands each an equal-sized shard
// of independent single-source Dijkstra queries against `graph` (published
// once, shared zero-copy via POSIX shared memory), collects and checksum-
// verifies their results against an in-process Phase 1 baseline, then
// shuts every worker down cleanly and reaps it so none are left as
// zombies. Safe to call repeatedly from the same process (e.g. once per
// test case): installs and restores its own SIGCHLD/SIGINT/SIGTERM
// handlers around the run.
ClusterRunReport run_cluster(const pregel::graph::AdjacencyListGraph& graph,
                              const std::vector<std::size_t>& source_vertices, std::size_t num_workers,
                              std::size_t threads_per_worker);

} // namespace pregel::worker
