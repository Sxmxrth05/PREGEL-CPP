#include "worker_main.hpp"

#include <chrono>
#include <csignal>
#include <cstring>
#include <memory>

#include "dijkstra.hpp"
#include "ipc_protocol.hpp"
#include "pmr_arena.hpp"
#include "shared_memory.hpp"
#include "shm_graph_view.hpp"
#include "thread_pool.hpp"

namespace pregel::worker {

namespace {

void handle_termination_signal(int) { g_ipc_interrupted = 1; }

void install_signal_handlers() {
    struct sigaction sa {};
    sa.sa_handler = handle_termination_signal;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0; // deliberately no SA_RESTART: a blocked read() must return EINTR
    sigaction(SIGINT, &sa, nullptr);
    sigaction(SIGTERM, &sa, nullptr);
    signal(SIGPIPE, SIG_IGN); // a dead master must surface as a failed write, not a killed worker
}

} // namespace

int worker_main(int fd, std::size_t thread_count) {
    install_signal_handlers();

    ThreadPool pool(thread_count);
    MessageArena arena(1 << 20); // 1 MiB scratch space, reset once per batch

    std::unique_ptr<SharedMemoryRegion> shm;
    std::unique_ptr<ShmGraphView> view;

    for (;;) {
        MsgType type;
        std::vector<std::byte> payload;
        if (!recv_frame(fd, type, payload)) break; // master gone, EOF, or interrupted

        if (type == MsgType::kInitShard) {
            const auto* init = reinterpret_cast<const InitShardPayload*>(payload.data());
            shm = std::make_unique<SharedMemoryRegion>(
                SharedMemoryRegion::open_existing(init->shm_name, init->shm_size));
            view = std::make_unique<ShmGraphView>(shm->data());

        } else if (type == MsgType::kTaskBatch && view) {
            const auto* batch_header = reinterpret_cast<const TaskBatchHeader*>(payload.data());
            const auto* sources =
                reinterpret_cast<const std::uint64_t*>(payload.data() + sizeof(TaskBatchHeader));
            const std::uint32_t task_count = batch_header->task_count;
            ShmGraphView* graph_ptr = view.get();

            std::pmr::vector<TaskResult> results(task_count, arena.allocator());
            for (std::uint32_t i = 0; i < task_count; ++i) {
                const std::uint64_t source = sources[i];
                // Each task writes only results[i] -- disjoint elements of an
                // already-sized vector, so concurrent writes from different
                // pool threads never race per [container.requirements].
                pool.submit([&results, i, source, graph_ptr] {
                    const auto start = std::chrono::steady_clock::now();
                    const auto sp = pregel::algo::dijkstra(*graph_ptr, source);
                    double checksum = 0.0;
                    std::uint64_t reachable = 0;
                    for (double d : sp.distance) {
                        if (d != pregel::graph::kInfinity) {
                            checksum += d;
                            ++reachable;
                        }
                    }
                    const double elapsed =
                        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start)
                            .count();
                    results[i] = TaskResult{source, checksum, reachable, elapsed};
                });
            }
            pool.wait_idle();

            std::pmr::vector<std::byte> out(sizeof(TaskResultsHeader) + results.size() * sizeof(TaskResult),
                                             std::byte{0}, arena.allocator());
            auto* out_header = reinterpret_cast<TaskResultsHeader*>(out.data());
            out_header->result_count = static_cast<std::uint32_t>(results.size());
            std::memcpy(out.data() + sizeof(TaskResultsHeader), results.data(),
                        results.size() * sizeof(TaskResult));

            const bool sent = send_frame(fd, MsgType::kTaskResults, out.data(), out.size());
            arena.reset(); // O(1): reclaim this batch's scratch space for the next one
            if (!sent) break;

        } else if (type == MsgType::kShutdown) {
            send_frame(fd, MsgType::kShutdownAck, nullptr, 0);
            break;
        }
    }

    return 0;
}

} // namespace pregel::worker
