#include "dijkstra.hpp"

#include <algorithm>

#include "min_heap.hpp"

namespace pregel::algo {

ShortestPathResult dijkstra(const pregel::graph::IGraph& graph, std::size_t source) {
    const std::size_t n = graph.num_vertices();

    ShortestPathResult result;
    result.distance.assign(n, pregel::graph::kInfinity);
    result.parent.assign(n, -1);

    std::vector<bool> settled(n, false);
    pregel::graph::IndexedMinHeap heap(n);

    result.distance[source] = 0.0;
    heap.push(source, 0.0);

    while (!heap.empty()) {
        const std::size_t u = heap.pop_min();
        if (settled[u]) continue;
        settled[u] = true;

        for (const auto& edge : graph.neighbors(u)) {
            if (settled[edge.to]) continue;
            const double candidate = result.distance[u] + edge.weight;
            if (candidate < result.distance[edge.to]) {
                result.distance[edge.to] = candidate;
                result.parent[edge.to] = static_cast<std::int64_t>(u);
                if (heap.contains(edge.to)) {
                    heap.decrease_key(edge.to, candidate);
                } else {
                    heap.push(edge.to, candidate);
                }
            }
        }
    }

    return result;
}

std::vector<std::size_t> reconstruct_path(const ShortestPathResult& result, std::size_t target) {
    std::vector<std::size_t> path;
    if (result.distance[target] == pregel::graph::kInfinity) return path;

    std::int64_t cur = static_cast<std::int64_t>(target);
    while (cur != -1) {
        path.push_back(static_cast<std::size_t>(cur));
        cur = result.parent[cur];
    }
    std::reverse(path.begin(), path.end());
    return path;
}

} // namespace pregel::algo
