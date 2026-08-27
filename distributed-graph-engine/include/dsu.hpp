#pragma once

#include <cstddef>
#include <numeric>
#include <utility>
#include <vector>

namespace pregel::graph {

// Disjoint Set Union with path halving + union by rank.
class DisjointSetUnion {
public:
    explicit DisjointSetUnion(std::size_t n)
        : parent_(n), rank_(n, 0), component_count_(n) {
        std::iota(parent_.begin(), parent_.end(), std::size_t{0});
    }

    std::size_t find(std::size_t x) {
        while (parent_[x] != x) {
            parent_[x] = parent_[parent_[x]]; // path halving
            x = parent_[x];
        }
        return x;
    }

    bool unite(std::size_t a, std::size_t b) {
        a = find(a);
        b = find(b);
        if (a == b) return false;
        if (rank_[a] < rank_[b]) std::swap(a, b);
        parent_[b] = a;
        if (rank_[a] == rank_[b]) ++rank_[a];
        --component_count_;
        return true;
    }

    bool connected(std::size_t a, std::size_t b) { return find(a) == find(b); }
    std::size_t component_count() const { return component_count_; }
    std::size_t size() const { return parent_.size(); }

private:
    std::vector<std::size_t> parent_;
    std::vector<std::size_t> rank_;
    std::size_t component_count_;
};

} // namespace pregel::graph
