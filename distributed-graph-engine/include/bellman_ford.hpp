#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "graph.hpp"

namespace pregel::algo {

struct BellmanFordResult {
    std::vector<double> distance;
    std::vector<std::int64_t> parent; // -1 = source or unreached
    bool has_negative_cycle = false;
};

// Single-source shortest paths, handles negative weights. O(V*E). Runs
// |V|-1 relaxation passes, then one more to detect a negative cycle
// reachable from source (mirrors the distributed BSP halting invariant:
// messages still emitted at superstep |V| mean a negative cycle exists).
BellmanFordResult bellman_ford(const pregel::graph::IGraph& graph, std::size_t source);

} // namespace pregel::algo
