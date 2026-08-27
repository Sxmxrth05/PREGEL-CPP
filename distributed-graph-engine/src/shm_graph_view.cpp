#include "shm_graph_view.hpp"

#include <cstring>

namespace pregel::worker {

std::size_t compute_shm_size(const pregel::graph::AdjacencyListGraph& graph) {
    return sizeof(ShmGraphHeader) + (graph.num_vertices() + 1) * sizeof(std::uint64_t) +
           graph.num_edges() * sizeof(pregel::graph::Edge);
}

void serialize_to_shm(const pregel::graph::AdjacencyListGraph& graph, void* dest) {
    auto* bytes = static_cast<std::byte*>(dest);

    const ShmGraphHeader header{graph.num_vertices(), graph.num_edges()};
    std::memcpy(bytes, &header, sizeof(header));
    bytes += sizeof(header);

    auto* offsets = reinterpret_cast<std::uint64_t*>(bytes);
    std::uint64_t running = 0;
    for (std::size_t v = 0; v <= graph.num_vertices(); ++v) {
        offsets[v] = running;
        if (v < graph.num_vertices()) running += graph.neighbors(v).size();
    }
    bytes += (graph.num_vertices() + 1) * sizeof(std::uint64_t);

    auto* edges = reinterpret_cast<pregel::graph::Edge*>(bytes);
    std::size_t cursor = 0;
    for (std::size_t v = 0; v < graph.num_vertices(); ++v) {
        for (const auto& e : graph.neighbors(v)) edges[cursor++] = e;
    }
}

ShmGraphView::ShmGraphView(const void* base) {
    const auto* bytes = static_cast<const std::byte*>(base);
    header_ = reinterpret_cast<const ShmGraphHeader*>(bytes);
    bytes += sizeof(ShmGraphHeader);
    offsets_ = reinterpret_cast<const std::uint64_t*>(bytes);
    bytes += (header_->num_vertices + 1) * sizeof(std::uint64_t);
    edges_ = reinterpret_cast<const pregel::graph::Edge*>(bytes);
}

std::span<const pregel::graph::Edge> ShmGraphView::neighbors(std::size_t v) const {
    return std::span<const pregel::graph::Edge>(edges_ + offsets_[v], offsets_[v + 1] - offsets_[v]);
}

} // namespace pregel::worker
