#include "bsp_worker.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <memory>
#include <random>
#include <thread>
#include <vector>

#include "bsp_protocol.hpp"
#include "frame_reader.hpp"
#include "protocol.hpp"
#include "shm_graph_view.hpp"
#include "tcp_socket.hpp"
#include "udp_socket.hpp"

namespace pregel::master {

using pregel::net::FrameReader;
using pregel::net::MsgType;
using pregel::net::TcpSocket;
using pregel::net::UdpSocket;
using pregel::net::UDPTelemetryPacket;
using pregel::net::WireHeader;

namespace {

// A blocking, synchronous request/response framing layer over one
// TcpSocket -- the worker here is a simple sequential state machine (unlike
// the master, which needs epoll to juggle many workers at once), so it
// only ever needs "read exactly the next frame" and "write one frame".
class BlockingFrameChannel {
public:
    explicit BlockingFrameChannel(TcpSocket& sock) : sock_(sock) {}

    bool recv_one(MsgType& type, std::vector<std::byte>& payload) {
        if (!queued_.empty()) {
            type = queued_.front().type;
            payload = std::move(queued_.front().payload);
            queued_.pop_front();
            return true;
        }
        std::array<std::byte, 65536> scratch{};
        for (;;) {
            const ssize_t n = sock_.recv_raw(scratch.data(), scratch.size());
            if (n > 0) {
                const bool ok = reader_.feed_bytes(
                    scratch.data(), static_cast<std::size_t>(n),
                    [&](MsgType t, std::uint32_t /*seq*/, const std::byte* p, std::size_t len) {
                        queued_.push_back({t, std::vector<std::byte>(p, p + len)});
                    });
                if (!ok) return false;
                if (!queued_.empty()) {
                    type = queued_.front().type;
                    payload = std::move(queued_.front().payload);
                    queued_.pop_front();
                    return true;
                }
                continue; // not enough buffered yet for a full frame
            }
            if (n == 0) return false; // master closed the connection
            if (errno == EAGAIN || errno == EWOULDBLOCK) continue; // shouldn't happen on a blocking socket
            return false;
        }
    }

    bool send(MsgType type, std::uint32_t seq, const void* payload, std::size_t len) {
        WireHeader header;
        header.msg_type = static_cast<std::uint16_t>(type);
        header.payload_len = static_cast<std::uint32_t>(len);
        header.seq_num = seq;
        header.encode();

        std::vector<std::byte> buf(sizeof(header) + len);
        std::memcpy(buf.data(), &header, sizeof(header));
        if (len > 0) std::memcpy(buf.data() + sizeof(header), payload, len);

        std::size_t sent = 0;
        while (sent < buf.size()) {
            const ssize_t n = sock_.send_raw(buf.data() + sent, buf.size() - sent);
            if (n > 0) {
                sent += static_cast<std::size_t>(n);
            } else if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
                continue;
            } else {
                return false;
            }
        }
        return true;
    }

private:
    struct QueuedFrame {
        MsgType type;
        std::vector<std::byte> payload;
    };

    TcpSocket& sock_;
    FrameReader reader_;
    std::deque<QueuedFrame> queued_;
};

std::size_t local_index(const std::vector<std::size_t>& owned_vertices, std::size_t global_id) {
    const auto it = std::lower_bound(owned_vertices.begin(), owned_vertices.end(), global_id);
    return static_cast<std::size_t>(it - owned_vertices.begin());
}

void write_checkpoint(std::uint64_t run_id, std::uint32_t worker_id, std::uint32_t superstep_id,
                       const std::vector<std::size_t>& owned_vertices,
                       const std::vector<double>& dist_local) {
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / "pregel_checkpoints" / ("run_" + std::to_string(run_id));
    fs::create_directories(dir);
    const fs::path file =
        dir / ("worker_" + std::to_string(worker_id) + "_superstep_" + std::to_string(superstep_id) + ".ckpt");

    std::ofstream out(file, std::ios::binary);
    std::uint64_t count = 0;
    for (double d : dist_local) {
        if (d != pregel::graph::kInfinity) ++count;
    }
    out.write(reinterpret_cast<const char*>(&count), sizeof(count));
    for (std::size_t i = 0; i < dist_local.size(); ++i) {
        if (dist_local[i] == pregel::graph::kInfinity) continue;
        const std::uint64_t gid = owned_vertices[i];
        out.write(reinterpret_cast<const char*>(&gid), sizeof(gid));
        out.write(reinterpret_cast<const char*>(&dist_local[i]), sizeof(double));
    }
}

} // namespace

int bsp_worker_main(std::uint16_t master_tcp_port, std::uint16_t master_udp_port,
                     const pregel::net::ChaosProfile* heartbeat_chaos) {
    auto sock = TcpSocket::connect(master_tcp_port);
    BlockingFrameChannel channel(sock);

    auto heartbeat_sock = UdpSocket::bind(0);
    pregel::net::ChaosNetwork chaos(std::random_device{}());
    if (heartbeat_chaos) chaos.set_profile(*heartbeat_chaos);

    std::uint32_t worker_id = 0;
    std::uint64_t run_id = 0;
    std::uint32_t inject_latency_ms = 0;
    std::size_t inject_latency_from_superstep = 0;
    std::vector<std::size_t> owned_vertices;
    std::vector<double> dist_local;
    std::vector<std::byte> subgraph_bytes;
    std::unique_ptr<pregel::worker::ShmGraphView> subgraph_view;

    for (;;) {
        MsgType type;
        std::vector<std::byte> payload;
        if (!channel.recv_one(type, payload)) break; // master gone

        // CMD_REBALANCE_SHARDS (Phase 5's boundary migration) uses the exact
        // same payload shape as CMD_INIT_GRAPH -- the master always ships the
        // worker's COMPLETE new owned-vertex set and subgraph, old vertices
        // included, so a full reset-and-replace is correct for both; the
        // distinct message type exists for protocol clarity and audit-log
        // attribution, not because the handling differs.
        if (type == MsgType::CMD_INIT_GRAPH || type == MsgType::CMD_REBALANCE_SHARDS) {
            InitGraphHeader hdr;
            std::memcpy(&hdr, payload.data(), sizeof(hdr));
            worker_id = hdr.worker_id;
            run_id = hdr.run_id;
            inject_latency_ms = hdr.inject_latency_ms;
            inject_latency_from_superstep = hdr.inject_latency_from_superstep;

            std::size_t offset = sizeof(hdr);
            std::uint64_t owned_count;
            std::memcpy(&owned_count, payload.data() + offset, sizeof(owned_count));
            offset += sizeof(owned_count);

            owned_vertices.assign(owned_count, 0);
            for (std::uint64_t i = 0; i < owned_count; ++i) {
                std::uint64_t gid;
                std::memcpy(&gid, payload.data() + offset, sizeof(gid));
                owned_vertices[i] = gid;
                offset += sizeof(gid);
            }

            subgraph_bytes.assign(payload.begin() + static_cast<std::ptrdiff_t>(offset), payload.end());
            subgraph_view = std::make_unique<pregel::worker::ShmGraphView>(subgraph_bytes.data());
            dist_local.assign(owned_vertices.size(), pregel::graph::kInfinity);

        } else if (type == MsgType::CMD_START_SUPERSTEP && subgraph_view) {
            StartSuperstepHeader hdr;
            std::memcpy(&hdr, payload.data(), sizeof(hdr));
            std::size_t offset = sizeof(hdr);

            std::vector<RelaxMessage> outgoing;
            for (std::uint32_t i = 0; i < hdr.update_count; ++i) {
                RelaxMessage msg;
                std::memcpy(&msg, payload.data() + offset, sizeof(msg));
                offset += sizeof(msg);

                const std::size_t local_i = local_index(owned_vertices, msg.target_vertex);
                if (local_i >= dist_local.size() || owned_vertices[local_i] != msg.target_vertex) continue;
                if (msg.distance >= dist_local[local_i]) continue; // master should already filter; defensive
                dist_local[local_i] = msg.distance;

                for (const auto& edge : subgraph_view->neighbors(msg.target_vertex)) {
                    outgoing.push_back(RelaxMessage{edge.to, msg.target_vertex, msg.distance + edge.weight});
                }
            }

            // Chaos-testing hook: simulate this worker being a straggler so
            // the Phase 5 agent's EWMA-based detection has something real to
            // catch, measured at the master as dispatch-to-barrier-reach time.
            if (inject_latency_ms > 0 && hdr.superstep_id >= inject_latency_from_superstep) {
                std::this_thread::sleep_for(std::chrono::milliseconds(inject_latency_ms));
            }

            std::vector<std::byte> batch_payload(sizeof(RelaxBatchHeader) +
                                                   outgoing.size() * sizeof(RelaxMessage));
            const RelaxBatchHeader batch_hdr{static_cast<std::uint32_t>(outgoing.size())};
            std::memcpy(batch_payload.data(), &batch_hdr, sizeof(batch_hdr));
            if (!outgoing.empty()) {
                std::memcpy(batch_payload.data() + sizeof(batch_hdr), outgoing.data(),
                            outgoing.size() * sizeof(RelaxMessage));
            }
            channel.send(MsgType::MSG_VERTEX_DATA_BULK, hdr.superstep_id, batch_payload.data(),
                          batch_payload.size());

            const BarrierReachPayload barrier{hdr.superstep_id, static_cast<std::uint32_t>(outgoing.size())};
            channel.send(MsgType::NOTIFY_BARRIER_REACH, hdr.superstep_id, &barrier, sizeof(barrier));

            std::uint32_t delay_ms = 0;
            if (chaos.should_send(delay_ms)) {
                if (delay_ms > 0) std::this_thread::sleep_for(std::chrono::milliseconds(delay_ms));

                WireHeader hb_header;
                hb_header.msg_type = static_cast<std::uint16_t>(MsgType::TELEMETRY_HEARTBEAT);
                hb_header.payload_len = sizeof(UDPTelemetryPacket);
                hb_header.seq_num = hdr.superstep_id;
                hb_header.encode();

                UDPTelemetryPacket pkt{};
                pkt.worker_id = worker_id;
                pkt.superstep_id = hdr.superstep_id;
                pkt.timestamp_ns = static_cast<std::uint64_t>(
                    std::chrono::duration_cast<std::chrono::nanoseconds>(
                        std::chrono::system_clock::now().time_since_epoch())
                        .count());
                pkt.active_threads = 1;
                pkt.message_queue_depth = static_cast<std::uint32_t>(outgoing.size());
                pkt.p95_latency_ms = 0.0f;
                pkt.packet_loss_ratio = 0.0f;
                pkt.encode();

                std::array<std::byte, sizeof(WireHeader) + sizeof(UDPTelemetryPacket)> buf{};
                std::memcpy(buf.data(), &hb_header, sizeof(hb_header));
                std::memcpy(buf.data() + sizeof(hb_header), &pkt, sizeof(pkt));
                heartbeat_sock.send_to(buf.data(), buf.size(), master_udp_port);
            }

        } else if (type == MsgType::CMD_CHECKPOINT_SAVE) {
            CheckpointPayload cp;
            std::memcpy(&cp, payload.data(), sizeof(cp));
            write_checkpoint(run_id, worker_id, cp.superstep_id, owned_vertices, dist_local);
            channel.send(MsgType::NOTIFY_CHECKPOINT_ACK, cp.superstep_id, &cp, sizeof(cp));

        } else if (type == MsgType::CMD_TERMINATE) {
            break;
        }
    }

    return 0;
}

} // namespace pregel::master
