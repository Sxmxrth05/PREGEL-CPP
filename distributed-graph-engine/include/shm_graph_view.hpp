#pragma once

#include <cstddef>
#include <cstdint>
#include <span>

#include "graph.hpp"

namespace pregel::worker {

#pragma pack(push, 1)
struct ShmGraphHeader {
    std::uint64_t num_vertices;
    std::uint64_t num_edges;
};
#pragma pack(pop)

// Bytes needed to hold `graph` as header + offsets[V+1] + edges[E].
std::size_t compute_shm_size(const pregel::graph::AdjacencyListGraph& graph);

// Writes graph's CSR arrays into `dest` (must have at least
// compute_shm_size(graph) bytes). Layout: ShmGraphHeader, then (V+1) x
// uint64_t offsets, then E x pregel::graph::Edge.
void serialize_to_shm(const pregel::graph::AdjacencyListGraph& graph, void* dest);

// Zero-copy IGraph view directly over a serialized blob (e.g. mmap'd shared
// memory) -- neighbors() returns spans pointing straight into that memory,
// no per-vertex copy or heap allocation.
class ShmGraphView : public pregel::graph::IGraph {
public:
    explicit ShmGraphView(const void* base);

    std::size_t num_vertices() const override { return header_->num_vertices; }
    std::size_t num_edges() const override { return header_->num_edges; }
    std::span<const pregel::graph::Edge> neighbors(std::size_t v) const override;

private:
    const ShmGraphHeader* header_;
    const std::uint64_t* offsets_;
    const pregel::graph::Edge* edges_;
};

} // namespace pregel::worker
