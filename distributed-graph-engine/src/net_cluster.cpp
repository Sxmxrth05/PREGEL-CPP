#include "net_cluster.hpp"

#include <sys/epoll.h>
#include <sys/wait.h>
#include <unistd.h>

#include <array>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstring>
#include <optional>
#include <stdexcept>
#include <thread>
#include <unordered_map>
#include <vector>

#include "epoll_event_loop.hpp"
#include "frame_reader.hpp"
#include "protocol.hpp"
#include "tcp_socket.hpp"
#include "udp_socket.hpp"

namespace pregel::net {

namespace {

void send_frame_blocking(TcpSocket& sock, MsgType type, std::uint32_t seq, const void* payload,
                          std::size_t len) {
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
        const ssize_t n = sock.send_raw(buf.data() + sent, buf.size() - sent);
        if (n > 0) {
            sent += static_cast<std::size_t>(n);
        } else if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
            continue; // TcpSocket::connect() sockets are blocking, but stay defensive
        } else {
            break; // connection error -- best-effort demo, nothing more to do
        }
    }
}

int run_worker(std::uint16_t tcp_port, std::uint16_t udp_port, std::uint32_t worker_id,
               const NetworkVerificationConfig& config) {
    // 1. UDP telemetry burst, gated through the chaos injector.
    {
        auto telemetry = UdpSocket::bind(0);
        ChaosNetwork chaos(1000 + worker_id);
        chaos.set_profile(config.chaos);

        for (std::uint32_t seq = 0; seq < config.heartbeats_per_worker; ++seq) {
            std::uint32_t delay_ms = 0;
            if (chaos.should_send(delay_ms)) {
                if (delay_ms > 0) std::this_thread::sleep_for(std::chrono::milliseconds(delay_ms));

                WireHeader header;
                header.msg_type = static_cast<std::uint16_t>(MsgType::TELEMETRY_HEARTBEAT);
                header.payload_len = sizeof(UDPTelemetryPacket);
                header.seq_num = seq;
                header.encode();

                UDPTelemetryPacket pkt{};
                pkt.worker_id = worker_id;
                pkt.superstep_id = seq;
                pkt.timestamp_ns = static_cast<std::uint64_t>(
                    std::chrono::duration_cast<std::chrono::nanoseconds>(
                        std::chrono::system_clock::now().time_since_epoch())
                        .count());
                pkt.active_threads = 4;
                pkt.message_queue_depth = 0;
                pkt.p95_latency_ms = 1.0f;
                pkt.packet_loss_ratio = static_cast<float>(config.chaos.packet_loss_ratio);
                pkt.encode();

                std::array<std::byte, sizeof(WireHeader) + sizeof(UDPTelemetryPacket)> buf{};
                std::memcpy(buf.data(), &header, sizeof(header));
                std::memcpy(buf.data() + sizeof(header), &pkt, sizeof(pkt));
                telemetry.send_to(buf.data(), buf.size(), udp_port);
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(config.heartbeat_interval_ms));
        }
    }

    // 2. TCP handshake + a batch of framed data messages + terminate.
    auto sock = TcpSocket::connect(tcp_port);

    const std::uint32_t wid_be = htonl(worker_id);
    send_frame_blocking(sock, MsgType::CMD_INIT_GRAPH, 0, &wid_be, sizeof(wid_be));

    for (std::uint32_t i = 0; i < config.tcp_messages_per_worker; ++i) {
        VertexWireMessage msg{};
        msg.target_vertex_id = i;
        msg.distance = static_cast<double>(i) * 1.5;
        msg.sender_vertex_id = worker_id;
        msg.encode();
        send_frame_blocking(sock, MsgType::MSG_VERTEX_DATA_BULK, i + 1, &msg, sizeof(msg));
    }

    send_frame_blocking(sock, MsgType::CMD_TERMINATE,
                         static_cast<std::uint32_t>(config.tcp_messages_per_worker) + 1, nullptr, 0);
    return 0;
}

void run_master(TcpSocket& listener, UdpSocket& telemetry, const NetworkVerificationConfig& config,
                 NetworkVerificationReport& report) {
    EpollEventLoop loop;

    std::unordered_map<int, TcpSocket> connections;
    std::unordered_map<int, FrameReader> readers;
    std::unordered_map<int, std::optional<std::uint32_t>> fd_worker_id;
    std::size_t terminated_workers = 0;

    auto handle_frame = [&](int fd, MsgType type, std::uint32_t /*seq*/, const std::byte* payload,
                             std::size_t len) {
        auto& wid_opt = fd_worker_id[fd];
        if (!wid_opt.has_value()) {
            if (len < sizeof(std::uint32_t)) return;
            std::uint32_t wid_be;
            std::memcpy(&wid_be, payload, sizeof(wid_be));
            wid_opt = ntohl(wid_be);
            return; // handshake frame carries only the worker id
        }
        const std::uint32_t wid = *wid_opt;
        if (wid >= report.workers.size()) return;

        if (type == MsgType::MSG_VERTEX_DATA_BULK) {
            ++report.workers[wid].tcp_messages_received;
        } else if (type == MsgType::CMD_TERMINATE) {
            ++terminated_workers;
        }
    };

    auto close_connection = [&](int fd) {
        loop.remove(fd);
        readers.erase(fd);
        fd_worker_id.erase(fd);
        connections.erase(fd); // destructor closes the fd
    };

    EpollEventLoop::Callback on_tcp_readable = [&](int fd, std::uint32_t) {
        std::array<std::byte, 4096> scratch{};
        for (;;) {
            const ssize_t n = connections.at(fd).recv_raw(scratch.data(), scratch.size());
            if (n > 0) {
                const bool ok = readers[fd].feed_bytes(
                    scratch.data(), static_cast<std::size_t>(n),
                    [&](MsgType type, std::uint32_t seq, const std::byte* payload, std::size_t len) {
                        handle_frame(fd, type, seq, payload, len);
                    });
                if (!ok || static_cast<std::size_t>(n) < scratch.size()) {
                    if (!ok) close_connection(fd);
                    return; // drained this readiness event (or gave up on a bad stream)
                }
                continue; // scratch buffer was full: more may already be buffered by the kernel
            }
            if (n == 0) {
                close_connection(fd);
            }
            return; // n < 0: EAGAIN/EWOULDBLOCK, wait for the next readiness notification
        }
    };

    loop.add(listener.fd(), EPOLLIN, [&](int, std::uint32_t) {
        for (;;) {
            TcpSocket client = listener.accept();
            if (!client.valid()) return;
            const int cfd = client.fd();
            connections.emplace(cfd, std::move(client));
            readers.emplace(cfd, FrameReader{});
            fd_worker_id.emplace(cfd, std::nullopt);
            loop.add(cfd, EPOLLIN, on_tcp_readable);
        }
    });

    std::unordered_map<std::uint32_t, std::uint32_t> last_seq_seen;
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
            if (pkt.worker_id >= report.workers.size()) continue;

            auto& stats = report.workers[pkt.worker_id];
            ++stats.udp_heartbeats_received;

            const auto it = last_seq_seen.find(pkt.worker_id);
            if (it != last_seq_seen.end() && header.seq_num > it->second + 1) {
                stats.udp_gap_count += header.seq_num - it->second - 1;
            }
            last_seq_seen[pkt.worker_id] = header.seq_num;
        }
    });

    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
    bool primary_done = false;
    int grace_ticks_remaining = 0;
    loop.run(
        [&] {
            if (!primary_done && terminated_workers >= config.num_workers) {
                primary_done = true;
                grace_ticks_remaining = 10; // ~200ms at 20ms/tick: catch trailing UDP/close events
            }
            if (primary_done) {
                if (grace_ticks_remaining > 0) {
                    --grace_ticks_remaining;
                    return false;
                }
                return true;
            }
            return std::chrono::steady_clock::now() > deadline;
        },
        /*timeout_ms=*/20);
}

} // namespace

NetworkVerificationReport run_network_verification(const NetworkVerificationConfig& config) {
    NetworkVerificationReport report;

    auto listener = TcpSocket::listen(0);
    auto telemetry = UdpSocket::bind(0);
    report.tcp_port = listener.local_port();
    report.udp_port = telemetry.local_port();

    for (std::size_t w = 0; w < config.num_workers; ++w) {
        WorkerNetworkStats stats;
        stats.worker_id = static_cast<std::uint32_t>(w);
        stats.tcp_messages_expected = config.tcp_messages_per_worker;
        stats.udp_heartbeats_sent = config.heartbeats_per_worker;
        report.workers.push_back(stats);
    }

    std::vector<pid_t> child_pids;
    for (std::size_t w = 0; w < config.num_workers; ++w) {
        const pid_t pid = fork();
        if (pid < 0) throw std::runtime_error("run_network_verification: fork failed");
        if (pid == 0) {
            // Child inherits copies of listener/telemetry's fds but never uses
            // them (it opens fresh sockets to talk to the master); since it
            // _exit()s immediately below rather than unwinding normally, the
            // OS reclaims those fds on exit without needing an explicit close.
            _exit(run_worker(report.tcp_port, report.udp_port, static_cast<std::uint32_t>(w), config));
        }
        child_pids.push_back(pid);
    }

    run_master(listener, telemetry, config, report);

    for (pid_t pid : child_pids) {
        int status = 0;
        waitpid(pid, &status, 0);
    }

    bool all_delivered = true;
    bool loss_plausible = true;
    for (const auto& w : report.workers) {
        if (w.tcp_messages_received != w.tcp_messages_expected) all_delivered = false;

        const double measured_loss =
            w.udp_heartbeats_sent > 0
                ? 1.0 - static_cast<double>(w.udp_heartbeats_received) /
                            static_cast<double>(w.udp_heartbeats_sent)
                : 0.0;
        if (std::abs(measured_loss - config.chaos.packet_loss_ratio) > 0.15) loss_plausible = false;
    }
    report.all_tcp_delivered = all_delivered;
    report.loss_ratio_plausible = loss_plausible;

    return report;
}

} // namespace pregel::net
