#pragma once

#include <cstddef>
#include <vector>

#include "graph.hpp"

namespace pregel::master {

enum class PartitionScheme { HASH, RANGE };

// Which worker owns `vertex`, given num_vertices/num_workers/scheme. A pure
// function of its inputs -- ownership never needs to be shipped over the
// wire as an explicit table, every node can recompute it locally.
std::size_t owner_of(std::size_t vertex, std::size_t num_vertices, std::size_t num_workers,
                      PartitionScheme scheme);

struct WorkerShard {
    std::size_t worker_id;
    std::vector<std::size_t> owned_vertices; // global ids, ascending

    // Same num_vertices() as the source graph, so a worker can index edges
    // directly by global vertex id with no local<->global remapping -- but
    // only rows for owned_vertices actually have any edges populated.
    pregel::graph::AdjacencyListGraph subgraph;
};

// Splits `graph`'s vertices among num_workers using `scheme` (1D hash or
// contiguous range), and gives each shard the outgoing edges of only the
// vertices it owns.
std::vector<WorkerShard> partition_graph(const pregel::graph::AdjacencyListGraph& graph,
                                          std::size_t num_workers, PartitionScheme scheme);

// Builds a subgraph with the same global vertex-id space as `graph`, whose
// CSR rows are populated only for `owned_vertices`. The building block
// partition_graph uses per-shard, exposed here too since the Phase 5 AI
// agent's boundary migration needs to rebuild a single worker's effective
// subgraph on demand after its owned-vertex set changes at runtime.
pregel::graph::AdjacencyListGraph build_owned_subgraph(const pregel::graph::AdjacencyListGraph& graph,
                                                         const std::vector<std::size_t>& owned_vertices);

} // namespace pregel::master
