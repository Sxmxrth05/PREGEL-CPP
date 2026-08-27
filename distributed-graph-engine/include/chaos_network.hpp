#pragma once

#include <cstdint>
#include <random>

namespace pregel::net {

struct ChaosProfile {
    double packet_loss_ratio = 0.0;  // [0.0, 0.30] per the TRD's packet-loss slider range
    std::uint32_t min_jitter_ms = 0; // [10, 500] per the TRD's latency-jitter slider range
    std::uint32_t max_jitter_ms = 0;
};

// Application-level fault injector consulted before a UDP send: decides
// per-packet whether to drop it and how long to artificially hold it, so
// fault-tolerance code can be exercised deterministically over loopback
// without root/tc/netem access (which a portable dev/CI environment can't
// assume it has).
class ChaosNetwork {
public:
    explicit ChaosNetwork(std::uint32_t seed = std::random_device{}());

    void set_profile(const ChaosProfile& profile) { profile_ = profile; }
    ChaosProfile profile() const { return profile_; }

    // Returns false if this packet should be simulated as dropped (caller
    // must not call send_to at all). If true, delay_ms_out is how long the
    // caller should sleep before actually sending.
    bool should_send(std::uint32_t& delay_ms_out);

    struct Stats {
        std::uint64_t sent = 0;
        std::uint64_t dropped = 0;
    };
    Stats stats() const { return stats_; }

private:
    ChaosProfile profile_;
    std::mt19937 rng_;
    std::uniform_real_distribution<double> loss_dist_{0.0, 1.0};
    Stats stats_;
};

} // namespace pregel::net
