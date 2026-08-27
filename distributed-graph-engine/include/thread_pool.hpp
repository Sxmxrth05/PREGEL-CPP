#pragma once

#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

namespace pregel::worker {

// Bounded multi-producer multi-consumer queue (Vyukov's ring-buffer
// algorithm): each slot carries its own "turn" sequence number so a
// producer and a consumer never contend on a shared lock, only briefly on
// the one slot they're about to touch. head_/tail_ each get their own
// 64-byte cache line so the two ends hammering their counters never false-
// share with each other or with a slot's data.
class TaskQueue {
public:
    explicit TaskQueue(std::size_t capacity_pow2);

    // Takes task by rvalue reference and only moves from it on the success
    // path (queue-full and lost-CAS-race retries leave the caller's task
    // object untouched) -- a by-value parameter would get destroyed on
    // every failed call regardless of outcome, silently dropping the task
    // out from under a caller's retry loop.
    bool try_push(std::function<void()>&& task);
    bool try_pop(std::function<void()>& task);

private:
    struct alignas(64) Slot {
        std::atomic<std::size_t> turn{0};
        std::function<void()> task;
    };

    std::vector<Slot> slots_;
    std::size_t mask_;

    alignas(64) std::atomic<std::size_t> head_{0}; // next slot index to pop
    alignas(64) std::atomic<std::size_t> tail_{0}; // next slot index to push
};

// Fixed-size pool of jthreads pulling from one shared TaskQueue, each
// pinned to a distinct CPU core (best-effort: silently skipped if pinning
// isn't permitted or the requested core index exceeds hardware_concurrency).
// Callers submit fire-and-forget tasks and use wait_idle() to block until
// every submitted task so far has completed -- the batch-oriented pattern a
// worker needs ("submit this shard's tasks, wait, ship the results").
class ThreadPool {
public:
    explicit ThreadPool(std::size_t num_threads, std::size_t queue_capacity_pow2 = 4096);
    ~ThreadPool();

    ThreadPool(const ThreadPool&) = delete;
    ThreadPool& operator=(const ThreadPool&) = delete;

    void submit(std::function<void()> task);
    void wait_idle();
    std::size_t thread_count() const { return workers_.size(); }

private:
    // Declaration order is destruction-order-critical: members destroy in
    // reverse declaration order, and workers_'s destructor is what joins
    // the worker jthreads. It must be declared last so those threads are
    // fully joined -- and so have made their last call into idle_cv_/
    // idle_mutex_/queue_ -- before those members get destroyed.
    TaskQueue queue_;
    std::atomic<std::size_t> pending_{0};
    std::mutex idle_mutex_;
    std::condition_variable idle_cv_;
    std::vector<std::jthread> workers_;

    void worker_loop(std::stop_token stop, std::size_t core_index);
};

} // namespace pregel::worker
