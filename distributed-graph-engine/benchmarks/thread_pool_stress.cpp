#include <atomic>
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <thread>

#include "thread_pool.hpp"

// Phase 2 verification gate (implementation.md Step 2, verification gate):
// hammer the thread pool with a large number of small tasks and confirm
// every single one ran exactly once. Meant to be run under both
// AddressSanitizer and ThreadSanitizer builds (they're mutually exclusive
// in one binary, hence two separate CMake configurations) to catch memory
// errors and data races in the ring buffer respectively.
//
// Usage: thread_pool_stress [task_count] [thread_count]
int main(int argc, char** argv) {
    const std::size_t task_count = argc > 1 ? std::stoul(argv[1]) : 1'000'000;
    const std::size_t thread_count = argc > 2 ? std::stoul(argv[2]) : std::thread::hardware_concurrency();

    std::cout << "thread_pool_stress: " << task_count << " tasks across " << thread_count << " threads\n";

    std::atomic<std::size_t> completed{0};
    std::vector<std::atomic<bool>> ran(task_count);
    for (auto& flag : ran) flag.store(false, std::memory_order_relaxed);

    const auto start = std::chrono::steady_clock::now();
    {
        pregel::worker::ThreadPool pool(thread_count);
        for (std::size_t i = 0; i < task_count; ++i) {
            pool.submit([&ran, &completed, i] {
                const bool already_ran = ran[i].exchange(true, std::memory_order_relaxed);
                if (already_ran) {
                    std::cerr << "FAIL: task " << i << " ran more than once\n";
                    std::abort();
                }
                completed.fetch_add(1, std::memory_order_relaxed);
            });
        }
        pool.wait_idle();
    } // pool destructor joins every worker
    const double elapsed_ms =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();

    std::size_t missing = 0;
    for (std::size_t i = 0; i < task_count; ++i) {
        if (!ran[i].load(std::memory_order_relaxed)) ++missing;
    }

    std::cout << "completed: " << completed.load() << " / " << task_count << " in " << elapsed_ms << " ms\n";

    if (missing != 0 || completed.load() != task_count) {
        std::cerr << "FAIL: " << missing << " tasks never ran\n";
        return EXIT_FAILURE;
    }

    std::cout << "PASS\n";
    return EXIT_SUCCESS;
}
