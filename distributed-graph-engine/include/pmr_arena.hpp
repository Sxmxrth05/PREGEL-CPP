#pragma once

#include <cstddef>
#include <memory_resource>
#include <vector>

namespace pregel::worker {

// Fixed backing buffer + std::pmr::monotonic_buffer_resource: batch-scoped
// allocations (a worker's per-task-batch result buffer, e.g.) come from one
// contiguous arena and are released in O(1) via reset() instead of freeing
// each allocation individually -- meant to be reset once per compute pass.
class MessageArena {
public:
    explicit MessageArena(std::size_t buffer_bytes);

    std::pmr::polymorphic_allocator<std::byte> allocator();
    void reset(); // O(1): reclaims every allocation made since construction/last reset

private:
    std::vector<std::byte> buffer_;
    std::pmr::monotonic_buffer_resource resource_;
};

} // namespace pregel::worker
