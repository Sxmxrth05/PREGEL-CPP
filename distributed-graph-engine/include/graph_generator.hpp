#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "graph.hpp"

namespace pregel::graph {

// Erdos-Renyi G(n, p) random graph, uniform-random positive edge weights in
// [min_weight, max_weight]. The correctness/benchmark workhorse since its
// density is a single tunable knob.
AdjacencyListGraph generate_erdos_renyi(std::size_t num_vertices, double edge_probability,
                                         bool directed, double min_weight, double max_weight,
                                         std::uint32_t seed);

struct SpatialGraph {
    AdjacencyListGraph graph;
    std::vector<double> x;
    std::vector<double> y;
};

// Random 2D points connected to their k nearest neighbors (grid-bucketed
// search, ~O(n) average rather than a brute-force O(n^2) scan), edge weight
// = Euclidean distance. Gives A* an admissible, consistent heuristic since
// straight-line distance never exceeds any real path.
SpatialGraph generate_spatial_graph(std::size_t num_vertices, std::size_t k_nearest,
                                     double area_size, std::uint32_t seed);

// Connects each vertex to k uniformly-random others: O(V*k) to build (vs.
// generate_erdos_renyi's O(V^2), which tests every vertex pair and becomes
// impractical past a few thousand vertices), with a small-world/random-graph
// diameter of O(log V / log k). Originated in tests/test_main.cpp for the
// Phase 4 100,000-vertex verification gate and the Phase 5 straggler test's
// graphs, promoted here since benchmarks/run_benchmark_suite.py (Phase 7)
// needs the same scalability to reach the doc's 10k/100k/1M-edge tiers.
AdjacencyListGraph generate_random_sparse_graph(std::size_t num_vertices, std::size_t avg_degree,
                                                 double min_weight, double max_weight, std::uint32_t seed);

} // namespace pregel::graph
