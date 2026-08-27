#include "epoll_event_loop.hpp"

#include <sys/epoll.h>
#include <unistd.h>

#include <array>
#include <stdexcept>

namespace pregel::net {

EpollEventLoop::EpollEventLoop() {
    epoll_fd_ = epoll_create1(0);
    if (epoll_fd_ < 0) throw std::runtime_error("EpollEventLoop: epoll_create1 failed");
}

EpollEventLoop::~EpollEventLoop() {
    if (epoll_fd_ >= 0) close(epoll_fd_);
}

void EpollEventLoop::add(int fd, std::uint32_t events, Callback callback) {
    epoll_event ev{};
    ev.events = events;
    ev.data.fd = fd;
    epoll_ctl(epoll_fd_, EPOLL_CTL_ADD, fd, &ev);
    callbacks_[fd] = std::move(callback);
}

void EpollEventLoop::remove(int fd) {
    epoll_ctl(epoll_fd_, EPOLL_CTL_DEL, fd, nullptr);
    callbacks_.erase(fd);
}

int EpollEventLoop::poll_once(int timeout_ms) {
    std::array<epoll_event, 64> events{};
    const int n = epoll_wait(epoll_fd_, events.data(), static_cast<int>(events.size()), timeout_ms);
    if (n <= 0) return 0;

    for (int i = 0; i < n; ++i) {
        const int fd = events[i].data.fd;
        const auto it = callbacks_.find(fd);
        if (it != callbacks_.end()) it->second(fd, events[i].events);
    }
    return n;
}

void EpollEventLoop::run(const std::function<bool()>& stop_requested, int timeout_ms) {
    while (!stop_requested()) {
        poll_once(timeout_ms);
    }
}

} // namespace pregel::net
