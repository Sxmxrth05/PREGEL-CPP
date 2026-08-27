#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <dirent.h>
#include <sys/socket.h>
#include <unistd.h>

#include <atomic>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstring>
#include <random>
#include <thread>
#include <vector>

#include "agent_protocol.hpp"
#include "astar.hpp"
#include "bellman_ford.hpp"
#include "bsp_master.hpp"
#include "chaos_network.hpp"
#include "cluster.hpp"
#include "dijkstra.hpp"
#include "dsu.hpp"
#include "frame_reader.hpp"
#include "graph.hpp"
#include "graph_generator.hpp"
#include "ipc_protocol.hpp"
#include "min_heap.hpp"
#include "net_cluster.hpp"
#include "partitioner.hpp"
#include "pmr_arena.hpp"
#include "protocol.hpp"
#include "shared_memory.hpp"
#include "shm_graph_view.hpp"
#include "tcp_socket.hpp"
#include "thread_pool.hpp"
#include "udp_socket.hpp"

using Catch::Approx;
using namespace pregel::graph;
using namespace pregel::algo;

namespace {

// CLRS Fig. 24.6 single-source shortest-path example: s=0, t=1, x=2, y=3, z=4.
// Known distances from 0: {0, 8, 9, 5, 7}.
AdjacencyListGraph make_clrs_graph() {
    AdjacencyListGraph g(5, /*directed=*/true);
    g.add_edge(0, 1, 10);
    g.add_edge(0, 3, 5);
    g.add_edge(1, 2, 1);
    g.add_edge(1, 3, 2);
    g.add_edge(2, 4, 4);
    g.add_edge(3, 1, 3);
    g.add_edge(3, 2, 9);
    g.add_edge(3, 4, 2);
    g.add_edge(4, 0, 7);
    g.add_edge(4, 2, 6);
    g.finalize();
    return g;
}

} // namespace

// --- DSU ---------------------------------------------------------------

TEST_CASE("DSU starts with n singleton components", "[dsu]") {
    DisjointSetUnion dsu(5);
    REQUIRE(dsu.component_count() == 5);
    for (std::size_t i = 0; i < 5; ++i) {
        REQUIRE_FALSE(dsu.connected(i, (i + 1) % 5));
    }
}

TEST_CASE("DSU union merges components and path-compresses", "[dsu]") {
    DisjointSetUnion dsu(6);
    REQUIRE(dsu.unite(0, 1));
    REQUIRE(dsu.unite(1, 2));
    REQUIRE(dsu.unite(3, 4));
    REQUIRE(dsu.component_count() == 3); // {0,1,2} {3,4} {5}

    REQUIRE(dsu.connected(0, 2));
    REQUIRE_FALSE(dsu.connected(0, 3));

    REQUIRE_FALSE(dsu.unite(0, 2)); // already connected
    REQUIRE(dsu.component_count() == 3);

    REQUIRE(dsu.unite(2, 4));
    REQUIRE(dsu.connected(0, 4));
    REQUIRE(dsu.component_count() == 2);
}

// --- IndexedMinHeap ------------------------------------------------------

TEST_CASE("IndexedMinHeap pops in ascending priority order", "[min_heap]") {
    IndexedMinHeap heap(5);
    heap.push(0, 5.0);
    heap.push(1, 1.0);
    heap.push(2, 3.0);
    heap.push(3, 4.0);
    heap.push(4, 2.0);

    std::vector<std::size_t> order;
    while (!heap.empty()) order.push_back(heap.pop_min());

    REQUIRE(order == std::vector<std::size_t>{1, 4, 2, 3, 0});
}

TEST_CASE("IndexedMinHeap decrease_key reorders and ignores non-improving updates",
          "[min_heap]") {
    IndexedMinHeap heap(3);
    heap.push(0, 10.0);
    heap.push(1, 20.0);
    heap.push(2, 30.0);

    heap.decrease_key(2, 5.0); // 2 should now be the minimum
    REQUIRE(heap.pop_min() == 2);

    heap.decrease_key(1, 100.0); // worse than current 20.0 -- must be ignored
    REQUIRE(heap.priority_of(1) == Approx(20.0));
    REQUIRE(heap.pop_min() == 0);
    REQUIRE(heap.pop_min() == 1);
}

// --- Graph representations ------------------------------------------------

TEST_CASE("AdjacencyListGraph CSR neighbors match staged edges", "[graph]") {
    AdjacencyListGraph g(4, /*directed=*/true);
    g.add_edge(0, 1, 1.5);
    g.add_edge(0, 2, 2.5);
    g.add_edge(1, 3, 3.5);
    g.finalize();

    REQUIRE(g.num_vertices() == 4);
    REQUIRE(g.num_edges() == 3);

    auto n0 = g.neighbors(0);
    REQUIRE(n0.size() == 2);
    REQUIRE(n0[0].to == 1);
    REQUIRE(n0[0].weight == Approx(1.5));
    REQUIRE(n0[1].to == 2);

    REQUIRE(g.neighbors(1).size() == 1);
    REQUIRE(g.neighbors(2).size() == 0);
    REQUIRE(g.neighbors(3).size() == 0);
}

TEST_CASE("AdjacencyListGraph undirected add_edge stages both directions", "[graph]") {
    AdjacencyListGraph g(3, /*directed=*/false);
    g.add_edge(0, 1, 4.0);
    g.finalize();

    REQUIRE(g.num_edges() == 2); // 0->1 and 1->0
    REQUIRE(g.neighbors(0).size() == 1);
    REQUIRE(g.neighbors(1).size() == 1);
    REQUIRE(g.neighbors(0)[0].weight == Approx(4.0));
}

TEST_CASE("AdjacencyMatrixGraph reports the same neighbor sets as an equivalent CSR graph",
          "[graph]") {
    AdjacencyListGraph list_g = make_clrs_graph();
    AdjacencyMatrixGraph matrix_g(5, /*directed=*/true);
    matrix_g.add_edge(0, 1, 10);
    matrix_g.add_edge(0, 3, 5);
    matrix_g.add_edge(1, 2, 1);
    matrix_g.add_edge(1, 3, 2);
    matrix_g.add_edge(2, 4, 4);
    matrix_g.add_edge(3, 1, 3);
    matrix_g.add_edge(3, 2, 9);
    matrix_g.add_edge(3, 4, 2);
    matrix_g.add_edge(4, 0, 7);
    matrix_g.add_edge(4, 2, 6);

    REQUIRE(matrix_g.num_edges() == list_g.num_edges());
    for (std::size_t v = 0; v < 5; ++v) {
        REQUIRE(matrix_g.neighbors(v).size() == list_g.neighbors(v).size());
    }
}

// --- Dijkstra --------------------------------------------------------------

TEST_CASE("Dijkstra matches the known CLRS shortest-path distances", "[dijkstra]") {
    auto g = make_clrs_graph();
    auto result = dijkstra(g, 0);

    REQUIRE(result.distance[0] == Approx(0));
    REQUIRE(result.distance[1] == Approx(8));
    REQUIRE(result.distance[2] == Approx(9));
    REQUIRE(result.distance[3] == Approx(5));
    REQUIRE(result.distance[4] == Approx(7));
}

TEST_CASE("Dijkstra reconstruct_path returns a path whose edge weights sum to the distance",
          "[dijkstra]") {
    auto g = make_clrs_graph();
    auto result = dijkstra(g, 0);

    auto path = reconstruct_path(result, 2);
    REQUIRE(path.front() == 0);
    REQUIRE(path.back() == 2);

    double total = 0.0;
    for (std::size_t i = 0; i + 1 < path.size(); ++i) {
        bool found = false;
        for (const auto& e : g.neighbors(path[i])) {
            if (e.to == path[i + 1]) {
                total += e.weight;
                found = true;
                break;
            }
        }
        REQUIRE(found);
    }
    REQUIRE(total == Approx(result.distance[2]));
}

TEST_CASE("Dijkstra leaves unreachable vertices at infinity with no parent", "[dijkstra]") {
    AdjacencyListGraph g(3, /*directed=*/true);
    g.add_edge(0, 1, 1.0);
    g.finalize(); // vertex 2 is unreachable from 0

    auto result = dijkstra(g, 0);
    REQUIRE(result.distance[2] == kInfinity);
    REQUIRE(result.parent[2] == -1);
    REQUIRE(reconstruct_path(result, 2).empty());
}

TEST_CASE("Dijkstra runs correctly on a 10,000-vertex Erdos-Renyi graph (Phase 1 verification gate)",
          "[dijkstra][verification-gate]") {
    auto g = generate_erdos_renyi(10'000, 0.0006, /*directed=*/true, 1.0, 10.0, /*seed=*/42);
    auto result = dijkstra(g, 0);

    // Non-negative weights: every settled distance must be finite and >= 0,
    // and every parent edge must actually exist with a consistent weight.
    for (std::size_t v = 0; v < g.num_vertices(); ++v) {
        if (result.parent[v] == -1) continue;
        REQUIRE(result.distance[v] >= 0.0);
        const std::size_t p = static_cast<std::size_t>(result.parent[v]);
        bool found_edge = false;
        for (const auto& e : g.neighbors(p)) {
            if (e.to == v) {
                REQUIRE(result.distance[v] == Approx(result.distance[p] + e.weight));
                found_edge = true;
                break;
            }
        }
        REQUIRE(found_edge);
    }
}

// --- Bellman-Ford ------------------------------------------------------

TEST_CASE("Bellman-Ford matches the known CLRS shortest-path distances", "[bellman_ford]") {
    auto g = make_clrs_graph();
    auto result = bellman_ford(g, 0);

    REQUIRE_FALSE(result.has_negative_cycle);
    REQUIRE(result.distance[0] == Approx(0));
    REQUIRE(result.distance[1] == Approx(8));
    REQUIRE(result.distance[2] == Approx(9));
    REQUIRE(result.distance[3] == Approx(5));
    REQUIRE(result.distance[4] == Approx(7));
}

TEST_CASE("Bellman-Ford handles negative edges without a negative cycle", "[bellman_ford]") {
    AdjacencyListGraph g(4, /*directed=*/true);
    g.add_edge(0, 1, 4);
    g.add_edge(0, 2, 5);
    g.add_edge(1, 2, -3);
    g.add_edge(2, 3, 2);
    g.finalize();

    auto result = bellman_ford(g, 0);
    REQUIRE_FALSE(result.has_negative_cycle);
    REQUIRE(result.distance[1] == Approx(4));
    REQUIRE(result.distance[2] == Approx(1)); // via 0->1->2: 4-3=1, beats direct 5
    REQUIRE(result.distance[3] == Approx(3));
}

TEST_CASE("Bellman-Ford detects a negative cycle reachable from the source", "[bellman_ford]") {
    AdjacencyListGraph g(3, /*directed=*/true);
    g.add_edge(0, 1, 1);
    g.add_edge(1, 2, -1);
    g.add_edge(2, 0, -1); // cycle weight: -1
    g.finalize();

    auto result = bellman_ford(g, 0);
    REQUIRE(result.has_negative_cycle);
}

TEST_CASE("Bellman-Ford and Dijkstra agree on a random non-negative-weight graph", "[parity]") {
    auto g = generate_erdos_renyi(300, 0.03, /*directed=*/true, 1.0, 20.0, /*seed=*/7);

    auto dijkstra_result = dijkstra(g, 0);
    auto bf_result = bellman_ford(g, 0);

    REQUIRE_FALSE(bf_result.has_negative_cycle);
    for (std::size_t v = 0; v < g.num_vertices(); ++v) {
        if (dijkstra_result.distance[v] == kInfinity) {
            REQUIRE(bf_result.distance[v] == kInfinity);
        } else {
            REQUIRE(bf_result.distance[v] == Approx(dijkstra_result.distance[v]));
        }
    }
}

// --- A* -----------------------------------------------------------------

TEST_CASE("A* matches Dijkstra's distance on a spatial graph with an admissible heuristic",
          "[astar]") {
    auto spatial = generate_spatial_graph(500, /*k_nearest=*/6, /*area_size=*/1000.0, /*seed=*/11);
    const std::size_t source = 0, target = 499;

    auto dijkstra_result = dijkstra(spatial.graph, source);
    auto heuristic = euclidean_heuristic(spatial.x, spatial.y, target);
    auto astar_result = astar(spatial.graph, source, target, heuristic);

    if (dijkstra_result.distance[target] == kInfinity) {
        REQUIRE_FALSE(astar_result.found);
    } else {
        REQUIRE(astar_result.found);
        REQUIRE(astar_result.distance == Approx(dijkstra_result.distance[target]));
        REQUIRE(astar_result.path.front() == source);
        REQUIRE(astar_result.path.back() == target);
    }
}

TEST_CASE("A* with a zero heuristic expands the same shortest distance as Dijkstra", "[astar]") {
    auto g = make_clrs_graph();
    Heuristic zero_heuristic = [](std::size_t) { return 0.0; };

    auto astar_result = astar(g, 0, 2, zero_heuristic);
    auto dijkstra_result = dijkstra(g, 0);

    REQUIRE(astar_result.found);
    REQUIRE(astar_result.distance == Approx(dijkstra_result.distance[2]));
}

TEST_CASE("A* reports unreachable targets as not found", "[astar]") {
    AdjacencyListGraph g(3, /*directed=*/true);
    g.add_edge(0, 1, 1.0);
    g.finalize();

    Heuristic zero_heuristic = [](std::size_t) { return 0.0; };
    auto result = astar(g, 0, 2, zero_heuristic);
    REQUIRE_FALSE(result.found);
    REQUIRE(result.path.empty());
}

// --- Graph generators ------------------------------------------------------

TEST_CASE("generate_spatial_graph connects every vertex to its requested neighbor count",
          "[generator]") {
    auto spatial = generate_spatial_graph(200, /*k_nearest=*/5, /*area_size=*/500.0, /*seed=*/3);
    for (std::size_t v = 0; v < spatial.graph.num_vertices(); ++v) {
        REQUIRE(spatial.graph.neighbors(v).size() == 5);
    }
}

TEST_CASE("generate_erdos_renyi respects the directed flag", "[generator]") {
    auto directed = generate_erdos_renyi(50, 0.1, /*directed=*/true, 1.0, 5.0, /*seed=*/1);
    auto undirected = generate_erdos_renyi(50, 0.1, /*directed=*/false, 1.0, 5.0, /*seed=*/1);

    // Same seed/topology draw, but undirected mirrors every edge, so it can
    // never have fewer edges than the directed version and is always even.
    REQUIRE(undirected.num_edges() % 2 == 0);
    REQUIRE(undirected.num_edges() >= directed.num_edges());
}

// === Phase 2: OS concurrency, shared memory, IPC ==========================

namespace {

std::size_t count_open_fds() {
    std::size_t count = 0;
    DIR* dir = opendir("/proc/self/fd");
    if (!dir) return 0;
    while (readdir(dir) != nullptr) ++count;
    closedir(dir);
    return count;
}

} // namespace

using namespace pregel::worker;

TEST_CASE("ThreadPool runs every submitted task exactly once", "[thread_pool]") {
    constexpr std::size_t kTasks = 20'000;
    std::vector<std::atomic<int>> ran(kTasks);
    for (auto& flag : ran) flag.store(0, std::memory_order_relaxed);

    {
        ThreadPool pool(4);
        for (std::size_t i = 0; i < kTasks; ++i) {
            pool.submit([&ran, i] { ran[i].fetch_add(1, std::memory_order_relaxed); });
        }
        pool.wait_idle();
    }

    for (std::size_t i = 0; i < kTasks; ++i) {
        REQUIRE(ran[i].load() == 1);
    }
}

TEST_CASE("ThreadPool::wait_idle only returns after all submitted work completes", "[thread_pool]") {
    ThreadPool pool(2);
    std::atomic<int> counter{0};
    for (int i = 0; i < 500; ++i) {
        pool.submit([&counter] { counter.fetch_add(1, std::memory_order_relaxed); });
    }
    pool.wait_idle();
    REQUIRE(counter.load() == 500);

    // A second, smaller batch after the pool has gone idle must also complete.
    for (int i = 0; i < 100; ++i) {
        pool.submit([&counter] { counter.fetch_add(1, std::memory_order_relaxed); });
    }
    pool.wait_idle();
    REQUIRE(counter.load() == 600);
}

TEST_CASE("MessageArena serves allocations and reset() reclaims them in O(1)", "[pmr_arena]") {
    MessageArena arena(4096);

    {
        std::pmr::vector<int> values(arena.allocator());
        for (int i = 0; i < 100; ++i) values.push_back(i);
        REQUIRE(values.size() == 100);
        REQUIRE(values[99] == 99);
    }

    arena.reset();

    // The arena must still be usable for a fresh batch after reset.
    std::pmr::vector<int> next_batch(arena.allocator());
    for (int i = 0; i < 50; ++i) next_batch.push_back(i * 2);
    REQUIRE(next_batch.size() == 50);
    REQUIRE(next_batch[49] == 98);
}

TEST_CASE("SharedMemoryRegion create + open_existing see the same bytes", "[shared_memory]") {
    const std::string name = "/pregel_test_shm_region";
    auto owner = SharedMemoryRegion::create(name, 4096);
    std::memset(owner.data(), 0, owner.size());
    std::memcpy(owner.data(), "hello shared memory", 20);

    auto opener = SharedMemoryRegion::open_existing(name, 4096);
    REQUIRE(std::memcmp(owner.data(), opener.data(), 20) == 0);

    // Writing through the second mapping must be visible through the first.
    static_cast<char*>(opener.data())[0] = 'X';
    REQUIRE(static_cast<char*>(owner.data())[0] == 'X');
}

TEST_CASE("ShmGraphView reproduces the same Dijkstra distances as the original graph",
          "[shm_graph_view]") {
    auto graph = generate_erdos_renyi(200, 0.05, /*directed=*/true, 1.0, 10.0, /*seed=*/17);

    const std::string name = "/pregel_test_shm_graph_view";
    auto shm = SharedMemoryRegion::create(name, compute_shm_size(graph));
    serialize_to_shm(graph, shm.data());
    ShmGraphView view(shm.data());

    REQUIRE(view.num_vertices() == graph.num_vertices());
    REQUIRE(view.num_edges() == graph.num_edges());
    for (std::size_t v = 0; v < graph.num_vertices(); ++v) {
        REQUIRE(view.neighbors(v).size() == graph.neighbors(v).size());
    }

    auto direct_result = dijkstra(graph, 0);
    auto view_result = dijkstra(view, 0);
    for (std::size_t v = 0; v < graph.num_vertices(); ++v) {
        if (direct_result.distance[v] == kInfinity) {
            REQUIRE(view_result.distance[v] == kInfinity);
        } else {
            REQUIRE(view_result.distance[v] == Approx(direct_result.distance[v]));
        }
    }
}

TEST_CASE("send_frame/recv_frame round-trip a payload over a real socketpair", "[ipc_protocol]") {
    int fds[2];
    REQUIRE(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);

    const std::string message = "distributed graph engine";
    REQUIRE(send_frame(fds[0], MsgType::kTaskBatch, message.data(), message.size()));

    MsgType type;
    std::vector<std::byte> payload;
    REQUIRE(recv_frame(fds[1], type, payload));
    REQUIRE(type == MsgType::kTaskBatch);
    REQUIRE(payload.size() == message.size());
    REQUIRE(std::memcmp(payload.data(), message.data(), message.size()) == 0);

    // Zero-length payload (kShutdown-style) must round-trip too.
    REQUIRE(send_frame(fds[0], MsgType::kShutdown, nullptr, 0));
    REQUIRE(recv_frame(fds[1], type, payload));
    REQUIRE(type == MsgType::kShutdown);
    REQUIRE(payload.empty());

    close(fds[0]);
    close(fds[1]);
}

TEST_CASE("run_cluster distributes work across real forked worker processes and verifies results",
          "[cluster][verification-gate]") {
    auto graph = generate_erdos_renyi(2000, 0.005, /*directed=*/true, 1.0, 20.0, /*seed=*/99);
    std::vector<std::size_t> sources = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11};

    const std::size_t fds_before = count_open_fds();
    auto report = run_cluster(graph, sources, /*num_workers=*/3, /*threads_per_worker=*/2);
    const std::size_t fds_after = count_open_fds();

    REQUIRE(report.num_workers == 3);
    REQUIRE(report.all_results_verified);
    REQUIRE(report.all_workers_exited_cleanly);
    REQUIRE(fds_after == fds_before); // no leaked sockets or shared-memory fds
}

TEST_CASE("run_cluster is safe to call repeatedly from the same process", "[cluster]") {
    auto graph = generate_erdos_renyi(300, 0.02, /*directed=*/true, 1.0, 10.0, /*seed=*/5);
    std::vector<std::size_t> sources = {0, 1, 2, 3};

    for (int i = 0; i < 3; ++i) {
        auto report = run_cluster(graph, sources, /*num_workers=*/2, /*threads_per_worker=*/2);
        REQUIRE(report.all_results_verified);
        REQUIRE(report.all_workers_exited_cleanly);
    }
}

// === Phase 3: TCP/UDP networking, wire protocol, chaos injection ==========

TEST_CASE("WireHeader/VertexWireMessage/UDPTelemetryPacket encode-decode round-trips",
          "[protocol]") {
    pregel::net::WireHeader header;
    header.msg_type = static_cast<std::uint16_t>(pregel::net::MsgType::MSG_VERTEX_DATA_BULK);
    header.payload_len = 1234;
    header.seq_num = 5678;
    header.encode();
    header.decode();
    REQUIRE(header.magic == pregel::net::PROTOCOL_MAGIC);
    REQUIRE(header.msg_type == static_cast<std::uint16_t>(pregel::net::MsgType::MSG_VERTEX_DATA_BULK));
    REQUIRE(header.payload_len == 1234);
    REQUIRE(header.seq_num == 5678);

    pregel::net::VertexWireMessage msg{};
    msg.target_vertex_id = 42;
    msg.distance = 3.14159;
    msg.sender_vertex_id = 7;
    msg.encode();
    msg.decode();
    REQUIRE(msg.target_vertex_id == 42);
    REQUIRE(msg.distance == Approx(3.14159));
    REQUIRE(msg.sender_vertex_id == 7);

    pregel::net::UDPTelemetryPacket pkt{};
    pkt.worker_id = 2;
    pkt.superstep_id = 8;
    pkt.timestamp_ns = 1724345678123456789ULL;
    pkt.active_threads = 4;
    pkt.message_queue_depth = 17;
    pkt.p95_latency_ms = 312.4f;
    pkt.packet_loss_ratio = 0.02f;
    pkt.encode();
    pkt.decode();
    REQUIRE(pkt.worker_id == 2);
    REQUIRE(pkt.superstep_id == 8);
    REQUIRE(pkt.timestamp_ns == 1724345678123456789ULL);
    REQUIRE(pkt.active_threads == 4);
    REQUIRE(pkt.message_queue_depth == 17);
    REQUIRE(pkt.p95_latency_ms == Approx(312.4f));
    REQUIRE(pkt.packet_loss_ratio == Approx(0.02f));
}

TEST_CASE("FrameReader reassembles frames fed in arbitrarily small chunks", "[frame_reader]") {
    // Build three distinct frames back-to-back into one buffer, the way
    // they'd arrive concatenated in a TCP byte stream.
    std::vector<std::byte> stream;
    auto append_frame = [&](pregel::net::MsgType type, std::uint32_t seq, const std::string& payload) {
        pregel::net::WireHeader header;
        header.msg_type = static_cast<std::uint16_t>(type);
        header.payload_len = static_cast<std::uint32_t>(payload.size());
        header.seq_num = seq;
        header.encode();
        const auto* header_bytes = reinterpret_cast<const std::byte*>(&header);
        stream.insert(stream.end(), header_bytes, header_bytes + sizeof(header));
        const auto* payload_bytes = reinterpret_cast<const std::byte*>(payload.data());
        stream.insert(stream.end(), payload_bytes, payload_bytes + payload.size());
    };
    append_frame(pregel::net::MsgType::CMD_INIT_GRAPH, 1, "alpha");
    append_frame(pregel::net::MsgType::MSG_VERTEX_DATA_BULK, 2, "");
    append_frame(pregel::net::MsgType::CMD_TERMINATE, 3, "the third and longest payload");

    struct Received {
        pregel::net::MsgType type;
        std::uint32_t seq;
        std::string payload;
    };
    std::vector<Received> received;
    pregel::net::FrameReader reader;
    auto handler = [&](pregel::net::MsgType type, std::uint32_t seq, const std::byte* payload,
                        std::size_t len) {
        received.push_back({type, seq, std::string(reinterpret_cast<const char*>(payload), len)});
    };

    // Feed one byte at a time -- the worst case for a length-prefixed
    // reader, since almost every call arrives mid-header or mid-payload.
    for (std::byte b : stream) {
        REQUIRE(reader.feed_bytes(&b, 1, handler));
    }

    REQUIRE(received.size() == 3);
    REQUIRE(received[0].type == pregel::net::MsgType::CMD_INIT_GRAPH);
    REQUIRE(received[0].seq == 1);
    REQUIRE(received[0].payload == "alpha");
    REQUIRE(received[1].type == pregel::net::MsgType::MSG_VERTEX_DATA_BULK);
    REQUIRE(received[1].payload.empty());
    REQUIRE(received[2].type == pregel::net::MsgType::CMD_TERMINATE);
    REQUIRE(received[2].payload == "the third and longest payload");
}

TEST_CASE("FrameReader rejects a stream with a bad magic number", "[frame_reader]") {
    pregel::net::WireHeader header;
    header.magic = 0xDEAD; // corrupt
    header.msg_type = static_cast<std::uint16_t>(pregel::net::MsgType::CMD_TERMINATE);
    header.payload_len = 0;
    header.seq_num = 0;
    header.encode();

    pregel::net::FrameReader reader;
    bool handler_called = false;
    const bool ok = reader.feed_bytes(reinterpret_cast<const std::byte*>(&header), sizeof(header),
                                       [&](auto, auto, auto, auto) { handler_called = true; });
    REQUIRE_FALSE(ok);
    REQUIRE_FALSE(handler_called);
}

TEST_CASE("TcpSocket listen/connect/accept exchanges bytes over loopback", "[tcp_socket]") {
    auto listener = pregel::net::TcpSocket::listen(0);
    REQUIRE(listener.valid());

    auto client = pregel::net::TcpSocket::connect(listener.local_port());
    REQUIRE(client.valid());

    pregel::net::TcpSocket server_side;
    for (int attempt = 0; attempt < 200 && !server_side.valid(); ++attempt) {
        server_side = listener.accept();
        if (!server_side.valid()) std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    REQUIRE(server_side.valid());

    const std::string message = "hello over loopback tcp";
    REQUIRE(client.send_raw(message.data(), message.size()) == static_cast<ssize_t>(message.size()));

    std::string received(message.size(), '\0');
    std::size_t got = 0;
    for (int attempt = 0; attempt < 200 && got < message.size(); ++attempt) {
        const ssize_t n = server_side.recv_raw(received.data() + got, received.size() - got);
        if (n > 0) {
            got += static_cast<std::size_t>(n);
        } else if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        } else {
            break;
        }
    }
    REQUIRE(received == message);
}

TEST_CASE("UdpSocket send_to/recv_from round-trips a datagram over loopback", "[udp_socket]") {
    auto receiver = pregel::net::UdpSocket::bind(0);
    auto sender = pregel::net::UdpSocket::bind(0);

    const std::string message = "udp telemetry packet";
    REQUIRE(sender.send_to(message.data(), message.size(), receiver.local_port()) ==
            static_cast<ssize_t>(message.size()));

    std::string received(message.size(), '\0');
    std::uint16_t sender_port = 0;
    std::optional<std::size_t> got;
    for (int attempt = 0; attempt < 200 && !got; ++attempt) {
        got = receiver.recv_from(received.data(), received.size(), sender_port);
        if (!got) std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    REQUIRE(got.has_value());
    REQUIRE(*got == message.size());
    REQUIRE(received == message);
    REQUIRE(sender_port == sender.local_port());
}

TEST_CASE("ChaosNetwork's measured drop rate converges to the configured loss ratio",
          "[chaos_network]") {
    pregel::net::ChaosNetwork chaos(/*seed=*/42);
    pregel::net::ChaosProfile profile;
    profile.packet_loss_ratio = 0.30;
    profile.min_jitter_ms = 10;
    profile.max_jitter_ms = 50;
    chaos.set_profile(profile);

    constexpr int kTrials = 20000;
    for (int i = 0; i < kTrials; ++i) {
        std::uint32_t delay_ms = 0;
        const bool sent = chaos.should_send(delay_ms);
        if (sent) REQUIRE(delay_ms >= profile.min_jitter_ms);
        if (sent) REQUIRE(delay_ms <= profile.max_jitter_ms);
    }

    const auto stats = chaos.stats();
    REQUIRE(stats.sent + stats.dropped == kTrials);
    const double measured_ratio = static_cast<double>(stats.dropped) / kTrials;
    REQUIRE(measured_ratio == Approx(0.30).margin(0.02));
}

TEST_CASE("run_network_verification delivers all TCP frames under injected UDP chaos",
          "[net_cluster][verification-gate]") {
    pregel::net::NetworkVerificationConfig config;
    config.num_workers = 4;
    config.tcp_messages_per_worker = 15;
    config.heartbeats_per_worker = 120;
    config.heartbeat_interval_ms = 2;
    config.chaos.packet_loss_ratio = 0.20;
    config.chaos.min_jitter_ms = 5;
    config.chaos.max_jitter_ms = 20;

    const auto report = pregel::net::run_network_verification(config);

    REQUIRE(report.workers.size() == 4);
    REQUIRE(report.all_tcp_delivered);
    REQUIRE(report.loss_ratio_plausible);
    for (const auto& w : report.workers) {
        REQUIRE(w.tcp_messages_received == config.tcp_messages_per_worker);
    }
}

TEST_CASE("run_network_verification sees near-zero UDP loss with chaos disabled", "[net_cluster]") {
    pregel::net::NetworkVerificationConfig config;
    config.num_workers = 2;
    config.tcp_messages_per_worker = 10;
    config.heartbeats_per_worker = 100;
    config.heartbeat_interval_ms = 2;
    config.chaos.packet_loss_ratio = 0.0;

    const auto report = pregel::net::run_network_verification(config);

    REQUIRE(report.all_tcp_delivered);
    for (const auto& w : report.workers) {
        REQUIRE(w.udp_heartbeats_received == w.udp_heartbeats_sent);
        REQUIRE(w.udp_gap_count == 0);
    }
}

// === Phase 4: distributed BSP engine, partitioning, checkpoint/recovery ===

namespace {

std::size_t count_distance_mismatches(const std::vector<double>& baseline, const std::vector<double>& got) {
    std::size_t mismatches = 0;
    for (std::size_t v = 0; v < baseline.size(); ++v) {
        const bool both_unreachable = baseline[v] == kInfinity && got[v] == kInfinity;
        const bool close_enough = !both_unreachable && std::abs(baseline[v] - got[v]) < 1e-6;
        if (!both_unreachable && !close_enough) ++mismatches;
    }
    return mismatches;
}

} // namespace

TEST_CASE("owner_of hash partitioning distributes vertices roughly evenly", "[partitioner]") {
    constexpr std::size_t n = 10000, workers = 4;
    std::vector<std::size_t> counts(workers, 0);
    for (std::size_t v = 0; v < n; ++v) {
        ++counts[pregel::master::owner_of(v, n, workers, pregel::master::PartitionScheme::HASH)];
    }
    for (std::size_t c : counts) {
        REQUIRE(c > n / workers / 2);      // no worker starved
        REQUIRE(c < n / workers * 3 / 2);  // no worker overloaded
    }
}

TEST_CASE("owner_of range partitioning creates contiguous, monotonic blocks", "[partitioner]") {
    constexpr std::size_t n = 1000, workers = 4;
    REQUIRE(pregel::master::owner_of(0, n, workers, pregel::master::PartitionScheme::RANGE) == 0);
    REQUIRE(pregel::master::owner_of(n - 1, n, workers, pregel::master::PartitionScheme::RANGE) == workers - 1);

    std::size_t last_owner = 0;
    for (std::size_t v = 0; v < n; ++v) {
        const auto owner = pregel::master::owner_of(v, n, workers, pregel::master::PartitionScheme::RANGE);
        REQUIRE(owner >= last_owner); // non-decreasing as v increases -- contiguous blocks
        last_owner = owner;
    }
}

TEST_CASE("partition_graph splits every edge into exactly the owning shard", "[partitioner]") {
    auto graph = generate_erdos_renyi(300, 0.03, /*directed=*/true, 1.0, 10.0, /*seed=*/21);
    auto shards = pregel::master::partition_graph(graph, 4, pregel::master::PartitionScheme::HASH);

    REQUIRE(shards.size() == 4);

    std::size_t total_owned = 0, total_edges = 0;
    for (const auto& shard : shards) {
        total_owned += shard.owned_vertices.size();
        total_edges += shard.subgraph.num_edges();
        for (std::size_t v : shard.owned_vertices) {
            REQUIRE(shard.subgraph.neighbors(v).size() == graph.neighbors(v).size());
        }
    }
    REQUIRE(total_owned == graph.num_vertices()); // every vertex owned by exactly one shard
    REQUIRE(total_edges == graph.num_edges());     // every edge kept, in its FROM vertex's shard
}

TEST_CASE("Distributed SSSP matches the Phase 1 Dijkstra baseline (hash partitioning, 4 workers)",
          "[bsp][verification-gate]") {
    auto graph = generate_erdos_renyi(1500, 0.006, /*directed=*/true, 1.0, 20.0, /*seed=*/303);
    auto baseline = dijkstra(graph, 0);

    pregel::master::BspConfig config;
    config.num_workers = 4;
    config.scheme = pregel::master::PartitionScheme::HASH;
    config.algorithm = pregel::master::AlgorithmMode::SSSP_EARLY_HALT;
    config.source = 0;

    auto report = pregel::master::run_distributed_bsp(graph, config);

    REQUIRE(report.converged);
    REQUIRE(report.distance.size() == graph.num_vertices());
    REQUIRE(count_distance_mismatches(baseline.distance, report.distance) == 0);
}

TEST_CASE("Distributed SSSP matches the baseline with range partitioning and 2 workers", "[bsp]") {
    auto graph = generate_erdos_renyi(600, 0.015, /*directed=*/true, 1.0, 15.0, /*seed=*/404);
    auto baseline = dijkstra(graph, 0);

    pregel::master::BspConfig config;
    config.num_workers = 2;
    config.scheme = pregel::master::PartitionScheme::RANGE;
    config.algorithm = pregel::master::AlgorithmMode::SSSP_EARLY_HALT;
    config.source = 0;

    auto report = pregel::master::run_distributed_bsp(graph, config);

    REQUIRE(report.converged);
    REQUIRE(count_distance_mismatches(baseline.distance, report.distance) == 0);
}

TEST_CASE("Distributed Bellman-Ford matches the baseline on negative edges without a cycle", "[bsp]") {
    AdjacencyListGraph graph(4, /*directed=*/true);
    graph.add_edge(0, 1, 4);
    graph.add_edge(0, 2, 5);
    graph.add_edge(1, 2, -3);
    graph.add_edge(2, 3, 2);
    graph.finalize();

    auto baseline = bellman_ford(graph, 0);
    REQUIRE_FALSE(baseline.has_negative_cycle);

    pregel::master::BspConfig config;
    config.num_workers = 2;
    config.algorithm = pregel::master::AlgorithmMode::SSSP_BELLMAN_FORD;
    config.source = 0;

    auto report = pregel::master::run_distributed_bsp(graph, config);

    REQUIRE_FALSE(report.has_negative_cycle);
    REQUIRE(count_distance_mismatches(baseline.distance, report.distance) == 0);
}

TEST_CASE("Distributed Bellman-Ford detects a negative cycle reachable from the source", "[bsp]") {
    AdjacencyListGraph graph(3, /*directed=*/true);
    graph.add_edge(0, 1, 1);
    graph.add_edge(1, 2, -1);
    graph.add_edge(2, 0, -1); // cycle weight: -1
    graph.finalize();

    pregel::master::BspConfig config;
    config.num_workers = 2;
    config.algorithm = pregel::master::AlgorithmMode::SSSP_BELLMAN_FORD;
    config.source = 0;
    config.max_supersteps = 50; // small graph: bail out quickly if detection logic is wrong

    auto report = pregel::master::run_distributed_bsp(graph, config);

    REQUIRE(report.has_negative_cycle);
}

TEST_CASE("Distributed A* reaches the same target distance as Dijkstra", "[bsp]") {
    auto spatial = generate_spatial_graph(400, /*k_nearest=*/6, /*area_size=*/800.0, /*seed=*/55);
    const std::size_t source = 0, target = 399;

    auto baseline = dijkstra(spatial.graph, source);
    REQUIRE(baseline.distance[target] != kInfinity); // test graph must actually connect these

    pregel::master::BspConfig config;
    config.num_workers = 3;
    config.algorithm = pregel::master::AlgorithmMode::POINT_TO_POINT_ASTAR;
    config.source = source;
    config.target = target;
    config.x_coords = &spatial.x;
    config.y_coords = &spatial.y;

    auto report = pregel::master::run_distributed_bsp(spatial.graph, config);

    REQUIRE(report.converged);
    REQUIRE(report.distance[target] == Approx(baseline.distance[target]));
}

TEST_CASE("run_distributed_bsp recovers from a killed worker and still matches the baseline",
          "[bsp][fault-tolerance][verification-gate]") {
    auto graph = generate_erdos_renyi(2500, 0.004, /*directed=*/true, 1.0, 20.0, /*seed=*/606);
    auto baseline = dijkstra(graph, 0);

    pregel::master::BspConfig config;
    config.num_workers = 4;
    config.algorithm = pregel::master::AlgorithmMode::SSSP_EARLY_HALT;
    config.source = 0;
    config.checkpoint_interval = 2;
    config.kill_worker_slot = 1;
    config.kill_at_superstep = 3;

    auto report = pregel::master::run_distributed_bsp(graph, config);

    REQUIRE(report.recovery_occurred);
    REQUIRE(report.converged);
    REQUIRE(count_distance_mismatches(baseline.distance, report.distance) == 0);
}

TEST_CASE(
    "Distributed SSSP scales to a 100,000-vertex graph with 100% parity against the baseline "
    "(Phase 4 verification gate)",
    "[bsp][verification-gate][slow]") {
    // generate_erdos_renyi is O(V^2) and generate_spatial_graph's k-NN
    // structure has O(sqrt(V)) hop-diameter no matter how the area is
    // sized -- both unusable at 10^5 vertices for a test that also has to
    // run in reasonable wall-clock time, since this project's star-topology
    // BSP engine pays a real per-superstep round-trip cost and a large
    // hop-diameter directly means hundreds of supersteps. Promoted to
    // graphlib (include/graph_generator.hpp) since Phase 7's benchmark
    // suite needs the same scalability to reach its 10k/100k/1M-edge tiers.
    auto graph = generate_random_sparse_graph(100000, /*avg_degree=*/8, 1.0, 20.0, /*seed=*/909);
    auto baseline = dijkstra(graph, 0);

    pregel::master::BspConfig config;
    config.num_workers = 4;
    config.scheme = pregel::master::PartitionScheme::HASH;
    config.algorithm = pregel::master::AlgorithmMode::SSSP_EARLY_HALT;
    config.source = 0;

    auto report = pregel::master::run_distributed_bsp(graph, config);

    REQUIRE(report.converged);
    REQUIRE(count_distance_mismatches(baseline.distance, report.distance) == 0);
}

// === Phase 5: deterministic AI control-plane agent =========================

namespace {

bool audit_log_has(const std::vector<std::string>& audit_log, const std::string& needle) {
    for (const auto& line : audit_log) {
        if (line.find(needle) != std::string::npos) return true;
    }
    return false;
}

} // namespace

TEST_CASE("Phase 5 agent detects a sustained straggler and migrates boundary vertices "
          "(verification gate)",
          "[agent][verification-gate]") {
    auto graph = generate_erdos_renyi(2000, 0.006, /*directed=*/true, 1.0, 20.0, /*seed=*/707);
    auto baseline = dijkstra(graph, 0);

    // num_workers must exceed 5 here: with the TRD's mu+2*sigma formula
    // computed OVER the straggler itself (Section 6.1), a lone outlier
    // among N-1 near-zero-latency peers can only ever push mu+2*sigma to
    // ~(1 + 2*sqrt(N-1))/N times its own value -- which is >= itself for
    // N<=5 (the outlier inflates its own sigma enough to escape its own
    // threshold) and only drops below itself once N>5. The TRD's own
    // worked example (Section 6.3) implicitly assumes every worker has
    // some real baseline latency, not exactly zero; this synthetic graph
    // converges too fast for the three "healthy" workers to accumulate
    // any, so a larger cluster is used to keep the test's arithmetic
    // honest rather than relying on incidental noise to clear the bar.
    pregel::master::BspConfig managed;
    managed.num_workers = 8;
    managed.source = 0;
    managed.inject_latency_worker_slot = 1; // "Worker 2" in the TRD's 1-indexed demo language
    managed.inject_latency_ms = 250;        // exactly the TRD's verification-gate figure
    managed.inject_latency_from_superstep = 0;

    const auto managed_start = std::chrono::steady_clock::now();
    auto managed_report = pregel::master::run_distributed_bsp(graph, managed);
    const double managed_ms =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - managed_start).count();

    REQUIRE(managed_report.converged);
    REQUIRE(count_distance_mismatches(baseline.distance, managed_report.distance) == 0);

    // The literal claim: the agent logged MIGRATE_BOUNDARY_NODES for the
    // injected straggler (slot 1), shifting its frontier to slot 2.
    REQUIRE(audit_log_has(managed_report.audit_log, "\"action\":\"MIGRATE_BOUNDARY_NODES\""));
    REQUIRE(audit_log_has(managed_report.audit_log, "\"worker_id\":1"));
    REQUIRE(audit_log_has(managed_report.audit_log, "\"target_worker\":2"));

    // Runtime comparison against an unmanaged run is reported, not strictly
    // asserted -- wall-clock timing on shared/CI-like hardware is
    // inherently noisy, and the deterministic claims above (a real
    // migration happened, correctness held) are the reliable regression
    // signal. This still runs the same injected-latency scenario with the
    // agent off, so the comparison is real, just not gated on as a pass/fail.
    pregel::master::BspConfig unmanaged = managed;
    unmanaged.enable_ai_agent = false;
    const auto unmanaged_start = std::chrono::steady_clock::now();
    auto unmanaged_report = pregel::master::run_distributed_bsp(graph, unmanaged);
    const double unmanaged_ms =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - unmanaged_start).count();

    REQUIRE(count_distance_mismatches(baseline.distance, unmanaged_report.distance) == 0);
    INFO("managed (agent on): " << managed_ms << " ms, " << managed_report.total_supersteps << " supersteps");
    INFO("unmanaged (agent off): " << unmanaged_ms << " ms, " << unmanaged_report.total_supersteps
                                    << " supersteps");
    SUCCEED();
}

TEST_CASE("REDUCE_BATCH_SIZE caps a congested worker's dispatch without losing any relaxation",
          "[agent]") {
    auto graph = generate_erdos_renyi(400, 0.02, /*directed=*/true, 1.0, 20.0, /*seed=*/808);
    auto baseline = dijkstra(graph, 0);

    pregel::master::BspConfig config;
    config.num_workers = 4;
    config.source = 0;
    config.max_queue_depth = 15; // small on purpose: a real batch trips congestion, but the
                                  // repeated halving doesn't crawl toward a 1-message-per-round floor

    auto report = pregel::master::run_distributed_bsp(graph, config);

    REQUIRE(report.converged);
    REQUIRE(count_distance_mismatches(baseline.distance, report.distance) == 0);
    REQUIRE(audit_log_has(report.audit_log, "\"action\":\"REDUCE_BATCH_SIZE\""));
}

TEST_CASE("TRIGGER_CHECKPOINT fires when a worker's heartbeat loss ratio spikes", "[agent]") {
    auto graph = generate_erdos_renyi(1000, 0.01, /*directed=*/true, 1.0, 20.0, /*seed=*/909);
    auto baseline = dijkstra(graph, 0);

    pregel::master::BspConfig config;
    config.num_workers = 3;
    config.source = 0;
    config.heartbeat_chaos.packet_loss_ratio = 0.5; // well past the 0.15 TRD threshold

    auto report = pregel::master::run_distributed_bsp(graph, config);

    REQUIRE(report.converged);
    REQUIRE(count_distance_mismatches(baseline.distance, report.distance) == 0);
    REQUIRE(audit_log_has(report.audit_log, "\"action\":\"TRIGGER_CHECKPOINT\""));
}

TEST_CASE("FAILOVER_WORKER is logged through the same audit trail as a killed worker's recovery",
          "[agent][fault-tolerance]") {
    auto graph = generate_erdos_renyi(1500, 0.006, /*directed=*/true, 1.0, 20.0, /*seed=*/1010);
    auto baseline = dijkstra(graph, 0);

    pregel::master::BspConfig config;
    config.num_workers = 4;
    config.source = 0;
    config.checkpoint_interval = 2;
    config.kill_worker_slot = 2;
    config.kill_at_superstep = 3;

    auto report = pregel::master::run_distributed_bsp(graph, config);

    REQUIRE(report.recovery_occurred);
    REQUIRE(report.converged);
    REQUIRE(count_distance_mismatches(baseline.distance, report.distance) == 0);
    REQUIRE(audit_log_has(report.audit_log, "\"action\":\"FAILOVER_WORKER\""));
    REQUIRE(audit_log_has(report.audit_log, "\"worker_id\":2"));
}
