#include <chrono>
#include <cmath>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#include "astar.hpp"
#include "bellman_ford.hpp"
#include "dijkstra.hpp"
#include "graph.hpp"
#include "graph_generator.hpp"

using namespace pregel::graph;
using namespace pregel::algo;
using Clock = std::chrono::steady_clock;

namespace {

double elapsed_ms(Clock::time_point start) {
    return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}

struct BenchmarkRow {
    std::string algorithm;
    std::size_t vertices;
    std::size_t edges;
    double time_ms;
};

void run_shortest_path_benchmarks(std::vector<BenchmarkRow>& rows) {
    // Average out-degree held constant across sizes so E scales linearly
    // with V -- this is what makes Bellman-Ford's O(V*E) cost visibly
    // diverge from Dijkstra/A*'s O((V+E) log V) as V grows.
    const std::vector<std::size_t> sizes = {1000, 2000, 4000, 8000};
    constexpr double kTargetAvgDegree = 8.0;

    for (std::size_t n : sizes) {
        const double p = kTargetAvgDegree / static_cast<double>(n - 1);
        auto graph = generate_erdos_renyi(n, p, /*directed=*/true, 1.0, 20.0, /*seed=*/1234);

        auto start = Clock::now();
        dijkstra(graph, 0);
        rows.push_back({"dijkstra", n, graph.num_edges(), elapsed_ms(start)});

        // O(V*E): skip past the size where one run would dominate the suite.
        if (n <= 4000) {
            start = Clock::now();
            bellman_ford(graph, 0);
            rows.push_back({"bellman_ford", n, graph.num_edges(), elapsed_ms(start)});
        }

        const double area = std::sqrt(static_cast<double>(n)) * 50.0;
        auto spatial = generate_spatial_graph(n, /*k_nearest=*/6, area, /*seed=*/5678);
        auto heuristic = euclidean_heuristic(spatial.x, spatial.y, n - 1);
        start = Clock::now();
        astar(spatial.graph, 0, n - 1, heuristic);
        rows.push_back({"astar", n, spatial.graph.num_edges(), elapsed_ms(start)});
    }
}

void run_representation_benchmarks(std::vector<BenchmarkRow>& rows) {
    // CSR adjacency list vs. dense adjacency matrix: same underlying graph,
    // compare construction cost as vertex count grows.
    const std::vector<std::size_t> sizes = {500, 1000, 2000};
    for (std::size_t n : sizes) {
        const double p = 8.0 / static_cast<double>(n - 1);

        auto start = Clock::now();
        auto list_graph = generate_erdos_renyi(n, p, true, 1.0, 10.0, 99);
        rows.push_back({"adjacency_list_build", n, list_graph.num_edges(), elapsed_ms(start)});

        start = Clock::now();
        AdjacencyMatrixGraph matrix_graph(n, true);
        for (std::size_t u = 0; u < n; ++u) {
            for (const auto& e : list_graph.neighbors(u)) matrix_graph.add_edge(u, e.to, e.weight);
        }
        rows.push_back({"adjacency_matrix_build", n, matrix_graph.num_edges(), elapsed_ms(start)});
    }
}

} // namespace

int main() {
    std::vector<BenchmarkRow> rows;
    run_shortest_path_benchmarks(rows);
    run_representation_benchmarks(rows);

    const char* out_path = "benchmark_results.csv";
    std::ofstream csv(out_path);
    csv << "algorithm,vertices,edges,time_ms\n";
    for (const auto& row : rows) {
        std::cout << row.algorithm << "," << row.vertices << "," << row.edges << "," << row.time_ms
                   << " ms\n";
        csv << row.algorithm << "," << row.vertices << "," << row.edges << "," << row.time_ms
            << "\n";
    }
    std::cout << "\nWrote " << rows.size() << " rows to " << out_path << "\n";
    return 0;
}
