#include "cluster.hpp"

#include <sys/socket.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cmath>
#include <csignal>
#include <cstdio>
#include <cstring>
#include <sstream>
#include <stdexcept>
#include <unordered_map>

#include "dijkstra.hpp"
#include "ipc_protocol.hpp"
#include "shared_memory.hpp"
#include "shm_graph_view.hpp"
#include "worker_main.hpp"

namespace pregel::worker {

namespace {

// Only armed while a run_cluster() call is in flight (see SignalGuard).
volatile std::sig_atomic_t g_child_died_unexpectedly = 0;
std::vector<pid_t>* g_active_children = nullptr;

void handle_sigchld(int) {
    // Deliberately does not reap here: run_cluster()'s explicit, per-pid
    // waitpid() calls are the single source of truth for exit status. A
    // second reaper racing against those would risk "child already reaped"
    // (ECHILD) right when we need its status. This handler only flags that
    // something died early so an in-flight blocking recv_frame() can fail
    // fast instead of hanging forever on a worker that's never going to answer.
    g_child_died_unexpectedly = 1;
    g_ipc_interrupted = 1;
}

void handle_interrupt(int sig) {
    // Best-effort: if the master itself is being killed, take its children
    // down with it rather than orphaning a still-running cluster. They're
    // reparented to init and reaped there, so this doesn't leave zombies.
    if (g_active_children) {
        for (pid_t pid : *g_active_children) kill(pid, SIGKILL);
    }
    signal(sig, SIG_DFL);
    raise(sig);
}

class SignalGuard {
public:
    explicit SignalGuard(std::vector<pid_t>& children) {
        g_child_died_unexpectedly = 0;
        g_ipc_interrupted = 0;
        g_active_children = &children;

        signal(SIGPIPE, SIG_IGN);

        struct sigaction chld_sa {};
        chld_sa.sa_handler = handle_sigchld;
        sigemptyset(&chld_sa.sa_mask);
        chld_sa.sa_flags = 0; // no SA_RESTART: must interrupt a blocked recv_frame()
        sigaction(SIGCHLD, &chld_sa, &prev_chld_);

        struct sigaction int_sa {};
        int_sa.sa_handler = handle_interrupt;
        sigemptyset(&int_sa.sa_mask);
        int_sa.sa_flags = 0;
        sigaction(SIGINT, &int_sa, &prev_int_);
        sigaction(SIGTERM, &int_sa, &prev_term_);
    }

    ~SignalGuard() {
        sigaction(SIGCHLD, &prev_chld_, nullptr);
        sigaction(SIGINT, &prev_int_, nullptr);
        sigaction(SIGTERM, &prev_term_, nullptr);
        g_active_children = nullptr;
    }

    SignalGuard(const SignalGuard&) = delete;
    SignalGuard& operator=(const SignalGuard&) = delete;

private:
    struct sigaction prev_chld_ {};
    struct sigaction prev_int_ {};
    struct sigaction prev_term_ {};
};

double baseline_checksum(const pregel::graph::IGraph& graph, std::size_t source,
                          std::uint64_t& reachable_out) {
    const auto result = pregel::algo::dijkstra(graph, source);
    double checksum = 0.0;
    std::uint64_t reachable = 0;
    for (double d : result.distance) {
        if (d != pregel::graph::kInfinity) {
            checksum += d;
            ++reachable;
        }
    }
    reachable_out = reachable;
    return checksum;
}

} // namespace

ClusterRunReport run_cluster(const pregel::graph::AdjacencyListGraph& graph,
                              const std::vector<std::size_t>& source_vertices, std::size_t num_workers,
                              std::size_t threads_per_worker) {
    ClusterRunReport report;
    report.num_workers = num_workers;

    // 1. Publish the graph once into shared memory; every worker maps it
    //    zero-copy instead of paying a per-worker serialization cost.
    const std::string shm_name = "/pregel_cluster_" + std::to_string(getpid()) + "_" +
                                  std::to_string(reinterpret_cast<std::uintptr_t>(&graph));
    const std::size_t shm_size = compute_shm_size(graph);
    auto shm = SharedMemoryRegion::create(shm_name, shm_size);
    serialize_to_shm(graph, shm.data());

    // 2. Precompute ground truth in-process (Phase 1 baseline) for every
    //    source this run will query, so worker results can be checked exactly.
    std::unordered_map<std::uint64_t, std::pair<double, std::uint64_t>> expected_by_source;
    for (std::size_t source : source_vertices) {
        std::uint64_t reachable = 0;
        const double checksum = baseline_checksum(graph, source, reachable);
        expected_by_source[static_cast<std::uint64_t>(source)] = {checksum, reachable};
    }

    std::vector<pid_t> child_pids;
    std::vector<int> master_fds;
    SignalGuard signal_guard(child_pids);

    // 3. Fork one worker per shard, each connected to the master over its
    //    own socketpair (created before fork so both ends inherit a
    //    private, already-connected fd).
    for (std::size_t w = 0; w < num_workers; ++w) {
        int fds[2];
        if (socketpair(AF_UNIX, SOCK_STREAM, 0, fds) != 0) {
            throw std::runtime_error("socketpair failed");
        }
        const pid_t pid = fork();
        if (pid < 0) {
            throw std::runtime_error("fork failed");
        }
        if (pid == 0) {
            close(fds[0]);
            for (int prior_fd : master_fds) close(prior_fd); // don't leak other workers' sockets
            _exit(worker_main(fds[1], threads_per_worker));
        }
        close(fds[1]);
        child_pids.push_back(pid);
        master_fds.push_back(fds[0]);
    }

    // 4. Tell every worker where its shard lives.
    InitShardPayload init{};
    std::snprintf(init.shm_name, sizeof(init.shm_name), "%s", shm_name.c_str());
    init.shm_size = shm_size;
    for (int fd : master_fds) send_frame(fd, MsgType::kInitShard, &init, sizeof(init));

    // 5. Split source_vertices round-robin across workers and send each its batch.
    std::vector<std::vector<std::uint64_t>> worker_sources(num_workers);
    for (std::size_t i = 0; i < source_vertices.size(); ++i) {
        worker_sources[i % num_workers].push_back(static_cast<std::uint64_t>(source_vertices[i]));
    }
    for (std::size_t w = 0; w < num_workers; ++w) {
        std::vector<std::byte> payload(sizeof(TaskBatchHeader) +
                                        worker_sources[w].size() * sizeof(std::uint64_t));
        auto* header = reinterpret_cast<TaskBatchHeader*>(payload.data());
        header->task_count = static_cast<std::uint32_t>(worker_sources[w].size());
        std::memcpy(payload.data() + sizeof(TaskBatchHeader), worker_sources[w].data(),
                    worker_sources[w].size() * sizeof(std::uint64_t));
        send_frame(master_fds[w], MsgType::kTaskBatch, payload.data(), payload.size());
    }

    // 6. Collect results and verify each against the precomputed baseline.
    bool all_verified = true;
    for (std::size_t w = 0; w < num_workers; ++w) {
        MsgType type;
        std::vector<std::byte> payload;
        if (!recv_frame(master_fds[w], type, payload) || type != MsgType::kTaskResults) {
            report.worker_log.push_back("worker " + std::to_string(w) +
                                         (g_child_died_unexpectedly
                                              ? ": FAILED (a worker died before replying)"
                                              : ": FAILED to receive results"));
            all_verified = false;
            continue;
        }

        const auto* header = reinterpret_cast<const TaskResultsHeader*>(payload.data());
        const auto* results =
            reinterpret_cast<const TaskResult*>(payload.data() + sizeof(TaskResultsHeader));

        std::ostringstream log;
        log << "worker " << w << ": " << header->result_count << " tasks";
        for (std::uint32_t i = 0; i < header->result_count; ++i) {
            const auto& r = results[i];
            const auto it = expected_by_source.find(r.source_vertex_id);
            const bool ok = it != expected_by_source.end() &&
                            std::abs(it->second.first - r.distance_checksum) < 1e-6 &&
                            it->second.second == r.reachable_count;
            if (!ok) all_verified = false;
            log << (ok ? " [ok]" : " [MISMATCH]");
        }
        report.worker_log.push_back(log.str());
    }
    report.all_results_verified = all_verified;

    // 7. Clean shutdown: ask every worker to stop, wait for its ack, then
    //    reap the process so it never lingers as a zombie.
    for (int fd : master_fds) send_frame(fd, MsgType::kShutdown, nullptr, 0);

    bool all_clean = true;
    for (std::size_t w = 0; w < num_workers; ++w) {
        MsgType type;
        std::vector<std::byte> payload;
        recv_frame(master_fds[w], type, payload); // best-effort ack read
        close(master_fds[w]);

        int status = 0;
        waitpid(child_pids[w], &status, 0);
        if (!(WIFEXITED(status) && WEXITSTATUS(status) == 0)) all_clean = false;
    }
    report.all_workers_exited_cleanly = all_clean;

    return report;
}

} // namespace pregel::worker
