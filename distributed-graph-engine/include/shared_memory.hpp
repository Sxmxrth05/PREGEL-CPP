#pragma once

#include <cstddef>
#include <string>

namespace pregel::worker {

// RAII wrapper around POSIX shm_open/mmap. The creator (owning == true)
// unlinks the shared-memory object on destruction; a process that only
// opens an existing segment (owning == false, e.g. a worker mapping a
// shard the master published) just unmaps, leaving the owner to clean up.
class SharedMemoryRegion {
public:
    static SharedMemoryRegion create(const std::string& name, std::size_t size);
    static SharedMemoryRegion open_existing(const std::string& name, std::size_t size);

    ~SharedMemoryRegion();
    SharedMemoryRegion(SharedMemoryRegion&& other) noexcept;
    SharedMemoryRegion& operator=(SharedMemoryRegion&& other) noexcept;
    SharedMemoryRegion(const SharedMemoryRegion&) = delete;
    SharedMemoryRegion& operator=(const SharedMemoryRegion&) = delete;

    void* data() const { return data_; }
    std::size_t size() const { return size_; }

private:
    SharedMemoryRegion(void* data, std::size_t size, std::string name, bool owning);

    void* data_ = nullptr;
    std::size_t size_ = 0;
    std::string name_;
    bool owning_ = false;
};

} // namespace pregel::worker
