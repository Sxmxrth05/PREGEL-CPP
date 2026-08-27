#include "graph.hpp"

#include <stdexcept>

namespace pregel::graph {

AdjacencyListGraph::AdjacencyListGraph(std::size_t num_vertices, bool directed)
    : num_vertices_(num_vertices), directed_(directed) {}

void AdjacencyListGraph::add_edge(std::size_t from, std::size_t to, double weight) {
    if (finalized_) {
        throw std::logic_error("AdjacencyListGraph: cannot add_edge after finalize()");
    }
    staged_edges_.emplace_back(from, to, weight);
    if (!directed_) {
        staged_edges_.emplace_back(to, from, weight);
    }
}

void AdjacencyListGraph::finalize() {
    if (finalized_) return;

    std::vector<std::size_t> degree(num_vertices_, 0);
    for (const auto& [from, to, weight] : staged_edges_) {
        ++degree[from];
    }

    offsets_.assign(num_vertices_ + 1, 0);
    for (std::size_t v = 0; v < num_vertices_; ++v) {
        offsets_[v + 1] = offsets_[v] + degree[v];
    }

    edges_.resize(staged_edges_.size());
    std::vector<std::size_t> cursor(offsets_.begin(), offsets_.end() - 1);
    for (const auto& [from, to, weight] : staged_edges_) {
        edges_[cursor[from]++] = Edge{to, weight};
    }

    staged_edges_.clear();
    staged_edges_.shrink_to_fit();
    finalized_ = true;
}

std::span<const Edge> AdjacencyListGraph::neighbors(std::size_t v) const {
    if (!finalized_) {
        throw std::logic_error("AdjacencyListGraph: neighbors() called before finalize()");
    }
    return std::span<const Edge>(edges_.data() + offsets_[v], offsets_[v + 1] - offsets_[v]);
}

AdjacencyMatrixGraph::AdjacencyMatrixGraph(std::size_t num_vertices, bool directed)
    : num_vertices_(num_vertices),
      directed_(directed),
      matrix_(num_vertices, std::vector<double>(num_vertices, kInfinity)) {}

void AdjacencyMatrixGraph::add_edge(std::size_t from, std::size_t to, double weight) {
    if (matrix_[from][to] == kInfinity) ++edge_count_;
    matrix_[from][to] = weight;
    if (!directed_) {
        if (matrix_[to][from] == kInfinity) ++edge_count_;
        matrix_[to][from] = weight;
    }
}

std::span<const Edge> AdjacencyMatrixGraph::neighbors(std::size_t v) const {
    neighbor_scratch_.clear();
    for (std::size_t u = 0; u < num_vertices_; ++u) {
        if (matrix_[v][u] != kInfinity) {
            neighbor_scratch_.push_back(Edge{u, matrix_[v][u]});
        }
    }
    return neighbor_scratch_;
}

} // namespace pregel::graph
