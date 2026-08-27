#include "thread_pool.hpp"

#if defined(__linux__)
#include <pthread.h>
#include <sched.h>
#endif

namespace pregel::worker {

TaskQueue::TaskQueue(std::size_t capacity_pow2) : slots_(capacity_pow2), mask_(capacity_pow2 - 1) {
    for (std::size_t i = 0; i < slots_.size(); ++i) {
        slots_[i].turn.store(i, std::memory_order_relaxed);
    }
}

bool TaskQueue::try_push(std::function<void()>&& task) {
    std::size_t pos = tail_.load(std::memory_order_relaxed);
    for (;;) {
        Slot& slot = slots_[pos & mask_];
        const std::size_t turn = slot.turn.load(std::memory_order_acquire);
        const std::ptrdiff_t diff = static_cast<std::ptrdiff_t>(turn) - static_cast<std::ptrdiff_t>(pos);
        if (diff == 0) {
            if (tail_.compare_exchange_weak(pos, pos + 1, std::memory_order_relaxed)) {
                slot.task = std::move(task);
                slot.turn.store(pos + 1, std::memory_order_release);
                return true;
            }
        } else if (diff < 0) {
            return false; // queue full
        } else {
            pos = tail_.load(std::memory_order_relaxed);
        }
    }
}

bool TaskQueue::try_pop(std::function<void()>& task) {
    std::size_t pos = head_.load(std::memory_order_relaxed);
    for (;;) {
        Slot& slot = slots_[pos & mask_];
        const std::size_t turn = slot.turn.load(std::memory_order_acquire);
        const std::ptrdiff_t diff =
            static_cast<std::ptrdiff_t>(turn) - static_cast<std::ptrdiff_t>(pos + 1);
        if (diff == 0) {
            if (head_.compare_exchange_weak(pos, pos + 1, std::memory_order_relaxed)) {
                task = std::move(slot.task);
                slot.task = nullptr;
                slot.turn.store(pos + mask_ + 1, std::memory_order_release);
                return true;
            }
        } else if (diff < 0) {
            return false; // queue empty
        } else {
            pos = head_.load(std::memory_order_relaxed);
        }
    }
}

namespace {

void pin_to_core([[maybe_unused]] std::size_t core_index) {
#if defined(__linux__)
    const unsigned hw = std::thread::hardware_concurrency();
    if (hw == 0) return;
    cpu_set_t cpu_set;
    CPU_ZERO(&cpu_set);
    CPU_SET(core_index % hw, &cpu_set);
    pthread_setaffinity_np(pthread_self(), sizeof(cpu_set_t), &cpu_set); // best-effort
#endif
}

} // namespace

ThreadPool::ThreadPool(std::size_t num_threads, std::size_t queue_capacity_pow2)
    : queue_(queue_capacity_pow2) {
    workers_.reserve(num_threads);
    for (std::size_t i = 0; i < num_threads; ++i) {
        workers_.emplace_back([this, i](std::stop_token st) { worker_loop(st, i); });
    }
}

ThreadPool::~ThreadPool() {
    for (auto& w : workers_) w.request_stop();
    // std::jthread's destructor joins automatically once stop is requested.
}

void ThreadPool::submit(std::function<void()> task) {
    pending_.fetch_add(1, std::memory_order_relaxed);

    // Explicitly typed as std::function, not auto: std::move(wrapped) below
    // must bind straight to try_push's std::function<void()>&& parameter on
    // every retry. If wrapped kept its lambda closure type, each retry's
    // implicit lambda->std::function conversion would materialize a fresh
    // temporary by moving out of wrapped -- silently emptying it after the
    // first (possibly failed) attempt, regardless of whether that attempt
    // actually consumed it.
    std::function<void()> wrapped = [this, task = std::move(task)]() mutable {
        task();
        if (pending_.fetch_sub(1, std::memory_order_acq_rel) == 1) {
            std::lock_guard<std::mutex> lock(idle_mutex_);
            idle_cv_.notify_all();
        }
    };
    while (!queue_.try_push(std::move(wrapped))) {
        std::this_thread::yield();
    }
}

void ThreadPool::wait_idle() {
    std::unique_lock<std::mutex> lock(idle_mutex_);
    idle_cv_.wait(lock, [this] { return pending_.load(std::memory_order_acquire) == 0; });
}

void ThreadPool::worker_loop(std::stop_token stop, std::size_t core_index) {
    pin_to_core(core_index);
    std::function<void()> task;
    while (!stop.stop_requested()) {
        if (queue_.try_pop(task)) {
            task();
        } else {
            std::this_thread::yield();
        }
    }
    // Drain whatever's left so a concurrent wait_idle() isn't stranded by a
    // shutdown that landed mid-batch.
    while (queue_.try_pop(task)) task();
}

} // namespace pregel::worker
