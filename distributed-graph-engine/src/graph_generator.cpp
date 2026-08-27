#include "graph_generator.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <map>
#include <random>

namespace pregel::graph {

AdjacencyListGraph generate_erdos_renyi(std::size_t n, double p, bool directed, double min_weight,
                                         double max_weight, std::uint32_t seed) {
    std::mt19937 rng(seed);
    std::bernoulli_distribution edge_dist(p);
    std::uniform_real_distribution<double> weight_dist(min_weight, max_weight);

    AdjacencyListGraph result(n, directed);
    for (std::size_t u = 0; u < n; ++u) {
        for (std::size_t v = 0; v < n; ++v) {
            if (u == v) continue;
            if (!directed && v < u) continue; // undirected: test each unordered pair once
            if (edge_dist(rng)) {
                result.add_edge(u, v, weight_dist(rng));
            }
        }
    }
    result.finalize();
    return result;
}

SpatialGraph generate_spatial_graph(std::size_t n, std::size_t k, double area_size,
                                     std::uint32_t seed) {
    std::mt19937 rng(seed);
    std::uniform_real_distribution<double> coord_dist(0.0, area_size);

    std::vector<double> x(n), y(n);
    for (auto& v : x) v = coord_dist(rng);
    for (auto& v : y) v = coord_dist(rng);

    // Uniform grid bucketing keeps k-NN queries near O(1) average instead of
    // the O(n) per-point scan a brute-force search needs.
    const double cell_size = area_size / std::max(1.0, std::sqrt(static_cast<double>(n)));
    auto cell_of = [&](std::size_t i) {
        return std::pair<long long, long long>(static_cast<long long>(x[i] / cell_size),
                                                static_cast<long long>(y[i] / cell_size));
    };

    std::map<std::pair<long long, long long>, std::vector<std::size_t>> grid;
    for (std::size_t i = 0; i < n; ++i) grid[cell_of(i)].push_back(i);

    AdjacencyListGraph graph(n, /*directed=*/true);

    for (std::size_t i = 0; i < n; ++i) {
        const auto [cx, cy] = cell_of(i);
        std::vector<std::pair<double, std::size_t>> candidates;

        long long ring = 0;
        const long long max_ring = static_cast<long long>(area_size / cell_size) + 2;
        while (candidates.size() < k + 1 && ring <= max_ring) {
            for (long long dx = -ring; dx <= ring; ++dx) {
                for (long long dy = -ring; dy <= ring; ++dy) {
                    if (std::max(std::llabs(dx), std::llabs(dy)) != ring) continue; // ring border only
                    const auto it = grid.find({cx + dx, cy + dy});
                    if (it == grid.end()) continue;
                    for (std::size_t j : it->second) {
                        if (j == i) continue;
                        const double ddx = x[i] - x[j], ddy = y[i] - y[j];
                        candidates.emplace_back(std::sqrt(ddx * ddx + ddy * ddy), j);
                    }
                }
            }
            ++ring;
        }

        std::sort(candidates.begin(), candidates.end());
        const std::size_t connect_count = std::min(k, candidates.size());
        for (std::size_t idx = 0; idx < connect_count; ++idx) {
            graph.add_edge(i, candidates[idx].second, candidates[idx].first);
        }
    }

    graph.finalize();
    return SpatialGraph{std::move(graph), std::move(x), std::move(y)};
}

AdjacencyListGraph generate_random_sparse_graph(std::size_t n, std::size_t avg_degree, double min_weight,
                                                 double max_weight, std::uint32_t seed) {
    std::mt19937 rng(seed);
    std::uniform_int_distribution<std::size_t> vertex_dist(0, n - 1);
    std::uniform_real_distribution<double> weight_dist(min_weight, max_weight);

    AdjacencyListGraph graph(n, /*directed=*/true);
    for (std::size_t v = 0; v < n; ++v) {
        for (std::size_t i = 0; i < avg_degree; ++i) {
            const std::size_t u = vertex_dist(rng);
            if (u == v) continue;
            graph.add_edge(v, u, weight_dist(rng));
        }
    }
    graph.finalize();
    return graph;
}

} // namespace pregel::graph
