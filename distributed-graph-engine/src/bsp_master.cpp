// Star-topology BSP coordinator: every worker only ever talks to the
// master, never to another worker. The master owns BULK_MESSAGE_EMIT
// routing and the HALT_CHECK decision; COMPUTE_LOCAL happens inside each
// worker (bsp_worker.cpp). This trades the network hop a "local" message
// would otherwise skip (sender and target owned by the same worker still
// round-trips through the master) for a dramatically simpler, single
// source-of-truth implementation -- the master always has the complete,
// authoritative distance vector, which is what makes checkpointing,
// convergence detection, and A*'s upper-bound pruning all straightforward
// rather than needing a distributed-consensus story of their own. Real
// Pregel systems apply local messages without the round trip; this is a
// deliberate, documented simplification for a project of this scope.
#include "bsp_master.hpp"

#include <sys/epoll.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <random>
#include <stdexcept>
#include <thread>
#include <unordered_map>
#include <unordered_set>

#include "agent_protocol.hpp"
#include "bsp_worker.hpp"
#include "epoll_event_loop.hpp"
#include "frame_reader.hpp"
#include "protocol.hpp"
#include "shm_graph_view.hpp"
#include "tcp_socket.hpp"
#include "udp_socket.hpp"

namespace pregel::master {

using Clock = std::chrono::steady_clock;
using pregel::net::EpollEventLoop;
using pregel::net::FrameReader;
using pregel::net::MsgType;
using pregel::net::PROTOCOL_MAGIC;
using pregel::net::TcpSocket;
using pregel::net::UdpSocket;
using pregel::net::UDPTelemetryPacket;
using pregel::net::WireHeader;

namespace {

bool send_frame(TcpSocket& sock, MsgType type, const void* payload, std::size_t len) {
    WireHeader header;
    header.msg_type = static_cast<std::uint16_t>(type);
    header.payload_len = static_cast<std::uint32_t>(len);
    header.seq_num = 0;
    header.encode();

    std::vector<std::byte> buf(sizeof(header) + len);
    std::memcpy(buf.data(), &header, sizeof(header));
    if (len > 0) std::memcpy(buf.data() + sizeof(header), payload, len);

    std::size_t sent = 0;
    int stalls = 0;
    while (sent < buf.size()) {
        const ssize_t n = sock.send_raw(buf.data() + sent, buf.size() - sent);
        if (n > 0) {
            sent += static_cast<std::size_t>(n);
            stalls = 0;
        } else if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
            // The master's TCP sockets are non-blocking (epoll-driven), so a
            // full send buffer needs a retry rather than a blocking write.
            // A bounded sleep-retry loop instead of full EPOLLOUT-driven
            // buffering: simpler, and fine for this project's payload sizes
            // over loopback -- see this file's top comment on scope trade-offs.
            if (++stalls > 20000) return false;
            std::this_thread::sleep_for(std::chrono::microseconds(200));
        } else {
            return false;
        }
    }
    return true;
}

std::filesystem::path checkpoint_dir(std::uint64_t run_id) {
    return std::filesystem::temp_directory_path() / "pregel_checkpoints" / ("run_" + std::to_string(run_id));
}

void write_master_checkpoint(std::uint64_t run_id, std::size_t superstep,
                              const std::vector<double>& distance) {
    namespace fs = std::filesystem;
    const fs::path dir = checkpoint_dir(run_id);
    fs::create_directories(dir);
    std::ofstream out(dir / ("master_superstep_" + std::to_string(superstep) + ".ckpt"), std::ios::binary);

    std::uint64_t count = 0;
    for (double d : distance) {
        if (d != pregel::graph::kInfinity) ++count;
    }
    out.write(reinterpret_cast<const char*>(&count), sizeof(count));
    for (std::size_t v = 0; v < distance.size(); ++v) {
        if (distance[v] == pregel::graph::kInfinity) continue;
        const std::uint64_t id = v;
        out.write(reinterpret_cast<const char*>(&id), sizeof(id));
        out.write(reinterpret_cast<const char*>(&distance[v]), sizeof(double));
    }
}

std::vector<double> read_master_checkpoint(std::uint64_t run_id, std::size_t superstep, std::size_t n) {
    std::vector<double> result(n, pregel::graph::kInfinity);
    const auto path = checkpoint_dir(run_id) / ("master_superstep_" + std::to_string(superstep) + ".ckpt");
    std::ifstream in(path, std::ios::binary);
    if (!in) return result;

    std::uint64_t count = 0;
    in.read(reinterpret_cast<char*>(&count), sizeof(count));
    for (std::uint64_t i = 0; i < count; ++i) {
        std::uint64_t id;
        double dist;
        in.read(reinterpret_cast<char*>(&id), sizeof(id));
        in.read(reinterpret_cast<char*>(&dist), sizeof(dist));
        if (id < n) result[id] = dist;
    }
    return result;
}

struct WorkerConn {
    TcpSocket sock;
    FrameReader reader;
    std::size_t slot = 0;
};

} // namespace

BspRunReport run_distributed_bsp(const pregel::graph::AdjacencyListGraph& graph, const BspConfig& config) {
    // Without this, a worker that exits or drops its connection while the
    // master still has a send in flight (e.g. mid-way through a large
    // CMD_INIT_GRAPH payload) delivers SIGPIPE to the master, whose default
    // disposition is to terminate the whole process -- bsp_worker.cpp
    // already ignores it for the same reason; the master needs its own.
    signal(SIGPIPE, SIG_IGN);

    if (config.algorithm == AlgorithmMode::POINT_TO_POINT_ASTAR) {
        if (!config.target || !config.x_coords || !config.y_coords) {
            throw std::invalid_argument("POINT_TO_POINT_ASTAR requires target + x_coords + y_coords");
        }
    }

    const std::size_t n = graph.num_vertices();
    BspRunReport report;

    auto shards = partition_graph(graph, config.num_workers, config.scheme);

    auto listener = TcpSocket::listen(0);
    auto telemetry = UdpSocket::bind(0);
    const std::uint16_t tcp_port = listener.local_port();
    const std::uint16_t udp_port = telemetry.local_port();
    const std::uint64_t run_id = std::random_device{}();

    EpollEventLoop loop;
    std::unordered_map<int, WorkerConn> connections;
    std::unordered_map<std::size_t, int> slot_to_fd;
    std::deque<std::size_t> pending_shard_assignments;
    std::vector<std::pair<std::size_t, pid_t>> children;

    std::vector<bool> barrier_reached(config.num_workers, false);
    std::vector<std::vector<RelaxMessage>> incoming_relax(config.num_workers);
    std::vector<bool> checkpoint_acked(config.num_workers, false);

    // --- Phase 5 agent state --------------------------------------------
    // Live ownership: shards[] stays the record the master resends on any
    // (re)init, so it's kept in sync on every migration; current_owned[]
    // mirrors shards[*].owned_vertices for quick degree-sort access.
    // ownership_overrides lets routing consult "who owns v right now"
    // without recomputing it from scratch when nothing has moved.
    std::vector<std::vector<std::size_t>> current_owned(config.num_workers);
    for (std::size_t w = 0; w < config.num_workers; ++w) current_owned[w] = shards[w].owned_vertices;
    std::unordered_map<std::size_t, std::size_t> ownership_overrides;

    std::vector<double> ewma_latency_ms(config.num_workers, 0.0);
    std::vector<std::size_t> consecutive_straggler(config.num_workers, 0);
    std::vector<std::size_t> max_batch_size(config.num_workers, std::numeric_limits<std::size_t>::max());
    std::vector<std::vector<RelaxMessage>> batch_carryover(config.num_workers);
    Clock::time_point dispatch_started;
    bool force_checkpoint_this_round = false;

    struct HeartbeatStats {
        std::uint32_t last_seq = std::numeric_limits<std::uint32_t>::max();
        std::uint64_t received = 0;
        std::uint64_t gaps = 0;
    };
    std::vector<HeartbeatStats> heartbeat_stats(config.num_workers);

    auto poll_until = [&](const std::function<bool()>& predicate, int deadline_ms) {
        const auto deadline = Clock::now() + std::chrono::milliseconds(deadline_ms);
        while (!predicate()) {
            if (Clock::now() > deadline) return false;
            loop.poll_once(20);
        }
        return true;
    };

    auto send_init_graph = [&](TcpSocket& sock, std::size_t slot,
                                MsgType type = MsgType::CMD_INIT_GRAPH) {
        const auto& shard = shards[slot];
        InitGraphHeader hdr{};
        hdr.worker_id = static_cast<std::uint32_t>(slot);
        hdr.checkpoint_interval = static_cast<std::uint32_t>(config.checkpoint_interval);
        hdr.run_id = run_id;
        if (config.inject_latency_worker_slot && *config.inject_latency_worker_slot == slot) {
            hdr.inject_latency_ms = config.inject_latency_ms;
            hdr.inject_latency_from_superstep = static_cast<std::uint32_t>(config.inject_latency_from_superstep);
        }
        const std::uint64_t owned_count = shard.owned_vertices.size();
        const std::size_t shm_size = pregel::worker::compute_shm_size(shard.subgraph);

        std::vector<std::byte> payload(sizeof(hdr) + sizeof(owned_count) +
                                        owned_count * sizeof(std::uint64_t) + shm_size);
        std::size_t off = 0;
        std::memcpy(payload.data() + off, &hdr, sizeof(hdr));
        off += sizeof(hdr);
        std::memcpy(payload.data() + off, &owned_count, sizeof(owned_count));
        off += sizeof(owned_count);
        for (std::size_t v : shard.owned_vertices) {
            const std::uint64_t gid = v;
            std::memcpy(payload.data() + off, &gid, sizeof(gid));
            off += sizeof(gid);
        }
        pregel::worker::serialize_to_shm(shard.subgraph, payload.data() + off);

        send_frame(sock, type, payload.data(), payload.size());
    };

    auto handle_frame = [&](std::size_t slot, MsgType type, const std::byte* payload, std::size_t len) {
        if (type == MsgType::MSG_VERTEX_DATA_BULK) {
            if (len < sizeof(RelaxBatchHeader)) return;
            RelaxBatchHeader hdr;
            std::memcpy(&hdr, payload, sizeof(hdr));
            std::vector<RelaxMessage>& out = incoming_relax[slot];
            out.resize(hdr.message_count);
            if (hdr.message_count > 0) {
                // An empty vector's data() may be null; memcpy's parameters
                // are non-null even for a zero-length copy, so this branch
                // isn't just an optimization.
                std::memcpy(out.data(), payload + sizeof(hdr), hdr.message_count * sizeof(RelaxMessage));
            }
        } else if (type == MsgType::NOTIFY_BARRIER_REACH) {
            barrier_reached[slot] = true;
            // TRD Section 6.1: L_bar_t(w) = alpha*L_t(w) + (1-alpha)*L_bar_{t-1}(w). Measured
            // at the master (dispatch -> this barrier-reach), not self-reported by the worker --
            // a straggler's own clock isn't the thing being diagnosed here.
            const double measured_ms =
                std::chrono::duration<double, std::milli>(Clock::now() - dispatch_started).count();
            ewma_latency_ms[slot] =
                config.ewma_alpha * measured_ms + (1.0 - config.ewma_alpha) * ewma_latency_ms[slot];
        } else if (type == MsgType::NOTIFY_CHECKPOINT_ACK) {
            checkpoint_acked[slot] = true;
        }
    };

    auto close_connection = [&](int fd) {
        const auto it = connections.find(fd);
        if (it != connections.end()) {
            const std::size_t slot = it->second.slot;
            const auto sit = slot_to_fd.find(slot);
            if (sit != slot_to_fd.end() && sit->second == fd) slot_to_fd.erase(sit);
        }
        loop.remove(fd);
        connections.erase(fd); // destructor closes the fd
    };

    EpollEventLoop::Callback on_tcp_readable = [&](int fd, std::uint32_t) {
        std::array<std::byte, 65536> scratch{};
        for (;;) {
            const auto it = connections.find(fd);
            if (it == connections.end()) return;
            const ssize_t n = it->second.sock.recv_raw(scratch.data(), scratch.size());
            if (n > 0) {
                const std::size_t slot = it->second.slot;
                const bool ok = it->second.reader.feed_bytes(
                    scratch.data(), static_cast<std::size_t>(n),
                    [&](MsgType type, std::uint32_t, const std::byte* payload, std::size_t len) {
                        handle_frame(slot, type, payload, len);
                    });
                if (!ok) {
                    close_connection(fd);
                    return;
                }
                if (static_cast<std::size_t>(n) < scratch.size()) return;
                continue;
            }
            if (n == 0) close_connection(fd);
            return;
        }
    };

    loop.add(listener.fd(), EPOLLIN, [&](int, std::uint32_t) {
        for (;;) {
            TcpSocket client = listener.accept();
            if (!client.valid()) return;
            if (pending_shard_assignments.empty()) continue; // unexpected extra connection: ignore

            const std::size_t slot = pending_shard_assignments.front();
            pending_shard_assignments.pop_front();
            const int cfd = client.fd();
            connections.emplace(cfd, WorkerConn{std::move(client), FrameReader{}, slot});
            slot_to_fd[slot] = cfd;
            loop.add(cfd, EPOLLIN, on_tcp_readable);
            send_init_graph(connections.at(cfd).sock, slot);
        }
    });

    std::unordered_map<std::uint32_t, Clock::time_point> last_heartbeat;
    loop.add(telemetry.fd(), EPOLLIN, [&](int, std::uint32_t) {
        std::array<std::byte, 512> scratch{};
        for (;;) {
            std::uint16_t sender_port = 0;
            const auto n = telemetry.recv_from(scratch.data(), scratch.size(), sender_port);
            if (!n) return;
            if (*n < sizeof(WireHeader) + sizeof(UDPTelemetryPacket)) continue;

            WireHeader header;
            std::memcpy(&header, scratch.data(), sizeof(header));
            header.decode();
            if (header.magic != PROTOCOL_MAGIC ||
                static_cast<MsgType>(header.msg_type) != MsgType::TELEMETRY_HEARTBEAT) {
                continue;
            }
            UDPTelemetryPacket pkt;
            std::memcpy(&pkt, scratch.data() + sizeof(header), sizeof(pkt));
            pkt.decode();
            last_heartbeat[pkt.worker_id] = Clock::now();

            if (pkt.worker_id < heartbeat_stats.size()) {
                auto& hb = heartbeat_stats[pkt.worker_id];
                if (hb.last_seq != std::numeric_limits<std::uint32_t>::max() &&
                    header.seq_num > hb.last_seq + 1) {
                    hb.gaps += header.seq_num - hb.last_seq - 1;
                }
                hb.last_seq = header.seq_num;
                ++hb.received;
            }
        }
    });

    auto spawn_worker_for_slot = [&](std::size_t slot) {
        const pid_t pid = fork();
        if (pid < 0) throw std::runtime_error("run_distributed_bsp: fork failed");
        if (pid == 0) {
            _exit(bsp_worker_main(tcp_port, udp_port, &config.heartbeat_chaos));
        }
        children.push_back({slot, pid});
        pending_shard_assignments.push_back(slot);
    };

    for (std::size_t w = 0; w < config.num_workers; ++w) spawn_worker_for_slot(w);
    if (!poll_until([&] { return pending_shard_assignments.empty() && slot_to_fd.size() == config.num_workers; },
                     10000)) {
        throw std::runtime_error("run_distributed_bsp: workers failed to connect in time");
    }

    std::vector<double> master_distance(n, pregel::graph::kInfinity);
    master_distance[config.source] = 0.0;

    auto heuristic = [&](std::size_t v) {
        const double dx = (*config.x_coords)[v] - (*config.x_coords)[*config.target];
        const double dy = (*config.y_coords)[v] - (*config.y_coords)[*config.target];
        return std::sqrt(dx * dx + dy * dy);
    };

    auto try_accept_relaxation = [&](const RelaxMessage& msg) {
        if (msg.target_vertex >= n || msg.distance >= master_distance[msg.target_vertex]) return false;
        if (config.algorithm == AlgorithmMode::POINT_TO_POINT_ASTAR) {
            const double f = msg.distance + heuristic(msg.target_vertex);
            if (f >= master_distance[*config.target]) return false;
        }
        master_distance[msg.target_vertex] = msg.distance;
        return true;
    };

    // Who owns v right now -- consults migrations first, falls back to the
    // deterministic partition function for anything never migrated.
    auto current_owner = [&](std::size_t v) {
        const auto it = ownership_overrides.find(v);
        return it != ownership_overrides.end() ? it->second : owner_of(v, n, config.num_workers, config.scheme);
    };

    auto do_checkpoint = [&](std::size_t superstep) {
        checkpoint_acked.assign(config.num_workers, false);
        for (auto& [fd, conn] : connections) {
            const CheckpointPayload cp{static_cast<std::uint32_t>(superstep)};
            send_frame(conn.sock, MsgType::CMD_CHECKPOINT_SAVE, &cp, sizeof(cp));
        }
        poll_until([&] { return std::all_of(checkpoint_acked.begin(), checkpoint_acked.end(),
                                             [](bool b) { return b; }); },
                   3000);
        write_master_checkpoint(run_id, superstep, master_distance);
    };

    std::size_t last_checkpoint_superstep = 0;
    do_checkpoint(0);

    std::vector<std::vector<RelaxMessage>> next_updates(config.num_workers);
    next_updates[owner_of(config.source, n, config.num_workers, config.scheme)].push_back(
        RelaxMessage{config.source, config.source, 0.0});

    auto dispatch_superstep = [&](std::size_t superstep) {
        dispatch_started = Clock::now();
        for (auto& [fd, conn] : connections) {
            const std::size_t slot = conn.slot;
            auto& updates = next_updates[slot];
            if (!batch_carryover[slot].empty()) {
                updates.insert(updates.begin(), batch_carryover[slot].begin(), batch_carryover[slot].end());
                batch_carryover[slot].clear();
            }

            // REDUCE_BATCH_SIZE's actual effect: cap how much of this
            // worker's pending queue goes out this round, carrying the rest
            // to the next dispatch instead of dropping it.
            std::size_t send_count = updates.size();
            if (send_count > max_batch_size[slot]) {
                batch_carryover[slot].assign(updates.begin() + static_cast<std::ptrdiff_t>(max_batch_size[slot]),
                                              updates.end());
                send_count = max_batch_size[slot];
            }

            const StartSuperstepHeader hdr{static_cast<std::uint32_t>(superstep),
                                            static_cast<std::uint32_t>(send_count)};
            std::vector<std::byte> payload(sizeof(hdr) + send_count * sizeof(RelaxMessage));
            std::memcpy(payload.data(), &hdr, sizeof(hdr));
            if (send_count > 0) {
                std::memcpy(payload.data() + sizeof(hdr), updates.data(), send_count * sizeof(RelaxMessage));
            }
            send_frame(conn.sock, MsgType::CMD_START_SUPERSTEP, payload.data(), payload.size());
        }
    };

    auto wait_for_barrier = [&]() -> std::optional<std::size_t> {
        barrier_reached.assign(config.num_workers, false);
        incoming_relax.assign(config.num_workers, {});
        const bool ok = poll_until(
            [&] { return std::all_of(barrier_reached.begin(), barrier_reached.end(),
                                      [](bool b) { return b; }); },
            3000);
        if (ok) return std::nullopt;
        for (std::size_t s = 0; s < config.num_workers; ++s) {
            if (!barrier_reached[s]) return s;
        }
        return std::nullopt;
    };

    auto recover_from_failure = [&](std::size_t dead_slot) {
        master_distance = read_master_checkpoint(run_id, last_checkpoint_superstep, n);

        next_updates.assign(config.num_workers, {});
        for (std::size_t v = 0; v < n; ++v) {
            if (master_distance[v] == pregel::graph::kInfinity) continue;
            next_updates[current_owner(v)].push_back(RelaxMessage{v, v, master_distance[v]});
        }

        // A replacement worker starts with no performance history of its own.
        ewma_latency_ms[dead_slot] = 0.0;
        consecutive_straggler[dead_slot] = 0;
        max_batch_size[dead_slot] = std::numeric_limits<std::size_t>::max();
        batch_carryover[dead_slot].clear();

        // Reset every surviving worker's local state (it holds only
        // transient per-round data, no independent checkpoint of its own
        // that recovery relies on -- the master's snapshot is authoritative).
        for (auto& [fd, conn] : connections) {
            if (conn.slot != dead_slot) send_init_graph(conn.sock, conn.slot);
        }

        // Reap the dead worker (SIGKILL first in case it's merely
        // unresponsive rather than already gone) and drop its connection.
        for (auto& [slot, pid] : children) {
            if (slot == dead_slot) {
                int status = 0;
                const pid_t reaped = waitpid(pid, &status, WNOHANG);
                if (reaped == 0) {
                    kill(pid, SIGKILL);
                    waitpid(pid, &status, 0);
                    std::cerr << "run_distributed_bsp: worker " << dead_slot << " (pid " << pid
                              << ") unresponsive, force-killed\n";
                } else if (reaped == pid) {
                    if (WIFSIGNALED(status)) {
                        std::cerr << "run_distributed_bsp: worker " << dead_slot << " (pid " << pid
                                  << ") died from signal " << WTERMSIG(status) << " (" << strsignal(WTERMSIG(status))
                                  << ")\n";
                    } else if (WIFEXITED(status) && WEXITSTATUS(status) != 0) {
                        std::cerr << "run_distributed_bsp: worker " << dead_slot << " (pid " << pid
                                  << ") exited with code " << WEXITSTATUS(status) << "\n";
                    }
                }
            }
        }
        const auto sit = slot_to_fd.find(dead_slot);
        if (sit != slot_to_fd.end()) close_connection(sit->second);

        spawn_worker_for_slot(dead_slot);
        if (!poll_until([&] { return slot_to_fd.count(dead_slot) > 0; }, 10000)) {
            throw std::runtime_error("run_distributed_bsp: replacement worker failed to connect");
        }
    };

    auto log_agent_action = [&](std::size_t superstep, std::size_t worker_id, AgentAction action,
                                 double loss_ratio, double ewma_ms, double cluster_mean, double cluster_stddev,
                                 std::string justification, std::size_t migrated_count = 0,
                                 std::optional<std::size_t> target_worker = std::nullopt) {
        const AgentMetrics metrics{ewma_ms, cluster_mean, cluster_stddev, loss_ratio};
        const AgentDecisionParameters params{migrated_count, target_worker};
        const auto ts_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
                                std::chrono::system_clock::now().time_since_epoch())
                                .count();
        report.actions_taken.push_back(action);
        report.audit_log.push_back(make_audit_json(static_cast<std::uint64_t>(ts_ns), superstep, worker_id,
                                                     action, metrics, justification, params));
    };

    // TRD 6.2 "Straggler Worker" response: move the top 10% highest-degree
    // vertices currently owned by from_slot to (from_slot+1) mod N. Degree
    // is read from the ORIGINAL graph (stable regardless of live shard
    // state) so migration order doesn't depend on migration history.
    // Purely a master-side routing change plus one CMD_REBALANCE_SHARDS to
    // the receiving worker -- see this file's top comment and
    // bsp_worker.cpp's CMD_REBALANCE_SHARDS handling for why the losing
    // worker needs no message at all.
    auto migrate_boundary_nodes = [&](std::size_t from_slot, std::size_t to_slot) -> std::size_t {
        auto& src_owned = current_owned[from_slot];
        if (src_owned.empty()) return 0;

        std::vector<std::size_t> by_degree = src_owned;
        std::sort(by_degree.begin(), by_degree.end(), [&](std::size_t a, std::size_t b) {
            return graph.neighbors(a).size() > graph.neighbors(b).size();
        });
        const std::size_t migrate_count =
            std::min(by_degree.size(), std::max<std::size_t>(1, by_degree.size() / 10));
        const std::vector<std::size_t> migrating(by_degree.begin(), by_degree.begin() +
                                                                          static_cast<std::ptrdiff_t>(migrate_count));

        const std::unordered_set<std::size_t> migrating_set(migrating.begin(), migrating.end());
        std::vector<std::size_t> remaining;
        remaining.reserve(src_owned.size() - migrating.size());
        for (std::size_t v : src_owned) {
            if (!migrating_set.count(v)) remaining.push_back(v);
        }
        current_owned[from_slot] = remaining;

        auto& dst_owned = current_owned[to_slot];
        dst_owned.insert(dst_owned.end(), migrating.begin(), migrating.end());
        std::sort(dst_owned.begin(), dst_owned.end());

        for (std::size_t v : migrating) ownership_overrides[v] = to_slot;

        // Keep shards[] authoritative for both ends -- a later recovery's
        // full resend (send_init_graph) reads straight from it.
        shards[from_slot].owned_vertices = current_owned[from_slot];
        shards[from_slot].subgraph = build_owned_subgraph(graph, current_owned[from_slot]);
        shards[to_slot].owned_vertices = dst_owned;
        shards[to_slot].subgraph = build_owned_subgraph(graph, dst_owned);

        const auto tit = slot_to_fd.find(to_slot);
        if (tit != slot_to_fd.end()) {
            send_init_graph(connections.at(tit->second).sock, to_slot, MsgType::CMD_REBALANCE_SHARDS);
            // Re-prime with every vertex this worker now owns -- the reset
            // above wiped its dist_local, same as a recovery reset would.
            for (std::size_t v : dst_owned) {
                if (master_distance[v] != pregel::graph::kInfinity) {
                    next_updates[to_slot].push_back(RelaxMessage{v, v, master_distance[v]});
                }
            }
        }

        return migrating.size();
    };

    // TRD 6.2's full decision matrix, evaluated once per superstep after
    // routing. Congestion and the loss-spike check act immediately;
    // straggler detection requires straggler_consecutive_supersteps in a
    // row before migrating, to avoid reacting to one noisy round.
    auto run_agent_decisions = [&](std::size_t superstep) {
        if (!config.enable_ai_agent) return;

        double sum = 0.0;
        std::size_t alive = 0;
        for (auto& [fd, conn] : connections) {
            sum += ewma_latency_ms[conn.slot];
            ++alive;
        }
        const double cluster_mean = alive > 0 ? sum / static_cast<double>(alive) : 0.0;
        double var_sum = 0.0;
        for (auto& [fd, conn] : connections) {
            const double d = ewma_latency_ms[conn.slot] - cluster_mean;
            var_sum += d * d;
        }
        const double cluster_stddev = alive > 0 ? std::sqrt(var_sum / static_cast<double>(alive)) : 0.0;

        auto log_action = [&](std::size_t worker_id, AgentAction action, double loss_ratio,
                               const std::string& justification, std::size_t migrated_count = 0,
                               std::optional<std::size_t> target_worker = std::nullopt) {
            log_agent_action(superstep, worker_id, action, loss_ratio, ewma_latency_ms[worker_id], cluster_mean,
                              cluster_stddev, justification, migrated_count, target_worker);
        };

        for (auto& [fd, conn] : connections) {
            const std::size_t slot = conn.slot;

            const auto& hb = heartbeat_stats[slot];
            const std::uint64_t total = hb.received + hb.gaps;
            const double loss_ratio = total > 0 ? static_cast<double>(hb.gaps) / static_cast<double>(total) : 0.0;

            if (next_updates[slot].size() >
                config.congestion_queue_ratio * static_cast<double>(config.max_queue_depth)) {
                max_batch_size[slot] = std::max<std::size_t>(
                    1, (max_batch_size[slot] == std::numeric_limits<std::size_t>::max() ? next_updates[slot].size()
                                                                                          : max_batch_size[slot]) /
                           2);
                log_action(slot, AgentAction::REDUCE_BATCH_SIZE, loss_ratio,
                           "Worker " + std::to_string(slot) + " pending queue depth " +
                               std::to_string(next_updates[slot].size()) + " exceeded " +
                               std::to_string(config.congestion_queue_ratio * 100.0) + "% of MAX_QUEUE (" +
                               std::to_string(config.max_queue_depth) + "); batch size now " +
                               std::to_string(max_batch_size[slot]));
            }

            if (loss_ratio > config.loss_spike_threshold) {
                force_checkpoint_this_round = true;
                log_action(slot, AgentAction::TRIGGER_CHECKPOINT, loss_ratio,
                           "Worker " + std::to_string(slot) + " heartbeat loss ratio " +
                               std::to_string(loss_ratio) + " exceeded threshold " +
                               std::to_string(config.loss_spike_threshold) + "; forcing checkpoint");
            }

            if (ewma_latency_ms[slot] > cluster_mean + config.straggler_sigma_multiplier * cluster_stddev) {
                ++consecutive_straggler[slot];
            } else {
                consecutive_straggler[slot] = 0;
            }
            if (consecutive_straggler[slot] >= config.straggler_consecutive_supersteps) {
                const std::size_t target = (slot + 1) % config.num_workers;
                const std::size_t migrated = migrate_boundary_nodes(slot, target);
                consecutive_straggler[slot] = 0;
                log_action(slot, AgentAction::MIGRATE_BOUNDARY_NODES, loss_ratio,
                           "Worker " + std::to_string(slot) + " EWMA latency " +
                               std::to_string(ewma_latency_ms[slot]) + "ms exceeded mu + " +
                               std::to_string(config.straggler_sigma_multiplier) + "*sigma (" +
                               std::to_string(cluster_mean) + " + " + std::to_string(cluster_stddev) +
                               ") for " + std::to_string(config.straggler_consecutive_supersteps) +
                               " consecutive supersteps",
                           migrated, target);
            }
        }
    };

    std::size_t superstep = 0;
    while (superstep < config.max_supersteps) {
        if (config.checkpoint_interval > 0 && superstep > 0 && superstep % config.checkpoint_interval == 0) {
            do_checkpoint(superstep);
            last_checkpoint_superstep = superstep;
        }

        dispatch_superstep(superstep);

        const auto dead_slot = wait_for_barrier();
        if (dead_slot) {
            if (config.enable_ai_agent) {
                log_agent_action(superstep, *dead_slot, AgentAction::FAILOVER_WORKER, 1.0,
                                  ewma_latency_ms[*dead_slot], 0.0, 0.0,
                                  "Worker " + std::to_string(*dead_slot) +
                                      " missed its superstep barrier -- declared dead, rolling back to "
                                      "checkpoint " + std::to_string(last_checkpoint_superstep));
            }
            recover_from_failure(*dead_slot);
            report.recovery_occurred = true;
            report.recovery_rollback_superstep = last_checkpoint_superstep;
            superstep = last_checkpoint_superstep;
            continue;
        }

        if (config.kill_worker_slot && superstep == config.kill_at_superstep) {
            for (auto& [slot, pid] : children) {
                if (slot == *config.kill_worker_slot) kill(pid, SIGKILL);
            }
        }

        std::size_t accepted_count = 0;
        next_updates.assign(config.num_workers, {});
        for (std::size_t s = 0; s < config.num_workers; ++s) {
            for (const auto& msg : incoming_relax[s]) {
                if (try_accept_relaxation(msg)) {
                    ++accepted_count;
                    next_updates[current_owner(msg.target_vertex)].push_back(msg);
                }
            }
        }
        ++report.total_supersteps;

        force_checkpoint_this_round = false;
        run_agent_decisions(superstep);
        if (force_checkpoint_this_round) {
            do_checkpoint(superstep);
            last_checkpoint_superstep = superstep;
        }

        // REDUCE_BATCH_SIZE can leave real, already-accepted relaxations
        // sitting in batch_carryover rather than sent this round -- zero
        // *newly* accepted messages doesn't mean zero work left in flight,
        // so convergence must wait for the carryover queues to drain too.
        const bool carryover_pending =
            std::any_of(batch_carryover.begin(), batch_carryover.end(), [](const auto& v) { return !v.empty(); });
        if (accepted_count == 0 && !carryover_pending) {
            report.converged = true;
            break;
        }
        // A superstep here relaxes one hop, not "all edges" like a classical
        // Bellman-Ford pass -- discovering a true shortest path of up to
        // n-1 hops legitimately keeps producing accepted relaxations through
        // superstep index n-2 (n-1 normal supersteps: indices 0..n-2). Only
        // if superstep index n-1 -- one past that -- still isn't empty is it
        // a negative cycle, not just a longer-than-expected simple path.
        if (config.algorithm == AlgorithmMode::SSSP_BELLMAN_FORD && n > 0 && superstep >= n - 1) {
            report.has_negative_cycle = true;
            break;
        }
        ++superstep;
    }

    report.distance = master_distance;

    for (auto& [fd, conn] : connections) send_frame(conn.sock, MsgType::CMD_TERMINATE, nullptr, 0);
    poll_until([] { return false; }, 100); // brief grace period to let graceful exits land

    for (auto& [slot, pid] : children) {
        int status = 0;
        const pid_t r = waitpid(pid, &status, WNOHANG);
        if (r == 0) {
            std::this_thread::sleep_for(std::chrono::milliseconds(200));
            if (waitpid(pid, &status, WNOHANG) == 0) {
                kill(pid, SIGKILL);
                waitpid(pid, &status, 0);
            }
        }
        // r < 0 (ECHILD): already reaped during recovery -- fine, ignore.
    }

    return report;
}

} // namespace pregel::master
