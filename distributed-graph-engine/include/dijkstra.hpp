#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "graph.hpp"

namespace pregel::algo {

struct ShortestPathResult {
    std::vector<double> distance;
    std::vector<std::int64_t> parent; // -1 = source or unreached
};

// Single-source shortest paths, non-negative weights only. O((V+E) log V)
// via the indexed binary min-heap in min_heap.hpp.
ShortestPathResult dijkstra(const pregel::graph::IGraph& graph, std::size_t source);

// Empty vector if target is unreachable from the result's source.
std::vector<std::size_t> reconstruct_path(const ShortestPathResult& result, std::size_t target);

} // namespace pregel::algo
