#include <chrono>
#include <cmath>
#include <cstdlib>
#include <iostream>

#include "bsp_master.hpp"
#include "dijkstra.hpp"
#include "graph_generator.hpp"

// Demo entry point for the Phase 4 deliverable: partitions a graph across
// N forked worker processes, runs the Pregel-style superstep barrier to
// compute distributed single-source shortest paths, and verifies the
// result against the Phase 1 in-process baseline.
//
// Usage: pregel_bsp_demo [num_vertices] [num_workers] [checkpoint_interval] [inject_slot] [inject_ms]
int main(int argc, char** argv) {
    const std::size_t num_vertices = argc > 1 ? std::stoul(argv[1]) : 20000;
    const std::size_t num_workers = argc > 2 ? std::stoul(argv[2]) : 4;
    const std::size_t checkpoint_interval = argc > 3 ? std::stoul(argv[3]) : 5;

    // Phase 1's generate_erdos_renyi is O(V^2); at benchmark-relevant scale
    // (Phase 7's suite goes up to ~1M edges) that's minutes of generation
    // time before the run even starts. generate_random_sparse_graph is
    // O(V*avg_degree) -- see include/graph_generator.hpp.
    auto graph = pregel::graph::generate_random_sparse_graph(num_vertices, /*avg_degree=*/8, 1.0, 20.0,
                                                               /*seed=*/2024);

    std::cout << "PREGEL-CPP // Phase 4 distributed BSP demo\n"
              << "  graph:              " << num_vertices << " vertices, " << graph.num_edges() << " edges\n"
              << "  workers:            " << num_workers << "\n"
              << "  checkpoint interval:" << checkpoint_interval << " supersteps\n\n";

    pregel::master::BspConfig config;
    config.num_workers = num_workers;
    config.scheme = pregel::master::PartitionScheme::HASH;
    config.algorithm = pregel::master::AlgorithmMode::SSSP_EARLY_HALT;
    config.source = 0;
    config.checkpoint_interval = checkpoint_interval;
    if (argc > 5) {
        config.inject_latency_worker_slot = std::stoul(argv[4]);
        config.inject_latency_ms = static_cast<std::uint32_t>(std::stoul(argv[5]));
    }

    const auto start = std::chrono::steady_clock::now();
    const auto report = pregel::master::run_distributed_bsp(graph, config);
    const double elapsed_ms =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();

    const auto baseline = pregel::algo::dijkstra(graph, config.source);

    std::size_t mismatches = 0;
    for (std::size_t v = 0; v < num_vertices; ++v) {
        const bool both_unreachable =
            baseline.distance[v] == pregel::graph::kInfinity && report.distance[v] == pregel::graph::kInfinity;
        const bool close_enough =
            !both_unreachable && std::abs(baseline.distance[v] - report.distance[v]) < 1e-6;
        if (!both_unreachable && !close_enough) ++mismatches;
    }

    std::cout << "converged:           " << (report.converged ? "yes" : "no") << "\n"
              << "total supersteps:    " << report.total_supersteps << "\n"
              << "wall-clock time:     " << elapsed_ms << " ms\n"
              << "distance mismatches: " << mismatches << " / " << num_vertices << "\n"
              << "agent actions:       " << report.actions_taken.size() << "\n";
    for (const auto& line : report.audit_log) std::cout << "  " << line << "\n";
    std::cout << "\n"
              << (mismatches == 0 && report.converged ? "PASS: 100% numerical parity with Phase 1 baseline"
                                                       : "FAIL")
              << "\n";

    return (mismatches == 0 && report.converged) ? EXIT_SUCCESS : EXIT_FAILURE;
}
