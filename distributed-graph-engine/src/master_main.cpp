#include <cstdlib>
#include <iostream>

#include "cluster.hpp"
#include "graph_generator.hpp"

// Demo entry point for the Phase 2 deliverable: master forks N worker
// processes, hands each a shard of independent shortest-path queries
// against a shared-memory graph, verifies their answers against an
// in-process baseline, then shuts every worker down cleanly.
//
// Usage: pregel_master [num_vertices] [num_workers] [threads_per_worker]
int main(int argc, char** argv) {
    const std::size_t num_vertices = argc > 1 ? std::stoul(argv[1]) : 20000;
    const std::size_t num_workers = argc > 2 ? std::stoul(argv[2]) : 4;
    const std::size_t threads_per_worker = argc > 3 ? std::stoul(argv[3]) : 4;

    std::cout << "PREGEL-CPP // Phase 2 master demo\n"
              << "  graph:   " << num_vertices << " vertices (Erdos-Renyi)\n"
              << "  workers: " << num_workers << " processes x " << threads_per_worker
              << " threads each\n\n";

    auto graph = pregel::graph::generate_erdos_renyi(num_vertices, 8.0 / static_cast<double>(num_vertices - 1),
                                                       /*directed=*/true, 1.0, 20.0, /*seed=*/2024);

    // One shortest-path query per worker-thread-equivalent, so every worker
    // thread gets at least one task.
    std::vector<std::size_t> sources;
    const std::size_t query_count = num_workers * threads_per_worker * 4;
    for (std::size_t i = 0; i < query_count; ++i) {
        sources.push_back(i % num_vertices);
    }

    const auto report = pregel::worker::run_cluster(graph, sources, num_workers, threads_per_worker);

    for (const auto& line : report.worker_log) std::cout << "  " << line << "\n";

    std::cout << "\nresults verified:        " << (report.all_results_verified ? "PASS" : "FAIL") << "\n"
              << "all workers exited clean: " << (report.all_workers_exited_cleanly ? "PASS" : "FAIL")
              << "\n";

    return (report.all_results_verified && report.all_workers_exited_cleanly) ? EXIT_SUCCESS : EXIT_FAILURE;
}
