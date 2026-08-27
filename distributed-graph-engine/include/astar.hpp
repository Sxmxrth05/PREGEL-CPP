#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <vector>

#include "graph.hpp"

namespace pregel::algo {

struct AStarResult {
    bool found = false;
    double distance = pregel::graph::kInfinity;
    std::vector<std::size_t> path;
    std::size_t nodes_expanded = 0;
};

// vertex id -> admissible estimate of remaining distance to the target.
using Heuristic = std::function<double(std::size_t)>;

// Point-to-point shortest path with a heuristic-guided frontier. Requires an
// admissible (never-overestimating), consistent heuristic -- euclidean_heuristic
// below satisfies both for spatial graphs, since straight-line distance never
// exceeds any real path.
AStarResult astar(const pregel::graph::IGraph& graph, std::size_t source, std::size_t target,
                   const Heuristic& heuristic);

// The returned heuristic holds references into x/y, which must outlive it.
Heuristic euclidean_heuristic(const std::vector<double>& x, const std::vector<double>& y,
                               std::size_t target);

} // namespace pregel::algo
