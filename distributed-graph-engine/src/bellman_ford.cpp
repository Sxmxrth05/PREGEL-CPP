#include "bellman_ford.hpp"

namespace pregel::algo {

BellmanFordResult bellman_ford(const pregel::graph::IGraph& graph, std::size_t source) {
    const std::size_t n = graph.num_vertices();

    BellmanFordResult result;
    result.distance.assign(n, pregel::graph::kInfinity);
    result.parent.assign(n, -1);
    result.distance[source] = 0.0;

    for (std::size_t iteration = 0; iteration + 1 < n; ++iteration) {
        bool relaxed_any = false;
        for (std::size_t u = 0; u < n; ++u) {
            if (result.distance[u] == pregel::graph::kInfinity) continue;
            for (const auto& edge : graph.neighbors(u)) {
                const double candidate = result.distance[u] + edge.weight;
                if (candidate < result.distance[edge.to]) {
                    result.distance[edge.to] = candidate;
                    result.parent[edge.to] = static_cast<std::int64_t>(u);
                    relaxed_any = true;
                }
            }
        }
        if (!relaxed_any) break; // no vertex voted to continue -- early halt
    }

    for (std::size_t u = 0; u < n && !result.has_negative_cycle; ++u) {
        if (result.distance[u] == pregel::graph::kInfinity) continue;
        for (const auto& edge : graph.neighbors(u)) {
            if (result.distance[u] + edge.weight < result.distance[edge.to]) {
                result.has_negative_cycle = true;
                break;
            }
        }
    }

    return result;
}

} // namespace pregel::algo
