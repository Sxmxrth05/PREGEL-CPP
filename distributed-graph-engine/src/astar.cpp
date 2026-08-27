#include "astar.hpp"

#include <algorithm>
#include <cmath>

#include "min_heap.hpp"

namespace pregel::algo {

AStarResult astar(const pregel::graph::IGraph& graph, std::size_t source, std::size_t target,
                   const Heuristic& heuristic) {
    const std::size_t n = graph.num_vertices();

    AStarResult result;
    std::vector<double> g_score(n, pregel::graph::kInfinity);
    std::vector<std::int64_t> parent(n, -1);
    std::vector<bool> closed(n, false);

    pregel::graph::IndexedMinHeap open(n);
    g_score[source] = 0.0;
    open.push(source, heuristic(source));

    while (!open.empty()) {
        const std::size_t u = open.pop_min();
        if (closed[u]) continue;
        closed[u] = true;
        ++result.nodes_expanded;

        if (u == target) {
            result.found = true;
            result.distance = g_score[u];

            std::vector<std::size_t> path;
            std::int64_t cur = static_cast<std::int64_t>(u);
            while (cur != -1) {
                path.push_back(static_cast<std::size_t>(cur));
                cur = parent[cur];
            }
            std::reverse(path.begin(), path.end());
            result.path = std::move(path);
            return result;
        }

        for (const auto& edge : graph.neighbors(u)) {
            if (closed[edge.to]) continue;
            const double candidate = g_score[u] + edge.weight;
            if (candidate < g_score[edge.to]) {
                g_score[edge.to] = candidate;
                parent[edge.to] = static_cast<std::int64_t>(u);
                const double f = candidate + heuristic(edge.to);
                if (open.contains(edge.to)) {
                    open.decrease_key(edge.to, f);
                } else {
                    open.push(edge.to, f);
                }
            }
        }
    }

    return result; // found == false: target unreachable
}

Heuristic euclidean_heuristic(const std::vector<double>& x, const std::vector<double>& y,
                               std::size_t target) {
    const double tx = x[target], ty = y[target];
    return [&x, &y, tx, ty](std::size_t v) {
        const double dx = x[v] - tx, dy = y[v] - ty;
        return std::sqrt(dx * dx + dy * dy);
    };
}

} // namespace pregel::algo
