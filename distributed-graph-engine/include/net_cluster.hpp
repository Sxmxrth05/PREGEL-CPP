#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "chaos_network.hpp"

namespace pregel::net {

struct NetworkVerificationConfig {
    std::size_t num_workers = 4;
    std::size_t tcp_messages_per_worker = 20;
    std::size_t heartbeats_per_worker = 100;
    std::uint32_t heartbeat_interval_ms = 5;
    ChaosProfile chaos; // applied to every worker's UDP heartbeat sends
};

struct WorkerNetworkStats {
    std::uint32_t worker_id = 0;
    std::size_t tcp_messages_received = 0; // counted by the master, per this worker's connection
    std::size_t tcp_messages_expected = 0;
    std::size_t udp_heartbeats_received = 0; // counted by the master
    std::size_t udp_heartbeats_sent = 0;     // attempted sends, i.e. heartbeats_per_worker
    std::size_t udp_gap_count = 0;           // sequence-number gaps the master detected
};

struct NetworkVerificationReport {
    std::uint16_t tcp_port = 0;
    std::uint16_t udp_port = 0;
    std::vector<WorkerNetworkStats> workers;
    bool all_tcp_delivered = false;    // every worker's TCP frames arrived and parsed correctly
    bool loss_ratio_plausible = false; // measured UDP loss is close to the configured chaos profile
};

// Spawns 1 master (an epoll event loop over one TCP listener + one UDP
// socket, both on loopback) and config.num_workers forked worker processes
// (no exec, same in-address-space-post-fork pattern as Phase 2's cluster).
// Each worker first streams config.heartbeats_per_worker UDP telemetry
// packets through a ChaosNetwork (exercising sequence-number-based loss
// detection under injected drops/jitter), then connects over TCP and sends
// a handshake plus config.tcp_messages_per_worker framed data messages
// (exercising FrameReader's length-prefixed reassembly under real socket
// timing) before terminating. Reaps every worker before returning.
NetworkVerificationReport run_network_verification(const NetworkVerificationConfig& config);

} // namespace pregel::net
