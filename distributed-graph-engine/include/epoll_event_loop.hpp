#pragma once

#include <cstdint>
#include <functional>
#include <unordered_map>

namespace pregel::net {

// Level-triggered epoll wrapper the master coordinator uses to multiplex
// many non-blocking TCP connections (plus the UDP telemetry socket and the
// TCP listening socket) on a single thread, instead of Phase 2's
// one-blocking-thread-per-worker IPC model.
class EpollEventLoop {
public:
    EpollEventLoop();
    ~EpollEventLoop();

    EpollEventLoop(const EpollEventLoop&) = delete;
    EpollEventLoop& operator=(const EpollEventLoop&) = delete;

    using Callback = std::function<void(int fd, std::uint32_t events)>;

    void add(int fd, std::uint32_t events, Callback callback);
    void remove(int fd);

    // Blocks up to timeout_ms (or indefinitely if negative) waiting for
    // events, dispatching every ready fd's callback once. Returns the
    // number of ready fds, or 0 on timeout.
    int poll_once(int timeout_ms);

    // Convenience: poll_once() repeatedly until stop_requested() returns true.
    void run(const std::function<bool()>& stop_requested, int timeout_ms = 50);

private:
    int epoll_fd_ = -1;
    std::unordered_map<int, Callback> callbacks_;
};

} // namespace pregel::net
