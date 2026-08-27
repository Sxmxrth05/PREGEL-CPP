#pragma once

#include <cstddef>
#include <limits>
#include <stdexcept>
#include <vector>

namespace pregel::graph {

// Indexed binary min-heap keyed by an external id in [0, capacity). Supports
// O(log n) push/pop_min/decrease_key -- the decrease_key is what lets
// Dijkstra relax a vertex already sitting in the frontier without a full
// O(n) heap rebuild.
class IndexedMinHeap {
public:
    explicit IndexedMinHeap(std::size_t capacity)
        : position_(capacity, kNotPresent), priority_(capacity, 0.0) {}

    bool empty() const { return heap_.empty(); }
    std::size_t size() const { return heap_.size(); }
    bool contains(std::size_t id) const { return position_[id] != kNotPresent; }
    double priority_of(std::size_t id) const { return priority_[id]; }

    void push(std::size_t id, double priority) {
        if (contains(id)) throw std::logic_error("IndexedMinHeap: id already present");
        priority_[id] = priority;
        heap_.push_back(id);
        position_[id] = heap_.size() - 1;
        sift_up(heap_.size() - 1);
    }

    // Lowers id's priority if new_priority is smaller than its current one;
    // silently ignored otherwise, since callers relax edges unconditionally
    // and only some relaxations actually improve the priority.
    void decrease_key(std::size_t id, double new_priority) {
        if (!contains(id) || new_priority >= priority_[id]) return;
        priority_[id] = new_priority;
        sift_up(position_[id]);
    }

    std::size_t pop_min() {
        if (empty()) throw std::logic_error("IndexedMinHeap: pop_min on empty heap");
        std::size_t min_id = heap_.front();
        std::size_t last = heap_.back();
        heap_.pop_back();
        position_[min_id] = kNotPresent;
        if (!heap_.empty()) {
            heap_[0] = last;
            position_[last] = 0;
            sift_down(0);
        }
        return min_id;
    }

private:
    static constexpr std::size_t kNotPresent = std::numeric_limits<std::size_t>::max();

    std::vector<std::size_t> heap_;     // heap_[i] = external id at heap position i
    std::vector<std::size_t> position_; // position_[id] = index in heap_, or kNotPresent
    std::vector<double> priority_;      // priority_[id] = current priority of id

    void swap_nodes(std::size_t i, std::size_t j) {
        std::swap(heap_[i], heap_[j]);
        position_[heap_[i]] = i;
        position_[heap_[j]] = j;
    }

    void sift_up(std::size_t i) {
        while (i > 0) {
            std::size_t parent = (i - 1) / 2;
            if (priority_[heap_[parent]] <= priority_[heap_[i]]) break;
            swap_nodes(i, parent);
            i = parent;
        }
    }

    void sift_down(std::size_t i) {
        const std::size_t n = heap_.size();
        while (true) {
            std::size_t left = 2 * i + 1, right = 2 * i + 2, smallest = i;
            if (left < n && priority_[heap_[left]] < priority_[heap_[smallest]]) smallest = left;
            if (right < n && priority_[heap_[right]] < priority_[heap_[smallest]]) smallest = right;
            if (smallest == i) break;
            swap_nodes(i, smallest);
            i = smallest;
        }
    }
};

} // namespace pregel::graph
