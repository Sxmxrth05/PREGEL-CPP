#include "partitioner.hpp"

#include <algorithm>
#include <functional>

namespace pregel::master {

std::size_t owner_of(std::size_t vertex, std::size_t num_vertices, std::size_t num_workers,
                      PartitionScheme scheme) {
    if (scheme == PartitionScheme::HASH) {
        return std::hash<std::size_t>{}(vertex) % num_workers;
    }
    // RANGE: contiguous blocks of ceil(num_vertices / num_workers) vertices each.
    const std::size_t block = (num_vertices + num_workers - 1) / num_workers;
    return std::min(vertex / block, num_workers - 1);
}

pregel::graph::AdjacencyListGraph build_owned_subgraph(const pregel::graph::AdjacencyListGraph& graph,
                                                         const std::vector<std::size_t>& owned_vertices) {
    pregel::graph::AdjacencyListGraph sub(graph.num_vertices(), /*directed=*/true);
    for (std::size_t v : owned_vertices) {
        for (const auto& e : graph.neighbors(v)) {
            sub.add_edge(v, e.to, e.weight);
        }
    }
    sub.finalize();
    return sub;
}

std::vector<WorkerShard> partition_graph(const pregel::graph::AdjacencyListGraph& graph,
                                          std::size_t num_workers, PartitionScheme scheme) {
    const std::size_t n = graph.num_vertices();

    std::vector<std::vector<std::size_t>> owned(num_workers);
    for (std::size_t v = 0; v < n; ++v) {
        owned[owner_of(v, n, num_workers, scheme)].push_back(v);
    }

    std::vector<WorkerShard> shards;
    shards.reserve(num_workers);
    for (std::size_t w = 0; w < num_workers; ++w) {
        shards.push_back(WorkerShard{w, owned[w], build_owned_subgraph(graph, owned[w])});
    }
    return shards;
}

} // namespace pregel::master
