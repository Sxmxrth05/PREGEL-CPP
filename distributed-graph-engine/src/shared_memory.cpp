#include "shared_memory.hpp"

#include <fcntl.h>
#include <sys/mman.h>
#include <unistd.h>

#include <stdexcept>
#include <utility>

namespace pregel::worker {

SharedMemoryRegion::SharedMemoryRegion(void* data, std::size_t size, std::string name, bool owning)
    : data_(data), size_(size), name_(std::move(name)), owning_(owning) {}

SharedMemoryRegion SharedMemoryRegion::create(const std::string& name, std::size_t size) {
    const int fd = shm_open(name.c_str(), O_CREAT | O_RDWR | O_EXCL, 0600);
    if (fd < 0) throw std::runtime_error("shm_open (create) failed for " + name);

    if (ftruncate(fd, static_cast<off_t>(size)) != 0) {
        close(fd);
        shm_unlink(name.c_str());
        throw std::runtime_error("ftruncate failed for " + name);
    }

    void* addr = mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    close(fd); // mapping keeps the underlying object referenced; the fd itself isn't needed after mmap
    if (addr == MAP_FAILED) {
        shm_unlink(name.c_str());
        throw std::runtime_error("mmap (create) failed for " + name);
    }

    return SharedMemoryRegion(addr, size, name, /*owning=*/true);
}

SharedMemoryRegion SharedMemoryRegion::open_existing(const std::string& name, std::size_t size) {
    const int fd = shm_open(name.c_str(), O_RDWR, 0600);
    if (fd < 0) throw std::runtime_error("shm_open (open) failed for " + name);

    void* addr = mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    close(fd);
    if (addr == MAP_FAILED) throw std::runtime_error("mmap (open) failed for " + name);

    return SharedMemoryRegion(addr, size, name, /*owning=*/false);
}

SharedMemoryRegion::~SharedMemoryRegion() {
    if (data_) munmap(data_, size_);
    if (owning_ && !name_.empty()) shm_unlink(name_.c_str());
}

SharedMemoryRegion::SharedMemoryRegion(SharedMemoryRegion&& other) noexcept
    : data_(other.data_), size_(other.size_), name_(std::move(other.name_)), owning_(other.owning_) {
    other.data_ = nullptr;
    other.size_ = 0;
    other.owning_ = false;
}

SharedMemoryRegion& SharedMemoryRegion::operator=(SharedMemoryRegion&& other) noexcept {
    if (this != &other) {
        if (data_) munmap(data_, size_);
        if (owning_ && !name_.empty()) shm_unlink(name_.c_str());

        data_ = other.data_;
        size_ = other.size_;
        name_ = std::move(other.name_);
        owning_ = other.owning_;

        other.data_ = nullptr;
        other.size_ = 0;
        other.owning_ = false;
    }
    return *this;
}

} // namespace pregel::worker
