#include "pmr_arena.hpp"

namespace pregel::worker {

MessageArena::MessageArena(std::size_t buffer_bytes)
    : buffer_(buffer_bytes), resource_(buffer_.data(), buffer_.size()) {}

std::pmr::polymorphic_allocator<std::byte> MessageArena::allocator() {
    return std::pmr::polymorphic_allocator<std::byte>(&resource_);
}

void MessageArena::reset() { resource_.release(); }

} // namespace pregel::worker
