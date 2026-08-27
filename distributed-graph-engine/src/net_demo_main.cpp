#include <cstdlib>
#include <iostream>

#include "net_cluster.hpp"

// Demo entry point for the Phase 3 deliverable: master runs an epoll event
// loop over one TCP listener + one UDP telemetry socket on loopback; N
// forked workers stream chaos-gated UDP heartbeats and a batch of framed
// TCP messages, and the master verifies delivery/loss counts.
//
// Usage: pregel_net_demo [num_workers] [packet_loss_pct] [max_jitter_ms]
int main(int argc, char** argv) {
    pregel::net::NetworkVerificationConfig config;
    config.num_workers = argc > 1 ? std::stoul(argv[1]) : 4;
    config.chaos.packet_loss_ratio = (argc > 2 ? std::stod(argv[2]) : 10.0) / 100.0;
    config.chaos.min_jitter_ms = 10;
    config.chaos.max_jitter_ms = argc > 3 ? std::stoul(argv[3]) : 50;

    std::cout << "PREGEL-CPP // Phase 3 network demo\n"
              << "  workers:          " << config.num_workers << "\n"
              << "  tcp msgs/worker:  " << config.tcp_messages_per_worker << "\n"
              << "  heartbeats/worker:" << config.heartbeats_per_worker << "\n"
              << "  chaos loss ratio: " << config.chaos.packet_loss_ratio << "\n"
              << "  chaos jitter:     [" << config.chaos.min_jitter_ms << ", " << config.chaos.max_jitter_ms
              << "] ms\n\n";

    const auto report = pregel::net::run_network_verification(config);

    std::cout << "master listening on tcp=" << report.tcp_port << " udp=" << report.udp_port << "\n\n";
    for (const auto& w : report.workers) {
        std::cout << "  worker " << w.worker_id << ": tcp " << w.tcp_messages_received << "/"
                  << w.tcp_messages_expected << "  udp " << w.udp_heartbeats_received << "/"
                  << w.udp_heartbeats_sent << "  gaps=" << w.udp_gap_count << "\n";
    }

    std::cout << "\nall TCP delivered:    " << (report.all_tcp_delivered ? "PASS" : "FAIL") << "\n"
              << "UDP loss plausible:   " << (report.loss_ratio_plausible ? "PASS" : "FAIL") << "\n";

    return (report.all_tcp_delivered && report.loss_ratio_plausible) ? EXIT_SUCCESS : EXIT_FAILURE;
}
