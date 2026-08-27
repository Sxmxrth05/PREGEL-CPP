#pragma once

#include <cstddef>
#include <limits>
#include <span>
#include <tuple>
#include <vector>

namespace pregel::graph {

constexpr double kInfinity = std::numeric_limits<double>::infinity();

struct Edge {
    std::size_t to;
    double weight;
};

class IGraph {
public:
    virtual ~IGraph() = default;
    virtual std::size_t num_vertices() const = 0;
    virtual std::size_t num_edges() const = 0;
    virtual std::span<const Edge> neighbors(std::size_t v) const = 0;
};

// Compressed Sparse Row adjacency list: two flat arrays (offsets_ + edges_)
// with no per-vertex heap allocation, so the whole graph is one contiguous,
// mmap-able blob. Edges are staged via add_edge() and only materialized into
// the CSR arrays on finalize() -- neighbors() is unusable before that.
class AdjacencyListGraph : public IGraph {
public:
    explicit AdjacencyListGraph(std::size_t num_vertices, bool directed = true);

    void add_edge(std::size_t from, std::size_t to, double weight);
    void finalize();

    std::size_t num_vertices() const override { return num_vertices_; }
    std::size_t num_edges() const override { return edges_.size(); }
    std::span<const Edge> neighbors(std::size_t v) const override;

    bool directed() const { return directed_; }
    bool is_finalized() const { return finalized_; }

private:
    std::size_t num_vertices_;
    bool directed_;
    bool finalized_ = false;

    std::vector<std::tuple<std::size_t, std::size_t, double>> staged_edges_;
    std::vector<std::size_t> offsets_; // size num_vertices_ + 1
    std::vector<Edge> edges_;          // flat CSR edge array
};

// Dense adjacency matrix -- O(V^2) space. Exists purely as the naive-storage
// comparison point against the CSR adjacency list in benchmarks, not for
// large graphs.
class AdjacencyMatrixGraph : public IGraph {
public:
    explicit AdjacencyMatrixGraph(std::size_t num_vertices, bool directed = true);

    void add_edge(std::size_t from, std::size_t to, double weight);

    std::size_t num_vertices() const override { return num_vertices_; }
    std::size_t num_edges() const override { return edge_count_; }
    std::span<const Edge> neighbors(std::size_t v) const override;

private:
    std::size_t num_vertices_;
    bool directed_;
    std::size_t edge_count_ = 0;
    std::vector<std::vector<double>> matrix_; // kInfinity == no edge

    // neighbors() has no native adjacency form to return a view into, so it
    // materializes into this scratch buffer; the returned span stays valid
    // only until the next neighbors() call on this instance.
    mutable std::vector<Edge> neighbor_scratch_;
};

} // namespace pregel::graph
